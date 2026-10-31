//##########################################################################
//#  Leica Cloud Mapper AI - a 3D model from photos made by Tripo           #
//#  (openapi.tripo3d.com, the user's own key and credits)                  #
//##########################################################################

#include "ccTripo.h"

#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QHttpMultiPart>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QTimer>
#include <QUrl>

namespace Tripo
{
namespace
{
	// (Tripo's API, version 3 - files, generation/image-to-model, generation/multiview-to-model, tasks/{id},
	// account/balance - in two regions whose keys work only at home: the international one (developers.tripo3d.ai) and
	// mainland China's (developers.tripo3d.com). The user's key was refused by the China one, the first built against,
	// 31 Oct: the international one is asked first, the other when the key is refused, and the one that took it kept)
	const char* kApis[] = { "https://openapi.tripo3d.ai/v3", "https://openapi.tripo3d.com/v3" };
	int         gApi    = 0;

	//! An answer from Tripo
	struct Answer
	{
		int        status = 0;
		QByteArray body;
		QString    networkError;
		bool       stopped = false, late = false;
		QJsonObject json() const { return QJsonDocument::fromJson( body ).object(); }
		//! HTTP 200 and Tripo's own code 0
		bool ok() const { return status == 200 && json().value( "code" ).toInt( -1 ) == 0; }
		QJsonObject data() const { return json().value( "data" ).toObject(); }
	};

	//! Waits 'ms' while the application keeps drawing; false when cancelled meanwhile
	bool pause( int ms, const Cancelled& cancelled )
	{
		QElapsedTimer clock;
		clock.start();
		while ( clock.elapsed() < ms )
		{
			if ( cancelled && cancelled() ) return false;
			QEventLoop loop;
			QTimer::singleShot( 100, &loop, &QEventLoop::quit );
			loop.exec();
		}
		return !( cancelled && cancelled() );
	}

	//! A request sent and waited for while the application keeps drawing
	Answer waitFor( QNetworkReply* r, int timeoutMs, const Cancelled& cancelled )
	{
		Answer a;
		QEventLoop loop;
		QObject::connect( r, &QNetworkReply::finished, &loop, &QEventLoop::quit );
		QElapsedTimer clock;
		clock.start();
		QTimer watch;
		watch.setInterval( 100 );
		QObject::connect( &watch, &QTimer::timeout, [&]()
		{
			if ( r->isFinished() ) return;
			if ( cancelled && cancelled() ) { a.stopped = true; r->abort(); }
			else if ( clock.elapsed() > timeoutMs ) { a.late = true; r->abort(); }
		} );
		watch.start();
		if ( !r->isFinished() ) loop.exec();
		watch.stop();
		a.body   = r->readAll();
		a.status = r->attribute( QNetworkRequest::HttpStatusCodeAttribute ).toInt();
		if ( r->error() != QNetworkReply::NoError ) a.networkError = r->errorString();
		r->deleteLater();
		return a;
	}

	QNetworkRequest request( const QString& path, const QString& key )
	{
		QNetworkRequest q( QUrl( QString::fromLatin1( kApis[gApi] ) + path ) );
		q.setRawHeader( "Authorization", "Bearer " + key.trimmed().toUtf8() );
		return q;
	}

	//! The key refused (by this region's server)
	bool refused( const Answer& a ) { return a.status == 401 || a.status == 403; }

	//! What went wrong, in plain words
	QString problem( const Answer& a, const QString& doing )
	{
		if ( a.stopped ) return QStringLiteral( "Cancelled." );
		if ( a.late ) return QStringLiteral( "Tripo did not answer in time while %1 - try again." ).arg( doing );
		if ( a.status == 0 )
			return QStringLiteral( "No answer from Tripo while %1 (%2) - check the internet connection." ).arg( doing, a.networkError );
		const QJsonObject o = a.json();
		QString said = o.value( "message" ).toString().trimmed();
		const QString hint = o.value( "suggestion" ).toString().trimmed();
		if ( !hint.isEmpty() ) said += ( said.isEmpty() ? QString() : QStringLiteral( " " ) ) + hint;
		if ( a.status == 401 || a.status == 403 )
			return QStringLiteral( "Tripo did not accept the key (neither its international server nor its China one) - copy it again from Tripo's "
			                       "API keys page into Settings (Tripo key)." );
		if ( a.status == 402 || said.contains( QStringLiteral( "credit" ), Qt::CaseInsensitive ) || said.contains( QStringLiteral( "balance" ), Qt::CaseInsensitive ) )
			return QStringLiteral( "Not enough Tripo credits for this model - top up on Tripo's website%1." ).arg( said.isEmpty() ? QString() : QStringLiteral( " (Tripo: %1)" ).arg( said.left( 200 ) ) );
		if ( a.status == 429 ) return QStringLiteral( "Tripo is busy (too many jobs at once) - try again in a minute." );
		return QStringLiteral( "Tripo refused while %1 (HTTP %2%3)." ).arg( doing ).arg( a.status ).arg( said.isEmpty() ? QString() : QStringLiteral( ": " ) + said.left( 300 ) );
	}

