//##########################################################################
//#  Leica Cloud Mapper AI - what the AI and Tripo have used: tokens counted #
//#  from each answer, Tripo's jobs and credits (kept on this computer)     #
//##########################################################################

#include "ccAiUsage.h"

#include <QJsonDocument>
#include <QJsonObject>
#include <QSettings>
#include <QStringList>
#include <QUrl>

namespace AiUsage
{
namespace
{
	// (kept in the settings, group qAniqAI/usage: "ai/<provider>/<day>" = "requests prompt output cached", the Tripo
	// jobs, its last balance, the budgets)
	QString dayKey( const QString& provider, const QDate& day )
	{
		return QStringLiteral( "ai/%1/%2" ).arg( provider, day.toString( Qt::ISODate ) );
	}

	Tokens read( QSettings& s, const QString& key )
	{
		Tokens t;
		const QStringList v = s.value( key ).toString().split( ' ', Qt::SkipEmptyParts );
		if ( v.size() >= 4 )
		{
			t.requests = v[0].toLongLong();
			t.prompt   = v[1].toLongLong();
			t.output   = v[2].toLongLong();
			t.cached   = v[3].toLongLong();
		}
		return t;
	}

	qint64 number( const QJsonObject& o, const char* key ) { return static_cast<qint64>( o.value( QLatin1String( key ) ).toDouble() ); }
}

QString ProviderOf( const QString& url )
{
	const QString host = QUrl( url ).host().toLower();
	if ( host.contains( QLatin1String( "googleapis.com" ) ) ) return QStringLiteral( "gemini" );
	if ( host.contains( QLatin1String( "openai.com" ) ) ) return QStringLiteral( "openai" );
	if ( host.contains( QLatin1String( "anthropic.com" ) ) ) return QStringLiteral( "claude" );
	return QString();
}

void Record( const QString& provider, const QByteArray& reply )
{
	if ( provider.isEmpty() ) return;
	const QJsonObject o = QJsonDocument::fromJson( reply ).object();
	qint64 prompt = 0, output = 0, cached = 0;
	if ( o.contains( QLatin1String( "usageMetadata" ) ) ) // Gemini
	{
		const QJsonObject u = o.value( QLatin1String( "usageMetadata" ) ).toObject();
		prompt = number( u, "promptTokenCount" );
		output = number( u, "candidatesTokenCount" ) + number( u, "thoughtsTokenCount" );
		cached = number( u, "cachedContentTokenCount" );
	}
	else if ( o.contains( QLatin1String( "usage" ) ) ) // OpenAI (chat or responses), Anthropic
	{
		const QJsonObject u = o.value( QLatin1String( "usage" ) ).toObject();
		prompt = number( u, "prompt_tokens" ) + number( u, "input_tokens" ) + number( u, "cache_read_input_tokens" ) + number( u, "cache_creation_input_tokens" );
		output = number( u, "completion_tokens" ) + number( u, "output_tokens" );
		cached = number( u, "cache_read_input_tokens" ) + number( u.value( QLatin1String( "prompt_tokens_details" ) ).toObject(), "cached_tokens" )
		       + number( u.value( QLatin1String( "input_tokens_details" ) ).toObject(), "cached_tokens" );
	}
	QSettings s;
	s.beginGroup( QStringLiteral( "qAniqAI/usage" ) );
	// the model that really answered, as the AI names it (Gemini's modelVersion; OpenAI's and Anthropic's model): the one
	// chosen in Settings, or the fallback taken when it was not found (the user: "debug if it using only 3.8 gemini")
	const QString answeredBy = o.value( QLatin1String( "modelVersion" ) ).toString( o.value( QLatin1String( "model" ) ).toString() );
	if ( !answeredBy.isEmpty() )
	{
		s.setValue( QStringLiteral( "lastModel/%1" ).arg( provider ), answeredBy );
		s.setValue( QStringLiteral( "lastModelAt/%1" ).arg( provider ), QDateTime::currentDateTime().toString( Qt::ISODate ) );
	}
	const QString key = dayKey( provider, QDate::currentDate() );
	Tokens t = read( s, key );
	t.requests += 1;
	t.prompt   += prompt;
	t.output   += output;
	t.cached   += cached;
	s.setValue( key, QStringLiteral( "%1 %2 %3 %4" ).arg( t.requests ).arg( t.prompt ).arg( t.output ).arg( t.cached ) );
	// (only the last two months kept)
	const QDate oldest = QDate::currentDate().addDays( -62 );
	s.beginGroup( QStringLiteral( "ai/%1" ).arg( provider ) );
	for ( const QString& day : s.childKeys() )
		if ( QDate::fromString( day, Qt::ISODate ).isValid() && QDate::fromString( day, Qt::ISODate ) < oldest ) s.remove( day );
	s.endGroup();
	s.endGroup();
}

Tokens Today( const QString& provider )
{
	QSettings s;
	s.beginGroup( QStringLiteral( "qAniqAI/usage" ) );
	return read( s, dayKey( provider, QDate::currentDate() ) );
}

Tokens ThisMonth( const QString& provider )
{
	QSettings s;
	s.beginGroup( QStringLiteral( "qAniqAI/usage" ) );
	Tokens sum;
	const QDate today = QDate::currentDate();
	for ( QDate d( today.year(), today.month(), 1 ); d <= today; d = d.addDays( 1 ) )
	{
		const Tokens t = read( s, dayKey( provider, d ) );
		sum.requests += t.requests;
		sum.prompt   += t.prompt;
		sum.output   += t.output;
		sum.cached   += t.cached;
	}
	return sum;
}

QString LastModel( const QString& provider, QDateTime& when )
{
	QSettings s;
	when = QDateTime::fromString( s.value( QStringLiteral( "qAniqAI/usage/lastModelAt/%1" ).arg( provider ) ).toString(), Qt::ISODate );
	return s.value( QStringLiteral( "qAniqAI/usage/lastModel/%1" ).arg( provider ) ).toString();
}

qint64 Budget( const QString& provider )
{
	QSettings s;
	return s.value( QStringLiteral( "qAniqAI/usage/budget/%1" ).arg( provider ), 0 ).toLongLong();
}

void SetBudget( const QString& provider, qint64 tokens )
{
	QSettings s;
	s.setValue( QStringLiteral( "qAniqAI/usage/budget/%1" ).arg( provider ), std::max<qint64>( 0, tokens ) );
}

#if LCM_WITH_TRIPO
void RecordTripo( const QString& kind, double credits )
{
	QSettings s;
	QStringList jobs = s.value( QStringLiteral( "qAniqAI/usage/tripo/jobs" ) ).toStringList();
	jobs.prepend( QStringLiteral( "%1|%2|%3" ).arg( QDateTime::currentDateTime().toString( Qt::ISODate ), kind ).arg( credits ) );
	while ( jobs.size() > 30 ) jobs.removeLast();
	s.setValue( QStringLiteral( "qAniqAI/usage/tripo/jobs" ), jobs );
}

QList<TripoJob> TripoJobs()
{
	QSettings s;
	QList<TripoJob> out;
	for ( const QString& line : s.value( QStringLiteral( "qAniqAI/usage/tripo/jobs" ) ).toStringList() )
	{
		const QStringList p = line.split( '|' );
		if ( p.size() < 3 ) continue;
		TripoJob j;
		j.when    = QDateTime::fromString( p[0], Qt::ISODate );
		j.kind    = p[1];
		j.credits = p[2].toDouble();
		out << j;
	}
	return out;
}

double TripoUsedThisMonth()
{
	const QDate today = QDate::currentDate();
	double used = 0.0;
	for ( const TripoJob& j : TripoJobs() )
		if ( j.when.date().year() == today.year() && j.when.date().month() == today.month() ) used += j.credits;
	return used;
}

void RememberTripoBalance( double credits )
{
	QSettings s;
	s.setValue( QStringLiteral( "qAniqAI/usage/tripo/balance" ), credits );
	s.setValue( QStringLiteral( "qAniqAI/usage/tripo/checked" ), QDateTime::currentDateTime().toString( Qt::ISODate ) );
}

double TripoBalance( QDateTime& checked )
{
	QSettings s;
	checked = QDateTime::fromString( s.value( QStringLiteral( "qAniqAI/usage/tripo/checked" ) ).toString(), Qt::ISODate );
	return s.value( QStringLiteral( "qAniqAI/usage/tripo/balance" ), -1.0 ).toDouble();
}
#endif

QString Short( qint64 tokens )
{
	if ( tokens >= 1000000 ) return QStringLiteral( "%1 M" ).arg( tokens / 1.0e6, 0, 'f', 1 );
	if ( tokens >= 1000 ) return QStringLiteral( "%1 k" ).arg( ( tokens + 500 ) / 1000 );
	return QString::number( tokens );
}
}
