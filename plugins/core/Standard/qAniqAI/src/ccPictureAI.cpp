//##########################################################################
//#  Leica Cloud Mapper AI - pictures made by Gemini from words (and from   #
//#  a photo to start from)                                                 #
//##########################################################################

#include "ccPictureAI.h"

#include "ccAiProvider.h"
#if LCM_WITH_USAGE
#include "ccAiUsage.h"
#endif

#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QRegularExpression>
#include <QSettings>
#include <QTimer>
#include <QUrl>

#include <algorithm>
#include <vector>

namespace PictureAI
{

static const char* kApi = "https://generativelanguage.googleapis.com/v1beta";

//! Waits 'ms' while the application keeps drawing; false when cancelled meanwhile
static bool wait( int ms, const Cancelled& cancelled )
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

bool Call( const QString& url, const QString& apiKey, const QByteArray& body, int timeoutMs, const Cancelled& cancelled,
           QByteArray& reply, int& status, QString& error )
{
	AiProvider::Request request;
	request.url  = QUrl( url );
	request.body = body;
	request.headers.append( { "x-goog-api-key", apiKey.toUtf8() } );
	return Call( request, QStringLiteral( "Gemini" ), timeoutMs, cancelled, reply, status, error );
}

bool Call( const AiProvider::Request& request, const QString& who, int timeoutMs, const Cancelled& cancelled, QByteArray& reply,
           int& status, QString& error )
{
	const QByteArray& body = request.body;
	reply.clear();
	status = 0;
	error.clear();
	// the test harness: what would be sent is written to a file; the answer is read from one (or there is none)
	const QString requestFile = qEnvironmentVariable( "LCM_HARNESS_REQUEST_FILE" );
	const QString replyFile   = qEnvironmentVariable( "LCM_HARNESS_REPLY_FILE" );
	if ( !requestFile.isEmpty() || !replyFile.isEmpty() )
	{
		if ( body.isEmpty() ) // (the list of models: the harness has none)
		{
			error = QStringLiteral( "(test harness: nothing is sent)" );
			return false;
		}
		if ( !requestFile.isEmpty() )
		{
			QFile out( requestFile );
			if ( out.open( QIODevice::WriteOnly | QIODevice::Truncate ) ) out.write( body );
		}
		QFile in( replyFile );
		if ( replyFile.isEmpty() || !in.open( QIODevice::ReadOnly ) )
		{
			error = QStringLiteral( "(test harness: the request was written to a file, not sent)" );
			return false;
		}
		reply  = in.readAll();
		status = 200;
		return true;
	}

	QNetworkAccessManager network;
	const QNetworkRequest out = AiProvider::NetworkRequest( request, timeoutMs + 5000 );
	QNetworkReply* r = body.isEmpty() ? network.get( out ) : network.post( out, body );
	QEventLoop loop;
	QObject::connect( r, &QNetworkReply::finished, &loop, &QEventLoop::quit );
	bool stopped = false, late = false;
	QElapsedTimer clock;
	clock.start();
	QTimer watch;
	watch.setInterval( 100 );
	QObject::connect( &watch, &QTimer::timeout, [&]()
	{
		if ( r->isFinished() ) return;
		if ( cancelled && cancelled() ) { stopped = true; r->abort(); }
		else if ( clock.elapsed() > timeoutMs ) { late = true; r->abort(); }
	} );
	watch.start();
	if ( !r->isFinished() ) loop.exec();
	watch.stop();
	reply  = r->readAll();
	status = r->attribute( QNetworkRequest::HttpStatusCodeAttribute ).toInt();
#if LCM_WITH_USAGE
	if ( status == 200 ) AiUsage::Record( AiUsage::ProviderOf( request.url.toString() ), reply ); // (its tokens, for Credits and tokens)
#endif
	const QString networkError = r->error() != QNetworkReply::NoError ? r->errorString() : QString();
	delete r;
	if ( stopped )
	{
		error = QStringLiteral( "Cancelled." );
		return false;
	}
	if ( late )
	{
		error = QStringLiteral( "No answer from %1 in %2 s - try again (or ask for a simpler picture)." ).arg( who ).arg( timeoutMs / 1000 );
		return false;
	}
	if ( status == 0 )
	{
		error = networkError.isEmpty() ? QStringLiteral( "No answer from %1 - check the internet connection." ).arg( who )
		                               : QStringLiteral( "No answer from %1 (%2) - check the internet connection." ).arg( who, networkError );
		return false;
	}
	return true;
}

//! Gemini's own words for an HTTP error
static QString errorDetail( const QByteArray& reply )
{
	return QJsonDocument::fromJson( reply ).object().value( "error" ).toObject().value( "message" ).toString().trimmed();
}

QStringList PictureModels( const QString& apiKey, const Cancelled& cancelled, QString& error )
{
	struct Found
	{
		QString name;
		double  version = 0.0;
		int     tier    = 0;     // Flash / fast first, then the plain one, then Pro / ultra
		bool    preview = false;
		bool    imagen  = false;
	};
	std::vector<Found> found;
	QString pageToken;
	for ( int page = 0; page < 5; ++page )
	{
		QString url = QStringLiteral( "%1/models?pageSize=1000" ).arg( QString::fromUtf8( kApi ) );
		if ( !pageToken.isEmpty() ) url += QStringLiteral( "&pageToken=" ) + QString::fromLatin1( QUrl::toPercentEncoding( pageToken ) );
		QByteArray reply;
		int status = 0;
		if ( !Call( url, apiKey, QByteArray(), 30000, cancelled, reply, status, error ) ) return QStringList();
		if ( status != 200 )
		{
			const QString detail = errorDetail( reply );
			error = QStringLiteral( "HTTP %1%2" ).arg( status ).arg( detail.isEmpty() ? QString() : QStringLiteral( ": " ) + detail );
			return QStringList();
		}
		const QJsonObject root = QJsonDocument::fromJson( reply ).object();
		static const QRegularExpression number( "(\\d+(?:\\.\\d+)?)" );
		for ( const QJsonValue& v : root.value( "models" ).toArray() )
		{
			const QJsonObject model = v.toObject();
			QString name = model.value( "name" ).toString();
			if ( name.startsWith( "models/" ) ) name = name.mid( 7 );
			const QString lower = name.toLower();
			QStringList methods;
			for ( const QJsonValue& m : model.value( "supportedGenerationMethods" ).toArray() ) methods << m.toString();
			const bool imagen = lower.startsWith( "imagen" ) && methods.contains( "predict" );
			const bool gemini = lower.startsWith( "gemini" ) && lower.contains( "image" ) && methods.contains( "generateContent" );
			if ( !imagen && !gemini ) continue;
			if ( lower.contains( "tts" ) || lower.contains( "embedding" ) || lower.contains( "live" ) || lower.contains( "audio" ) ) continue;
			Found f;
			f.name    = name;
			f.imagen  = imagen;
			f.version = number.match( lower ).captured( 1 ).toDouble();
			f.tier    = ( lower.contains( "flash" ) || lower.contains( "fast" ) ) ? 0 : ( lower.contains( "pro" ) || lower.contains( "ultra" ) ) ? 2 : 1;
			f.preview = lower.contains( "preview" ) || lower.contains( "exp" );
			found.push_back( f );
		}
		pageToken = root.value( "nextPageToken" ).toString();
		if ( pageToken.isEmpty() ) break;
	}
	std::stable_sort( found.begin(), found.end(), []( const Found& a, const Found& b )
	{
		if ( a.imagen != b.imagen ) return !a.imagen;
		if ( a.version != b.version ) return a.version > b.version;
		if ( a.tier != b.tier ) return a.tier < b.tier;
		if ( a.preview != b.preview ) return !a.preview;
		return a.name < b.name;
	} );
	QStringList names;
	for ( const Found& f : found ) names << f.name;
	if ( names.isEmpty() ) error = QStringLiteral( "this key lists no model that makes pictures" );
	return names;
}

//! The request for one of Gemini's picture models: the words, the pictures to start from, and the wish for a picture back
static QByteArray geminiBody( const QString& description, const QList<QByteArray>& references, const QString& aspect )
{
	QJsonArray parts;
	QJsonObject words;
	words["text"] = references.isEmpty()
	                    ? QStringLiteral( "Make a picture (an image, not a description) of what is asked here: %1" ).arg( description )
	                    : QStringLiteral( "Make a new picture (an image, not a description) from the picture%1 given, as asked here: %2" )
	                          .arg( references.size() > 1 ? QStringLiteral( "s" ) : QString(), description );
	parts.append( words );
	for ( const QByteArray& picture : references )
	{
		QJsonObject data;
		data["mime_type"] = picture.startsWith( "\x89PNG" ) ? QStringLiteral( "image/png" ) : QStringLiteral( "image/jpeg" );
		data["data"]      = QString::fromLatin1( picture.toBase64() );
		QJsonObject part;
		part["inline_data"] = data;
		parts.append( part );
	}
	QJsonObject turn;
	turn["role"]  = "user";
	turn["parts"] = parts;
	QJsonObject generation;
	generation["responseModalities"] = QJsonArray{ "TEXT", "IMAGE" };
	if ( !aspect.isEmpty() ) generation["imageConfig"] = QJsonObject{ { "aspectRatio", aspect } };
	QJsonObject body;
	body["contents"]         = QJsonArray{ turn };
	body["generationConfig"] = generation;
	return QJsonDocument( body ).toJson( QJsonDocument::Compact );
}

//! The request for an Imagen model (words only)
static QByteArray imagenBody( const QString& description, const QString& aspect )
{
	QJsonObject parameters;
	parameters["sampleCount"] = 1;
	if ( !aspect.isEmpty() ) parameters["aspectRatio"] = aspect;
	QJsonObject body;
	body["instances"]  = QJsonArray{ QJsonObject{ { "prompt", description } } };
	body["parameters"] = parameters;
	return QJsonDocument( body ).toJson( QJsonDocument::Compact );
}

//! The picture in an answer (Gemini's last picture that is not a "thought", or Imagen's first); 'refusal' says why
//! there is none when the model would not make it
static QImage pictureIn( const QJsonObject& root, bool imagen, QString& words, QString& refusal )
{
	words.clear();
	refusal.clear();
	if ( imagen )
	{
		for ( const QJsonValue& v : root.value( "predictions" ).toArray() )
		{
			const QJsonObject p = v.toObject();
			QImage image;
			if ( image.loadFromData( QByteArray::fromBase64( p.value( "bytesBase64Encoded" ).toString().toLatin1() ) ) ) return image;
			if ( p.contains( "raiFilteredReason" ) ) refusal = p.value( "raiFilteredReason" ).toString();
		}
		if ( refusal.isEmpty() && root.value( "predictions" ).toArray().isEmpty() ) refusal = QStringLiteral( "it was filtered out" );
		return QImage();
	}
	const QJsonArray candidates = root.value( "candidates" ).toArray();
	if ( candidates.isEmpty() )
	{
		refusal = root.value( "promptFeedback" ).toObject().value( "blockReason" ).toString();
		return QImage();
	}
	const QJsonObject candidate = candidates.at( 0 ).toObject();
	QImage best, thought;
	for ( const QJsonValue& v : candidate.value( "content" ).toObject().value( "parts" ).toArray() )
	{
		const QJsonObject part = v.toObject();
		const QJsonObject data = part.contains( "inlineData" ) ? part.value( "inlineData" ).toObject() : part.value( "inline_data" ).toObject();
		const bool isThought = part.value( "thought" ).toBool();
		if ( !data.isEmpty() )
		{
			QImage image;
			if ( !image.loadFromData( QByteArray::fromBase64( data.value( "data" ).toString().toLatin1() ) ) ) continue;
			( isThought ? thought : best ) = image;
		}
		else if ( !isThought )
		{
			words += part.value( "text" ).toString();
		}
	}
	if ( best.isNull() ) best = thought;
	if ( best.isNull() )
	{
		static const QStringList refused = { "SAFETY", "IMAGE_SAFETY", "PROHIBITED_CONTENT", "IMAGE_PROHIBITED_CONTENT", "BLOCKLIST", "SPII",
		                                     "RECITATION", "IMAGE_RECITATION", "IMAGE_OTHER" };
		const QString reason = candidate.value( "finishReason" ).toString();
		if ( refused.contains( reason ) ) refusal = reason;
	}
	words = words.trimmed();
	return best;
}

bool MakePicture( const QString& apiKey, const QString& description, const QList<QByteArray>& references, const QString& aspect,
                  const Cancelled& cancelled, const Progress& progress, Picture& out, QString& error )
{
	out = Picture();
	error.clear();
	if ( apiKey.isEmpty() )
	{
		error = QStringLiteral( "Making a picture needs the Gemini API key - add it in Settings (aistudio.google.com gives one)." );
		return false;
	}
	QSettings settings;
	const QString remembered = settings.value( "qAniqAI/imageModel" ).toString().trimmed();
	QStringList models;
	if ( !remembered.isEmpty() ) models << remembered;
	bool listed = false;
	auto listModels = [&]()
	{
		if ( listed ) return;
		listed = true;
		if ( progress ) progress( QStringLiteral( "Finding the picture models of your Gemini key..." ) );
		QString listError;
		QStringList found = PictureModels( apiKey, cancelled, listError );
		// (no list: Google's picture models as named in 2026)
		if ( found.isEmpty() ) found = QStringList{ "gemini-2.5-flash-image", "gemini-3-pro-image-preview", "imagen-4.0-generate-001" };
		for ( const QString& f : found )
			if ( !models.contains( f ) ) models << f;
	};
	if ( models.isEmpty() ) listModels();

	QStringList tried; // "model (why not)"
	bool quotaOnly = true;
	for ( int i = 0; i < models.size(); ++i )
	{
		if ( cancelled && cancelled() )
		{
			error = QStringLiteral( "Cancelled." );
			return false;
		}
		const QString model  = models[i];
		const bool    imagen = model.startsWith( "imagen", Qt::CaseInsensitive );
		if ( imagen && !references.isEmpty() ) continue; // (Imagen makes pictures from words only)
		QString shape = aspect;
		int busyTries = 0;
		for ( ;; )
		{
			if ( progress ) progress( QStringLiteral( "Making the picture with %1 (10 to 60 seconds)..." ).arg( model ) );
			const QByteArray body = imagen ? imagenBody( description, shape ) : geminiBody( description, references, shape );
			const QString url = QStringLiteral( "%1/models/%2:%3" ).arg( QString::fromUtf8( kApi ), model, imagen ? QStringLiteral( "predict" ) : QStringLiteral( "generateContent" ) );
			QByteArray reply;
			int status = 0;
			if ( !Call( url, apiKey, body, 180000, cancelled, reply, status, error ) ) return false; // cancelled, no connection, the harness
			const QString detail = errorDetail( reply );
			if ( status == 200 )
			{
				QString words, refusal;
				const QImage image = pictureIn( QJsonDocument::fromJson( reply ).object(), imagen, words, refusal );
				if ( !image.isNull() )
				{
					out.image = image;
					out.words = words;
					out.model = model;
					if ( model != remembered ) settings.setValue( "qAniqAI/imageModel", model );
					return true;
				}
				if ( !refusal.isEmpty() )
				{
					error = QStringLiteral( "Gemini would not make this picture (%1)%2. Ask for something else, or say it another way." )
					            .arg( refusal, words.isEmpty() ? QString() : QStringLiteral( ": \"%1\"" ).arg( words.left( 300 ) ) );
					return false;
				}
				quotaOnly = false;
				tried << QStringLiteral( "%1 (answered in words only%2)" ).arg( model, words.isEmpty() ? QString() : QStringLiteral( ": \"%1\"" ).arg( words.left( 200 ) ) );
				break;
			}
			// a model that does not know the shape asked for: once more without it
			if ( status == 400 && !shape.isEmpty()
			     && ( detail.contains( "aspect", Qt::CaseInsensitive ) || detail.contains( "imageConfig", Qt::CaseInsensitive ) || detail.contains( "image_config", Qt::CaseInsensitive ) ) )
			{
				shape.clear();
				continue;
			}
			// busy: twice more, 3 and 8 s later
			if ( ( status == 500 || status == 502 || status == 503 || status == 504 ) && busyTries < 2 )
			{
				if ( progress ) progress( QStringLiteral( "Gemini is busy (%1) - trying again in a few seconds..." ).arg( status ) );
				if ( !wait( busyTries == 0 ? 3000 : 8000, cancelled ) )
				{
					error = QStringLiteral( "Cancelled." );
					return false;
				}
				++busyTries;
				continue;
			}
			// a model this key cannot use (not found, not on its plan, no quota for it): the next one
			const bool modelProblem = status == 404 || status == 403 || status == 429
			                          || ( status == 400 && ( detail.contains( "model", Qt::CaseInsensitive ) || detail.contains( "not supported", Qt::CaseInsensitive )
			                                                  || detail.contains( "modalit", Qt::CaseInsensitive ) || detail.contains( "not available", Qt::CaseInsensitive ) ) );
			if ( !modelProblem )
			{
				error = QStringLiteral( "Gemini answered HTTP %1%2" ).arg( status ).arg( detail.isEmpty() ? QString() : QStringLiteral( ": " ) + detail );
				if ( status == 400 && detail.contains( "API key", Qt::CaseInsensitive ) ) error += QStringLiteral( "\nCheck the API key in Settings." );
				return false;
			}
			if ( status != 429 ) quotaOnly = false;
			tried << QStringLiteral( "%1 (HTTP %2%3)" ).arg( model ).arg( status ).arg( detail.isEmpty() ? QString() : QStringLiteral( ": " ) + detail.section( '\n', 0, 0 ).left( 160 ) );
			if ( model == remembered ) settings.remove( "qAniqAI/imageModel" );
			break;
		}
		listModels(); // the remembered model did not do it: the others of the key
	}
	if ( tried.isEmpty() )
	{
		error = QStringLiteral( "Your Gemini key has no model that makes pictures." );
		return false;
	}
	error = QStringLiteral( "No picture model of your Gemini key could make it - %1." ).arg( tried.join( QStringLiteral( "; " ) ) );
	if ( quotaOnly )
		error += QStringLiteral( "\nThe picture models need a key with billing turned on (Google AI Studio > Billing), or today's quota is used up - try again later." );
	return false;
}

bool AskJson( const QString& provider, const QString& apiKey, const QString& model, const QString& question,
              const QList<QByteArray>& pictures, const Cancelled& cancelled, QJsonObject& out, QString& error )
{
	out = QJsonObject();
	error.clear();
	const QString who = AiProvider::Name( provider );
	if ( apiKey.isEmpty() )
	{
		error = QStringLiteral( "This needs the %1 API key - add it in Settings (%2 gives one)." ).arg( who, AiProvider::KeyPage( provider ) );
		return false;
	}
	AiProvider::Options options;
	options.jsonOnly = true;
	const QList<AiProvider::Turn> turns{ { QStringLiteral( "user" ), question, pictures } };
	// Gemini: Google's current Flash model when the chosen one is not found; the others say so
	QStringList models{ model.trimmed().isEmpty() ? AiProvider::DefaultModel( provider ) : model.trimmed() };
	if ( provider == QLatin1String( "gemini" ) && !models.contains( "gemini-flash-latest" ) ) models << QStringLiteral( "gemini-flash-latest" );
	for ( const QString& m : models )
	{
		int busyTries = 0;
		for ( ;; )
		{
			const AiProvider::Request request = AiProvider::Build( provider, apiKey, m, QString(), turns, options );
			QByteArray reply;
			int status = 0;
			if ( !Call( request, who, AiProvider::Timeout( provider ), cancelled, reply, status, error ) ) return false;
			const QString detail = errorDetail( reply );
			if ( ( status == 429 || status == 500 || status == 502 || status == 503 || status == 504 ) && busyTries < 2 )
			{
				if ( !wait( busyTries == 0 ? 3000 : 8000, cancelled ) )
				{
					error = QStringLiteral( "Cancelled." );
					return false;
				}
				++busyTries;
				continue;
			}
			if ( status == 529 && busyTries < 2 ) // (Anthropic's "overloaded")
			{
				if ( !wait( busyTries == 0 ? 3000 : 8000, cancelled ) )
				{
					error = QStringLiteral( "Cancelled." );
					return false;
				}
				++busyTries;
				continue;
			}
			if ( AiProvider::FallbacksRefused( status, detail ) && options.fallbacks )
			{
				options.fallbacks = false; // (asked again without Claude's fallbacks)
				continue;
			}
			if ( AiProvider::ModelMissing( status, detail ) )
				break; // (the next model)
			if ( status != 200 )
			{
				error = QStringLiteral( "%1 answered HTTP %2%3" ).arg( who ).arg( status ).arg( detail.isEmpty() ? QString() : QStringLiteral( ": " ) + detail );
				return false;
			}
			AiProvider::Answer answer;
			if ( !AiProvider::Read( provider, reply, answer, error ) ) return false;
			if ( !answer.declined.isEmpty() )
			{
				error = QStringLiteral( "%1 would not answer: %2" ).arg( who, answer.declined );
				return false;
			}
			const QString& text = answer.text;
			const int from = static_cast<int>( text.indexOf( '{' ) ), to = static_cast<int>( text.lastIndexOf( '}' ) );
			const QJsonDocument doc = ( from >= 0 && to > from ) ? QJsonDocument::fromJson( text.mid( from, to - from + 1 ).toUtf8() ) : QJsonDocument();
			if ( !doc.isObject() )
			{
				error = text.trimmed().isEmpty() ? QStringLiteral( "%1 gave no answer." ).arg( who )
				                                 : QStringLiteral( "%1's answer could not be read: \"%2\"" ).arg( who, text.simplified().left( 200 ) );
				return false;
			}
			out = doc.object();
			return true;
		}
	}
	error = QStringLiteral( "The model \"%1\" is not available - choose another in Settings." ).arg( model );
	return false;
}

}