	bool faked() { return !qEnvironmentVariableIsEmpty( "LCM_TRIPO_FAKE_GLB" ); }
}

QList<Model> Models()
{
	// (what Tripo's international server accepts, 31 Oct 2026 - it named them when none was given; the first is sent when
	// none is chosen)
	return { { QStringLiteral( "v3.1-20260211" ), QStringLiteral( "Tripo H3.1 (the most detail, 30 credits)" ) },
	         { QStringLiteral( "v3.0-20250812" ), QStringLiteral( "Tripo v3.0" ) },
	         { QStringLiteral( "v2.5-20250123" ), QStringLiteral( "Tripo v2.5 (older, quicker)" ) },
	         { QStringLiteral( "P2-20260801" ), QStringLiteral( "Tripo P2 (costs more credits)" ) },
	         { QStringLiteral( "P1-20260311" ), QStringLiteral( "Tripo P1 (costs more credits)" ) } };
}

QList<Model> TextureQualities()
{
	return { { QStringLiteral( "standard" ), QStringLiteral( "Standard texture (30 credits a model)" ) },
	         { QStringLiteral( "detailed" ), QStringLiteral( "Detailed texture (40 credits a model)" ) } };
}

bool Balance( const QString& key, double& credits, QString& error )
{
	credits = 0.0;
	error.clear();
	if ( faked() )
	{
		credits = 1000.0;
		return true;
	}
	QNetworkAccessManager net;
	Answer a = waitFor( net.get( request( QStringLiteral( "/account/balance" ), key ) ), 30000, nullptr );
	if ( refused( a ) ) // (the key from the other region: asked there)
	{
		gApi = 1 - gApi;
		const Answer other = waitFor( net.get( request( QStringLiteral( "/account/balance" ), key ) ), 30000, nullptr );
		if ( refused( other ) ) gApi = 1 - gApi;
		else a = other;
	}
	if ( !a.ok() )
	{
		error = problem( a, QStringLiteral( "reading the credits" ) );
		return false;
	}
	credits = a.data().value( "balance" ).toDouble();
	return true;
}

bool MakeModel( const QString& key, const QString& model, const QString& texture, const QList<View>& views, const QString& glbPath,
                const Cancelled& cancelled, const Progress& progress, QString& taskId, QString& error )
{
	taskId.clear();
	error.clear();
	auto say = [&]( const QString& text ) { if ( progress ) progress( text ); };
	const View* front = nullptr;
	for ( const View& v : views )
		if ( v.side == QLatin1String( "front" ) ) front = &v;
	if ( views.isEmpty() || !front )
	{
		error = QStringLiteral( "Tripo needs a photo of the front." );
		return false;
	}
	if ( faked() ) // (the test harness: a GLB of its own as the answer)
	{
		say( QStringLiteral( "Tripo is making the model (test: no request sent)..." ) );
		QFile::remove( glbPath );
		if ( !QFile::copy( qEnvironmentVariable( "LCM_TRIPO_FAKE_GLB" ), glbPath ) )
		{
			error = QStringLiteral( "(test harness: the GLB named by LCM_TRIPO_FAKE_GLB could not be copied)" );
			return false;
		}
		taskId = QStringLiteral( "task_harness" );
		return true;
	}
	QNetworkAccessManager net;

	// each photo uploaded: a token for it
	QJsonArray inputs;
	QString    single;
	int        n = 0;
	for ( const View& v : views )
	{
		say( QStringLiteral( "Sending the photo of the %1 to Tripo (%2 of %3)..." ).arg( v.side ).arg( ++n ).arg( views.size() ) );
		auto send = [&]()
		{
			QHttpMultiPart* form = new QHttpMultiPart( QHttpMultiPart::FormDataType );
			QHttpPart part;
			part.setHeader( QNetworkRequest::ContentTypeHeader, QStringLiteral( "image/jpeg" ) );
			part.setHeader( QNetworkRequest::ContentDispositionHeader, QStringLiteral( "form-data; name=\"file\"; filename=\"%1.jpg\"" ).arg( v.side ) );
			part.setBody( v.jpeg );
			form->append( part );
			QNetworkReply* r = net.post( request( QStringLiteral( "/files" ), key ), form );
			form->setParent( r );
			return waitFor( r, 120000, cancelled );
		};
		Answer a = send();
		if ( refused( a ) && n == 1 ) // (the first photo refused: the key may be the other region's)
		{
			gApi = 1 - gApi;
			const Answer other = send();
			if ( refused( other ) ) gApi = 1 - gApi;
			else a = other;
		}
		if ( !a.ok() )
		{
			error = problem( a, QStringLiteral( "sending the photo of the %1" ).arg( v.side ) );
			return false;
		}
		const QString token = a.data().value( "file_token" ).toString();
		if ( token.isEmpty() )
		{
			error = QStringLiteral( "Tripo took the photo of the %1 but gave nothing to use it by." ).arg( v.side );
			return false;
		}
		QJsonObject one;
		one[v.side] = token;
		inputs.append( one );
		if ( &v == front ) single = token;
	}

	// the task: one photo, image to model; more, multiview to model (the front and at least one more)
	QJsonObject body;
	QString     path;
	if ( views.size() == 1 )
	{
		path          = QStringLiteral( "/generation/image-to-model" );
		body["input"] = single;
	}
	else
	{
		path           = QStringLiteral( "/generation/multiview-to-model" );
		body["inputs"] = inputs;
	}
	body["texture"] = true; // (standard texture: 30 credits a model on Tripo's price list, Oct 2026; detailed 40)
	body["pbr"]     = false;
	body["model"] = model.isEmpty() ? Models().first().id : model; // (the international server requires it)
	// at most 200,000 triangles: left to itself Tripo gave the chapel 1.4 million (a 168 MB OBJ; SketchUp and ArcGIS
	// crawl with that, 31 Oct)
	body["face_limit"] = 200000;
	if ( !texture.isEmpty() ) body["texture_quality"] = texture;
	say( QStringLiteral( "Asking Tripo to make the model..." ) );
	{
		QNetworkRequest q = request( path, key );
		q.setHeader( QNetworkRequest::ContentTypeHeader, QStringLiteral( "application/json" ) );
		const Answer a = waitFor( net.post( q, QJsonDocument( body ).toJson( QJsonDocument::Compact ) ), 60000, cancelled );
		if ( !a.ok() )
		{
			error = problem( a, QStringLiteral( "starting the model" ) );
			return false;
		}
		taskId = a.data().value( "task_id" ).toString();
		if ( taskId.isEmpty() )
		{
			error = QStringLiteral( "Tripo started nothing (no task in its answer)." );
			return false;
		}
	}

	// waited for: every 3 s, at most 15 minutes
	QString modelUrl;
	QElapsedTimer clock;
	clock.start();
	for ( ;; )
	{
		if ( !pause( 3000, cancelled ) )
		{
			error = QStringLiteral( "Cancelled (Tripo may still finish it: task %1)." ).arg( taskId );
			return false;
		}
		const Answer a = waitFor( net.get( request( QStringLiteral( "/tasks/" ) + taskId, key ) ), 30000, cancelled );
		if ( !a.ok() )
		{
			if ( a.stopped )
			{
				error = QStringLiteral( "Cancelled (Tripo may still finish it: task %1)." ).arg( taskId );
				return false;
			}
			if ( clock.elapsed() < 15 * 60 * 1000 && ( a.status == 0 || a.status >= 500 || a.late ) ) continue; // (a hiccup: asked again)
			error = problem( a, QStringLiteral( "waiting for the model" ) );
			return false;
		}
		const QJsonObject d = a.data();
		const QString status = d.value( "status" ).toString();
		if ( status == QLatin1String( "success" ) )
		{
			modelUrl = d.value( "output" ).toObject().value( "model_url" ).toString();
			break;
		}
		if ( status == QLatin1String( "failed" ) || status == QLatin1String( "cancelled" ) || status == QLatin1String( "banned" ) || status == QLatin1String( "expired" ) )
		{
			const QString why = d.value( "error_message" ).toString().trimmed();
			error = QStringLiteral( "Tripo could not make the model (%1%2)." ).arg( status, why.isEmpty() ? QString() : QStringLiteral( ": " ) + why.left( 300 ) );
			return false;
		}
		say( QStringLiteral( "Tripo is making the model: %1% (%2 s)..." ).arg( d.value( "progress" ).toInt() ).arg( clock.elapsed() / 1000 ) );
		if ( clock.elapsed() > 15 * 60 * 1000 )
		{
			error = QStringLiteral( "Tripo has not finished after 15 minutes (task %1) - try again later." ).arg( taskId );
			return false;
		}
	}
	if ( modelUrl.isEmpty() )
	{
		error = QStringLiteral( "Tripo finished but gave no model to download (task %1)." ).arg( taskId );
		return false;
	}

	// the model downloaded
	say( QStringLiteral( "Downloading the model from Tripo..." ) );
	const Answer a = waitFor( net.get( QNetworkRequest( QUrl( modelUrl ) ) ), 300000, cancelled );
	if ( a.status != 200 || a.body.isEmpty() )
	{
		error = problem( a, QStringLiteral( "downloading the model" ) );
		return false;
	}
	QFile out( glbPath );
	if ( !out.open( QIODevice::WriteOnly | QIODevice::Truncate ) || out.write( a.body ) != a.body.size() )
	{
		error = QStringLiteral( "The model from Tripo could not be saved to %1." ).arg( glbPath );
		return false;
	}
	return true;
}
}
