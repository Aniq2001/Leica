//##########################################################################
//#  Leica Cloud Mapper AI - what is done to an AI reply before the user    #
//#  reads it, and to what is sent (see ccAiReply.h)                        #
//##########################################################################

#include "ccAiReply.h"

#include "ccAiProvider.h"

#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QList>
#include <QRegularExpression>

namespace AiReply
{

// The texts the user reads from this file, one row each (name, text), so they can move to a file later
struct NamedText
{
	const char* name;
	const char* text;
};
static const NamedText kTexts[] = {
	{ "spending_cap_gemini", "Google has stopped the AI for this month: the spending limit on this AI key is reached. It can be raised at "
	                         "ai.studio/spend, or pick ChatGPT or Claude in Settings. Jobs that work without the AI still work." },
	{ "spending_cap_openai", "OpenAI has stopped the AI: the account of this AI key has no credit left. Credit can be added at "
	                         "platform.openai.com (Billing), or pick Gemini or Claude in Settings. Jobs that work without the AI still work." },
	{ "spending_cap_claude", "Anthropic has stopped the AI: the account of this AI key has no credit left. Credit can be bought at "
	                         "console.anthropic.com (Plans & Billing), or pick Gemini or ChatGPT in Settings. Jobs that work without the AI still work." },
	{ "only_thinking", "The AI sent back only its own working notes, not an answer. Please ask again." },
};

QString Text( const char* name )
{
	for ( const NamedText& t : kTexts )
		if ( qstrcmp( t.name, name ) == 0 ) return QString::fromUtf8( t.text );
	return QString();
}

//! letters of Chinese, Japanese or Korean (and their punctuation and full-width forms)
static const QRegularExpression& cjk()
{
	static const QRegularExpression rx( QStringLiteral( "[\\x{2E80}-\\x{9FFF}\\x{3000}-\\x{303F}\\x{FF00}-\\x{FFEF}\\x{AC00}-\\x{D7AF}]" ) );
	return rx;
}

//! The answer after reasoning written in numbered steps ("1. Understand the Goal: ... 4. Refine: ...")
static QString afterSteps( const QString& text )
{
	// the answer glued to the reasoning's last sentence: "Ensure no JSON block is included.I have built a coloured 3D model"
	static const QRegularExpression glued( QStringLiteral( "[.!?)\\]](?=[A-Z])" ) );
	const QRegularExpressionMatch g = glued.match( text );
	if ( g.hasMatch() ) return text.mid( g.capturedEnd() );
	// ... or on a line of its own: the first line that is not a step, a heading ("Thinking Process:"), indented or a bullet
	static const QRegularExpression notAnswer( QStringLiteral( "^(?:\\s|[*\\-\\x{2022}]|\\d{1,2}\\.\\s|[^\\n]{0,40}:\\s*$)" ) );
	const QStringList lines = text.split( '\n' );
	int at = 0;
	bool inSteps = false;
	for ( const QString& line : lines )
	{
		const bool blank = line.trimmed().isEmpty();
		if ( !blank && QRegularExpression( QStringLiteral( "^\\s{0,3}\\d{1,2}\\.\\s" ) ).match( line ).hasMatch() ) inSteps = true;
		if ( !blank && inSteps && !notAnswer.match( line ).hasMatch() ) return text.mid( at );
		at += line.size() + 1;
	}
	if ( inSteps ) return QString();
	// no numbered steps ("**Thinking**", a paragraph): what follows the first blank line
	const QRegularExpressionMatch gap = QRegularExpression( QStringLiteral( "\\n\\s*\\n" ) ).match( text );
	return gap.hasMatch() ? text.mid( gap.capturedEnd() ) : QString();
}

QString WithoutLeakedThinking( const QString& answer, const QString& userText, bool* leaked )
{
	if ( leaked ) *leaked = false;
	static const QRegularExpression start(
	    QStringLiteral( "^\\s*(?:thought\\b|thinking\\s+process\\b|\\*\\*\\s*thinking|understand(?:ing)?\\s+the\\s+goal\\b|\\x{601D}\\x{8003}\\x{8FC7}\\x{7A0B}|\\x{601D}\\x{8003}|\\x{5206}\\x{6790})" ),
	    QRegularExpression::CaseInsensitiveOption ); // (Chinese "thinking process", "thinking", "analysis")
	const QRegularExpressionMatch m = start.match( answer );
	if ( !m.hasMatch() ) return answer;
	const QString marker  = m.captured( 0 ).trimmed();
	const bool    inCjk   = cjk().match( marker ).hasMatch();
	const bool    userCjk = cjk().match( userText ).hasMatch();
	// (a Chinese answer to a Chinese request may well open with "analysis": there only "thinking process" is the model's own)
	if ( inCjk && userCjk && !marker.startsWith( QStringLiteral( "思考过程" ) ) ) return answer;
	if ( leaked ) *leaked = true;
	QString rest;
	if ( inCjk && !userCjk )
	{
		// reasoning in another script than the request's: the answer starts after its last character in that script
		int last = 0;
		for ( QRegularExpressionMatchIterator it = cjk().globalMatch( answer ); it.hasNext(); ) last = static_cast<int>( it.next().capturedEnd() );
		rest = answer.mid( last );
	}
	else
	{
		rest = afterSteps( answer.mid( m.capturedEnd() ) );
	}
	rest = rest.trimmed();
	// (what is left must hold words: a stray full stop is nothing)
	static const QRegularExpression words( QStringLiteral( "[A-Za-z\\x{00C0}-\\x{024F}\\x{2E80}-\\x{9FFF}]{2}" ) );
	return words.match( rest ).hasMatch() ? rest : QString();
}

QString NoMoneyLeft( const QString& provider, int status, const QByteArray& body )
{
	const QString detail = AiProvider::ErrorDetail( body ) + QLatin1Char( ' ' ) + QString::fromUtf8( body );
	auto has = [&]( const char* words ) { return detail.contains( QLatin1String( words ), Qt::CaseInsensitive ); };
	// (Gemini: "Your project has exceeded its monthly spending cap. Please go to AI Studio at https://ai.studio/spend ...")
	const bool gemini = status == 429 && ( has( "spending cap" ) || has( "spend cap" ) );
	// (OpenAI: 429 "You exceeded your current quota, please check your plan and billing details", code insufficient_quota)
	const bool openai = status == 429 && has( "insufficient_quota" );
	// (Anthropic: 400 "Your credit balance is too low to access the Anthropic API ...")
	const bool claude = ( status == 400 || status == 402 || status == 403 ) && has( "credit balance" );
	if ( !gemini && !openai && !claude ) return QString();
	const QString who = gemini ? QStringLiteral( "gemini" ) : openai ? QStringLiteral( "openai" ) : claude ? QStringLiteral( "claude" ) : provider;
	return Text( who == QLatin1String( "openai" ) ? "spending_cap_openai" : who == QLatin1String( "claude" ) ? "spending_cap_claude" : "spending_cap_gemini" );
}

QString ForAi( const QString& text )
{
	QString out = text;
	// the Windows user folder: "~"
	const QString home = QDir::homePath();
	if ( home.size() > 3 )
	{
		out.replace( home, QStringLiteral( "~" ), Qt::CaseInsensitive );
		out.replace( QDir::toNativeSeparators( home ), QStringLiteral( "~" ), Qt::CaseInsensitive );
	}
	// absolute paths - on a drive ("C:\", "D:/"), a share ("\\server\share\"), in the user folder ("~\") - shortened to the
	// file's name, or the last folder's when the path ends with a folder
	static const QRegularExpression path( QStringLiteral( "(?<![\\w~])(?:[A-Za-z]:[\\\\/]|\\\\\\\\[^\\\\/\\s]+[\\\\/]|~[\\\\/])((?:[^\\\\/:*?\"<>|\\r\\n]+[\\\\/])*)" ) );
	static const QRegularExpression fileName( QStringLiteral( "[^\\\\/:*?\"<>|\\r\\n]*?\\.[A-Za-z0-9]{1,6}(?![\\w-])" ) );
	static const QRegularExpression word( QStringLiteral( "[^\\s\\\\/:*?\"<>|,;)\\]]*" ) );
	static const QRegularExpression slash( QStringLiteral( "[\\\\/]" ) );
	int pos = 0;
	for ( ;; )
	{
		const QRegularExpressionMatch m = path.match( out, pos );
		if ( !m.hasMatch() ) break;
		const int after = static_cast<int>( m.capturedEnd() );
		QRegularExpressionMatch tail = fileName.match( out, after, QRegularExpression::NormalMatch, QRegularExpression::AnchorAtOffsetMatchOption );
		if ( !tail.hasMatch() ) tail = word.match( out, after, QRegularExpression::NormalMatch, QRegularExpression::AnchorAtOffsetMatchOption );
		QString name = tail.captured( 0 );
		const int end = after + static_cast<int>( name.size() );
		if ( name.isEmpty() )
		{
			const QStringList folders = m.captured( 1 ).split( slash, Qt::SkipEmptyParts );
			name = folders.isEmpty() ? QStringLiteral( "a folder" ) : folders.last();
		}
		out.replace( static_cast<int>( m.capturedStart() ), end - static_cast<int>( m.capturedStart() ), name );
		pos = static_cast<int>( m.capturedStart() ) + static_cast<int>( name.size() );
	}
	return out;
}

bool AsksBack( const QString& answer )
{
	static const QRegularExpression question( QStringLiteral( "[?\\x{FF1F}]\\s*(?:\\*\\*)?\\s*$" ), QRegularExpression::MultilineOption );
	return question.match( answer ).hasMatch();
}

bool Mocked()
{
	return !qEnvironmentVariableIsEmpty( "LCM_HARNESS_REPLIES" );
}

bool NextMockReply( const QString& kind, Canned& reply )
{
	static QList<Canned> replies;
	static QList<bool>   used;
	static bool          read = false;
	if ( !read )
	{
		read = true;
		QFile file( qEnvironmentVariable( "LCM_HARNESS_REPLIES" ) );
		if ( file.open( QIODevice::ReadOnly | QIODevice::Text ) )
		{
			for ( const QByteArray& line : file.readAll().split( '\n' ) )
			{
				const QJsonObject o = QJsonDocument::fromJson( line ).object();
				if ( o.isEmpty() ) continue;
				Canned c;
				c.status = o.value( "status" ).toInt();
				const QJsonValue body = o.value( "body" );
				c.body = body.isString() ? body.toString().toUtf8() : QJsonDocument( body.toObject() ).toJson( QJsonDocument::Compact );
				bool number = false;
				const int seconds = o.value( "headers" ).toObject().value( "Retry-After" ).toString().toInt( &number );
				if ( number ) c.retryAfterMs = seconds * 1000;
				c.forKind = o.value( "for" ).toString();
				replies << c;
				used << false;
			}
		}
	}
	const bool summary = kind == QLatin1String( "summary" );
	for ( int i = 0; i < replies.size(); ++i )
	{
		if ( used[i] || ( replies[i].forKind == QLatin1String( "summary" ) ) != summary ) continue;
		used[i] = true;
		reply   = replies[i];
		return true;
	}
	return false;
}

}
