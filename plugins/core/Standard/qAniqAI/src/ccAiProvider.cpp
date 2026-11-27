//##########################################################################
//#  Leica Cloud Mapper AI - the AI that answers: Gemini (Google), ChatGPT  #
//#  (OpenAI) or Claude (Anthropic), chosen in Settings with its model      #
//##########################################################################

#include "ccAiProvider.h"

#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkRequest>
#include <QRegularExpression>
#include <QSettings>
#include <QSet>

#include <algorithm>

namespace AiProvider
{

QString HarnessRequestFile()
{
	const QString file = qEnvironmentVariable( "LCM_HARNESS_REQUEST_FILE" );
	if ( file.isEmpty() || !file.contains( '*' ) ) return file;
	// (the first number not taken, so the requests of an earlier run in the same folder are kept too)
	static int next = 1;
	for ( ; next < 100000; ++next )
	{
		const QString numbered = QString( file ).replace( '*', QStringLiteral( "%1" ).arg( next, 3, 10, QChar( '0' ) ) );
		if ( !QFileInfo::exists( numbered ) )
		{
			++next;
			return numbered;
		}
	}
	return QString( file ).replace( '*', QStringLiteral( "overflow" ) );
}

static const char* kGemini    = "https://generativelanguage.googleapis.com/v1beta";
static const char* kOpenAi    = "https://api.openai.com/v1";
static const char* kAnthropic = "https://api.anthropic.com/v1";
//! the Claude API version sent with every request (no temperature / top_p / top_k on it: none are sent)
static const char* kAnthropicVersion = "2026-10-21";

QStringList All()
{
	return { QStringLiteral( "gemini" ), QStringLiteral( "openai" ), QStringLiteral( "claude" ) };
}

QString Name( const QString& provider )
{
	if ( provider == QLatin1String( "openai" ) ) return QStringLiteral( "ChatGPT" );
	if ( provider == QLatin1String( "claude" ) ) return QStringLiteral( "Claude" );
	return QStringLiteral( "Gemini" );
}

QString Company( const QString& provider )
{
	if ( provider == QLatin1String( "openai" ) ) return QStringLiteral( "OpenAI" );
	if ( provider == QLatin1String( "claude" ) ) return QStringLiteral( "Anthropic" );
	return QStringLiteral( "Google" );
}

QString KeyPage( const QString& provider )
{
	if ( provider == QLatin1String( "openai" ) ) return QStringLiteral( "platform.openai.com/api-keys" );
	if ( provider == QLatin1String( "claude" ) ) return QStringLiteral( "console.anthropic.com" );
	return QStringLiteral( "aistudio.google.com" );
}

QString KeySetting( const QString& provider )
{
	// (the user edition keeps its keys apart - "user/apiKey" and so on, in the same group: both editions share one settings store
	// on a PC, and the user edition must never take the developer's key; each user enters their own. Aniq, 27 Nov 2026: "the API
	// can be use ONLY ON DEVELOPER SIDE" - "never use my key". A user edition that had a key saved before keeps it under the old
	// name, unread: entered once again)
#if defined( LCM_USER_KEYS ) && LCM_USER_KEYS
	const QString prefix = QStringLiteral( "user/" );
#else
	const QString prefix;
#endif
	if ( provider == QLatin1String( "openai" ) ) return prefix + QStringLiteral( "openaiKey" );
	if ( provider == QLatin1String( "claude" ) ) return prefix + QStringLiteral( "claudeKey" );
	return prefix + QStringLiteral( "apiKey" );
}

QString EnvName( const QString& provider )
{
	if ( provider == QLatin1String( "openai" ) ) return QStringLiteral( "LCM_OPENAI_API_KEY" );
	if ( provider == QLatin1String( "claude" ) ) return QStringLiteral( "LCM_CLAUDE_API_KEY" );
	return QStringLiteral( "LCM_GEMINI_API_KEY" );
}

QString EnvKey( const QString& provider )
{
	// (the developer's key from his own Windows environment, Aniq 27 Nov 2026: "make it env just for developer (me) only" - it
	// is read, never written to Settings, a file or a setup; the user edition has no such code at all)
#if defined( LCM_USER_KEYS ) && LCM_USER_KEYS
	Q_UNUSED( provider );
	return QString();
#else
	return qEnvironmentVariable( EnvName( provider ).toLatin1().constData() ).trimmed();
#endif
}

QString EffectiveKey( const QString& provider, const QString& savedKey )
{
	const QString env = EnvKey( provider );
	return env.isEmpty() ? savedKey : env;
}

QString ModelSetting( const QString& provider )
{
	if ( provider == QLatin1String( "openai" ) ) return QStringLiteral( "openaiModel" );
	if ( provider == QLatin1String( "claude" ) ) return QStringLiteral( "claudeModel" );
	return QStringLiteral( "model" );
}

QString DefaultModel( const QString& provider )
{
	// the newest of each (the user, 4 Nov 2026: "i want it latest model"): GPT-6.1 Terra (26 Oct 2026), Claude Opus 5.5,
	// Gemini 4 Argon (Google's flagship, out 13 Oct 2026)
	if ( provider == QLatin1String( "openai" ) ) return QStringLiteral( "gpt-6.1-terra" );
	if ( provider == QLatin1String( "claude" ) ) return QStringLiteral( "claude-opus-5-5" );
	return QStringLiteral( "gemini-4-argon" );
}

int Timeout( const QString& provider )
{
	return provider == QLatin1String( "gemini" ) ? 120000 : 300000;
}

QString ModelLabel( const QString& provider, const QString& id )
{
	const QStringList parts = id.split( '-', Qt::SkipEmptyParts );
	if ( provider == QLatin1String( "openai" ) )
	{
		// "gpt-5-mini": "GPT-5 mini"; "o4-mini" stays
		if ( !id.startsWith( QLatin1String( "gpt-" ) ) || parts.size() < 2 ) return id;
		return QStringLiteral( "GPT-" ) + parts.at( 1 ) + ( parts.size() > 2 ? QStringLiteral( " " ) + parts.mid( 2 ).join( ' ' ) : QString() );
	}
	// "claude-opus-5-5": "Claude Opus 5.5" (a date at the end left out); "gemini-flash-latest": "Gemini Flash (latest)"
	QStringList words;
	QString     number;
	for ( const QString& p : parts )
	{
		static const QRegularExpression small( "^\\d{1,2}$" ), date( "^\\d{6,8}$" );
		if ( small.match( p ).hasMatch() && provider == QLatin1String( "claude" ) )
		{
			number += ( number.isEmpty() ? QString() : QStringLiteral( "." ) ) + p;
			continue;
		}
		if ( !number.isEmpty() ) { words << number; number.clear(); }
		if ( date.match( p ).hasMatch() ) continue;
		if ( p == QLatin1String( "latest" ) || p == QLatin1String( "preview" ) || p == QLatin1String( "exp" ) )
			words << QStringLiteral( "(%1)" ).arg( p == QLatin1String( "exp" ) ? QStringLiteral( "experimental" ) : p );
		else
			words << p.left( 1 ).toUpper() + p.mid( 1 );
	}
	if ( !number.isEmpty() ) words << number;
	return words.join( ' ' );
}

QList<Model> KnownModels( const QString& provider )
{
	QStringList ids;
	if ( provider == QLatin1String( "openai" ) )
		ids = { "gpt-6.1-terra", "gpt-6-astra", "gpt-5", "gpt-5-mini", "gpt-5-nano" };
	else if ( provider == QLatin1String( "claude" ) )
		ids = { "claude-opus-5-5", "claude-sonnet-5-5", "claude-haiku-5-5", "claude-fable-5-1", "claude-opus-5" };
	else
		ids = { DefaultModel( provider ), "gemini-3.8-flash", "gemini-flash-latest", "gemini-flash-lite-latest" };
	QList<Model> models;
	for ( const QString& id : ids ) models.append( { id, ModelLabel( provider, id ) } );
	return models;
}

//! the Claude models with Anthropic's own fallback for a request they decline ("fallbacks": "default")
static bool hasFallbacks( const QString& model )
{
	static const QSet<QString> models{ "claude-fable-5-1", "claude-fable-5", "claude-opus-5-5", "claude-opus-5", "claude-sonnet-5-5" };
	return models.contains( model );
}

//! one header of a request
static QPair<QByteArray, QByteArray> header( const char* name, const QByteArray& value )
{
	return qMakePair( QByteArray( name ), value );
}

static QString mimeOf( const QByteArray& picture )
{
	return picture.startsWith( "\x89PNG" ) ? QStringLiteral( "image/png" ) : QStringLiteral( "image/jpeg" );
}

QString Effort()
{
	QSettings settings;
	// (never chosen: Max, as PostTerra CloudMapper's shared High - Aniq: "High, like Anthony", 18 Nov 2026; was Auto. A level
	// picked in the panel's Effort menu is saved and stays)
	const QString e = settings.value( "qAniqAI/aiEffort", "max" ).toString().trimmed().toLower();
	return ( e == "low" || e == "medium" || e == "high" || e == "max" ) ? e : QStringLiteral( "auto" );
}

void SetEffort( const QString& effort )
{
	QSettings settings;
	settings.setValue( "qAniqAI/aiEffort", effort.trimmed().toLower() );
}

QString EffortName( const QString& effort )
{
	const QString e = effort.trimmed().toLower();
	return e == "low" ? QStringLiteral( "Low" ) : e == "medium" ? QStringLiteral( "Medium" ) : e == "high" ? QStringLiteral( "High" )
	     : e == "max" ? QStringLiteral( "Max" ) : QStringLiteral( "Auto" );
}

Request Build( const QString& provider, const QString& apiKey, const QString& model, const QString& system,
               const QList<Turn>& turns, const Options& options )
{
	Request request;
	QJsonObject body;
	const QString effort = options.effort.isEmpty() ? Effort() : options.effort.trimmed().toLower();
	// (the thinking counts in the answer's room: more room for more thought)
	const int maxTokens = options.maxTokens > 0 ? options.maxTokens
	                    : ( provider == QLatin1String( "gemini" ) ? ( effort == "max" ? 32768 : effort == "high" ? 16384 : 8192 )
	                                                                : ( effort == "max" ? 32000 : 16000 ) );
	if ( provider == QLatin1String( "openai" ) )
	{
		// Chat Completions: the instructions are the first message
		QJsonArray messages;
		if ( !system.isEmpty() ) messages.append( QJsonObject{ { "role", "system" }, { "content", system } } );
		bool saysJson = system.contains( QLatin1String( "json" ), Qt::CaseInsensitive );
		for ( const Turn& t : turns )
		{
			saysJson = saysJson || t.text.contains( QLatin1String( "json" ), Qt::CaseInsensitive );
			QJsonObject message{ { "role", t.role == QLatin1String( "user" ) ? "user" : "assistant" } };
			if ( t.pictures.isEmpty() )
			{
				message["content"] = t.text;
			}
			else
			{
				QJsonArray content{ QJsonObject{ { "type", "text" }, { "text", t.text } } };
				for ( const QByteArray& p : t.pictures )
					content.append( QJsonObject{ { "type", "image_url" },
					                             { "image_url", QJsonObject{ { "url", QStringLiteral( "data:%1;base64,%2" ).arg( mimeOf( p ), QString::fromLatin1( p.toBase64() ) ) } } } } );
				message["content"] = content;
			}
			messages.append( message );
		}
		body["model"]                 = model;
		body["messages"]              = messages;
		body["max_completion_tokens"] = maxTokens; // (the thinking models count their thinking in it)
		// (how hard it reasons: the reasoning models only - o1, o3, o4, gpt-5 and later - others refuse the field)
		if ( effort != "auto" && model.contains( QRegularExpression( "^(o\\d|gpt-([5-9]|\\d\\d))", QRegularExpression::CaseInsensitiveOption ) ) )
			body["reasoning_effort"] = effort == "max" ? QStringLiteral( "high" ) : effort;
		if ( options.jsonOnly && saysJson ) body["response_format"] = QJsonObject{ { "type", "json_object" } }; // (OpenAI wants "json" said)
		request.url = QUrl( QStringLiteral( "%1/chat/completions" ).arg( QString::fromUtf8( kOpenAi ) ) );
		request.headers.append( header( "Authorization", "Bearer " + apiKey.toUtf8() ) );
	}
	else if ( provider == QLatin1String( "claude" ) )
	{
		// the Messages API: the instructions apart, cached (the same long text every turn); pictures before the words
		QJsonArray messages;
		for ( const Turn& t : turns )
		{
			QJsonObject message{ { "role", t.role == QLatin1String( "user" ) ? "user" : "assistant" } };
			if ( t.pictures.isEmpty() )
			{
				message["content"] = t.text;
			}
			else
			{
				QJsonArray content;
				for ( const QByteArray& p : t.pictures )
					content.append( QJsonObject{ { "type", "image" },
					                             { "source", QJsonObject{ { "type", "base64" }, { "media_type", mimeOf( p ) }, { "data", QString::fromLatin1( p.toBase64() ) } } } } );
				content.append( QJsonObject{ { "type", "text" }, { "text", t.text } } );
				message["content"] = content;
			}
			messages.append( message );
		}
		body["model"]      = model;
		body["max_tokens"] = maxTokens;
		if ( !system.isEmpty() )
			body["system"] = QJsonArray{ QJsonObject{ { "type", "text" }, { "text", system }, { "cache_control", QJsonObject{ { "type", "ephemeral" } } } } };
		body["messages"] = messages;
		request.url = QUrl( QStringLiteral( "%1/messages" ).arg( QString::fromUtf8( kAnthropic ) ) );
		request.headers.append( header( "x-api-key", apiKey.toUtf8() ) );
		request.headers.append( header( "anthropic-version", kAnthropicVersion ) );
		if ( options.fallbacks && hasFallbacks( model ) )
		{
			body["fallbacks"] = QStringLiteral( "default" );
			request.headers.append( header( "anthropic-beta", "server-side-fallback-2026-07-01" ) );
		}
	}
	else
	{
		// Gemini: the instructions apart from the conversation; the model is part of the address
		QJsonArray contents;
		for ( const Turn& t : turns )
		{
			QJsonArray parts{ QJsonObject{ { "text", t.text } } };
			for ( const QByteArray& p : t.pictures )
				parts.append( QJsonObject{ { "inline_data", QJsonObject{ { "mime_type", mimeOf( p ) }, { "data", QString::fromLatin1( p.toBase64() ) } } } } );
			contents.append( QJsonObject{ { "role", t.role }, { "parts", parts } } );
		}
		QJsonObject generation{ { "maxOutputTokens", maxTokens } };
		if ( options.jsonOnly ) generation["responseMimeType"] = QStringLiteral( "application/json" );
		// how hard it thinks: Gemini 3 and later by level (low or high - medium is the model's own way), 2.x by a budget of
		// thinking tokens
		if ( effort != "auto" && model.startsWith( QLatin1String( "gemini" ), Qt::CaseInsensitive ) )
		{
			if ( model.contains( QRegularExpression( "^gemini-(1|2)\\.", QRegularExpression::CaseInsensitiveOption ) ) )
			{
				const bool lite = model.contains( QLatin1String( "lite" ), Qt::CaseInsensitive );
				const int  budget = effort == "low" ? ( lite ? 0 : 512 ) : effort == "medium" ? 4096 : effort == "high" ? 12288 : 24576;
				if ( !model.startsWith( QLatin1String( "gemini-1" ), Qt::CaseInsensitive ) && !model.startsWith( QLatin1String( "gemini-2.0" ), Qt::CaseInsensitive ) )
					generation["thinkingConfig"] = QJsonObject{ { "thinkingBudget", budget } };
			}
			else if ( effort != "medium" )
				generation["thinkingConfig"] = QJsonObject{ { "thinkingLevel", effort == "low" ? QStringLiteral( "low" ) : QStringLiteral( "high" ) } };
		}
		if ( !system.isEmpty() ) body["system_instruction"] = QJsonObject{ { "parts", QJsonArray{ QJsonObject{ { "text", system } } } } };
		body["contents"]         = contents;
		body["generationConfig"] = generation;
		request.url = QUrl( QStringLiteral( "%1/models/%2:generateContent" ).arg( QString::fromUtf8( kGemini ), model ) );
		request.headers.append( header( "x-goog-api-key", apiKey.toUtf8() ) );
	}
	request.body = QJsonDocument( body ).toJson( QJsonDocument::Compact );
	return request;
}

Request ModelList( const QString& provider, const QString& apiKey )
{
	Request request;
	if ( provider == QLatin1String( "openai" ) )
	{
		request.url = QUrl( QStringLiteral( "%1/models" ).arg( QString::fromUtf8( kOpenAi ) ) );
		request.headers.append( header( "Authorization", "Bearer " + apiKey.toUtf8() ) );
	}
	else if ( provider == QLatin1String( "claude" ) )
	{
		request.url = QUrl( QStringLiteral( "%1/models?limit=100" ).arg( QString::fromUtf8( kAnthropic ) ) );
		request.headers.append( header( "x-api-key", apiKey.toUtf8() ) );
		request.headers.append( header( "anthropic-version", kAnthropicVersion ) );
	}
	else
	{
		request.url = QUrl( QStringLiteral( "%1/models?pageSize=1000" ).arg( QString::fromUtf8( kGemini ) ) );
		request.headers.append( header( "x-goog-api-key", apiKey.toUtf8() ) );
	}
	return request;
}

QNetworkRequest NetworkRequest( const Request& request, int timeoutMs )
{
	QNetworkRequest out{ request.url };
	if ( !request.body.isEmpty() ) out.setHeader( QNetworkRequest::ContentTypeHeader, "application/json" );
	for ( const auto& h : request.headers ) out.setRawHeader( h.first, h.second );
	out.setRawHeader( "User-Agent", "LeicaCloudMapper/1.0" );
	out.setTransferTimeout( timeoutMs );
	return out;
}

bool Read( const QString& provider, const QByteArray& reply, Answer& answer, QString& error )
{
	answer = Answer();
	error.clear();
	const QJsonObject doc = QJsonDocument::fromJson( reply ).object();
	if ( doc.isEmpty() )
	{
		error = QStringLiteral( "%1's answer could not be read." ).arg( Name( provider ) );
		return false;
	}
	if ( provider == QLatin1String( "openai" ) )
	{
		const QJsonObject choice  = doc.value( "choices" ).toArray().at( 0 ).toObject();
		const QJsonObject message = choice.value( "message" ).toObject();
		answer.text     = message.value( "content" ).toString();
		answer.declined = message.value( "refusal" ).toString();
		const QString finish = choice.value( "finish_reason" ).toString();
		answer.cut = finish == QLatin1String( "length" );
		if ( answer.declined.isEmpty() && finish == QLatin1String( "content_filter" ) && answer.text.trimmed().isEmpty() )
			answer.declined = QStringLiteral( "OpenAI's content filter stopped the answer." );
	}
	else if ( provider == QLatin1String( "claude" ) )
	{
		// text blocks only (thinking blocks have no words for the user)
		for ( const QJsonValue& v : doc.value( "content" ).toArray() )
			if ( v.toObject().value( "type" ).toString() == QLatin1String( "text" ) ) answer.text += v.toObject().value( "text" ).toString();
		const QString stop = doc.value( "stop_reason" ).toString();
		answer.cut = stop == QLatin1String( "max_tokens" );
		if ( stop == QLatin1String( "refusal" ) )
		{
			const QString why = doc.value( "stop_details" ).toObject().value( "explanation" ).toString();
			answer.declined = why.isEmpty() ? QStringLiteral( "Claude declined this request." ) : why;
			answer.text.clear();
		}
	}
	else
	{
		const QJsonArray candidates = doc.value( "candidates" ).toArray();
		if ( candidates.isEmpty() )
		{
			// Gemini says a refusal here rather than as an HTTP error
			const QString blocked = doc.value( "promptFeedback" ).toObject().value( "blockReason" ).toString();
			if ( blocked.isEmpty() )
			{
				error = QStringLiteral( "The model returned no answer." );
				return false;
			}
			answer.declined = QStringLiteral( "Blocked: %1" ).arg( blocked );
			return true;
		}
		// Gemini splits a reply across several parts: stitched back together (its thoughts left out)
		for ( const QJsonValue& part : candidates.at( 0 ).toObject().value( "content" ).toObject().value( "parts" ).toArray() )
			if ( !part.toObject().value( "thought" ).toBool() ) answer.text += part.toObject().value( "text" ).toString();
		const QString finish = candidates.at( 0 ).toObject().value( "finishReason" ).toString();
		answer.cut = finish == QLatin1String( "MAX_TOKENS" );
		if ( answer.text.trimmed().isEmpty() && ( finish == QLatin1String( "SAFETY" ) || finish == QLatin1String( "PROHIBITED_CONTENT" ) ) )
			answer.declined = QStringLiteral( "Blocked: %1" ).arg( finish );
	}
	return true;
}

QString ErrorDetail( const QByteArray& reply )
{
	const QJsonObject doc = QJsonDocument::fromJson( reply ).object();
	const QString message = doc.value( "error" ).toObject().value( "message" ).toString();
	return message.isEmpty() ? doc.value( "message" ).toString() : message;
}

bool ModelMissing( int status, const QString& detail )
{
	if ( status == 404 ) return true;
	return status == 400 && detail.contains( QLatin1String( "model" ), Qt::CaseInsensitive )
	       && ( detail.contains( QLatin1String( "not found" ), Qt::CaseInsensitive ) || detail.contains( QLatin1String( "not supported" ), Qt::CaseInsensitive )
	            || detail.contains( QLatin1String( "is not available" ), Qt::CaseInsensitive ) || detail.contains( QLatin1String( "does not exist" ), Qt::CaseInsensitive ) );
}

bool KeyRefused( int status, const QString& detail )
{
	return status == 401 || status == 403 || ( status == 400 && detail.contains( QLatin1String( "API key" ), Qt::CaseInsensitive ) );
}

bool FallbacksRefused( int status, const QString& detail )
{
	return status == 400 && detail.contains( QLatin1String( "fallback" ), Qt::CaseInsensitive );
}

//! "gpt-5.1-mini": 5.1; "gemini-3.8-flash": 3.8; 0 without one
static double versionOf( const QString& id )
{
	static const QRegularExpression number( "-(\\d+(?:\\.\\d+)?)" );
	const QRegularExpressionMatch m = number.match( id );
	return m.hasMatch() ? m.captured( 1 ).toDouble() : 0.0;
}

QList<Model> ReadModelList( const QString& provider, const QByteArray& reply )
{
	const QJsonObject doc = QJsonDocument::fromJson( reply ).object();
	QList<Model> models;
	if ( provider == QLatin1String( "openai" ) )
	{
		// the chat models only: not the voice, picture, search, embedding... ones, nor the dated copies
		static const QStringList left{ "audio", "realtime", "tts", "transcribe", "image", "search", "embedding", "instruct", "moderation",
		                               "codex", "deep-research", "-pro", "chat-latest", "gpt-3", "oss", "dall-e", "whisper", "babbage", "davinci" };
		static const QRegularExpression dated( "-\\d{4}(-\\d{2}-\\d{2})?$" ), chat( "^(gpt-\\d|o\\d)" );
		struct Seen { QString id; double version; int size; qint64 created; };
		QList<Seen> seen;
		for ( const QJsonValue& v : doc.value( "data" ).toArray() )
		{
			const QString id = v.toObject().value( "id" ).toString();
			if ( !chat.match( id ).hasMatch() || dated.match( id ).hasMatch() || id == QLatin1String( "gpt-4" ) ) continue;
			if ( std::any_of( left.begin(), left.end(), [&id]( const QString& w ) { return id.contains( w ); } ) ) continue;
			const int size = id.contains( QLatin1String( "nano" ) ) ? 2 : id.contains( QLatin1String( "mini" ) ) ? 1 : 0;
			seen.append( { id, id.startsWith( 'o' ) ? -1.0 : versionOf( id ), size, static_cast<qint64>( v.toObject().value( "created" ).toDouble() ) } );
		}
		// the newest GPT first, the full model before its mini and nano; the o-series after
		std::sort( seen.begin(), seen.end(), []( const Seen& a, const Seen& b )
		{
			if ( a.version != b.version ) return a.version > b.version;
			if ( a.size != b.size ) return a.size < b.size;
			return a.created > b.created;
		} );
		for ( const Seen& s : seen ) models.append( { s.id, ModelLabel( provider, s.id ) } );
	}
	else if ( provider == QLatin1String( "claude" ) )
	{
		for ( const QJsonValue& v : doc.value( "data" ).toArray() )
		{
			const QString id = v.toObject().value( "id" ).toString();
			const QString name = v.toObject().value( "display_name" ).toString();
			if ( !id.isEmpty() ) models.append( { id, name.isEmpty() ? ModelLabel( provider, id ) : name } );
		}
	}
	else
	{
		static const QStringList left{ "embedding", "image", "tts", "audio", "live", "aqa", "robotics", "computer-use", "gemma", "imagen", "veo",
		                               "transcribe", "banana", "customtools" };
		struct Seen { Model model; bool alias; double version; bool preview; };
		QList<Seen> seen;
		for ( const QJsonValue& v : doc.value( "models" ).toArray() )
		{
			const QJsonObject o = v.toObject();
			const QString id = o.value( "name" ).toString().section( '/', -1 );
			if ( !id.startsWith( QLatin1String( "gemini" ) ) || !o.value( "supportedGenerationMethods" ).toArray().contains( QStringLiteral( "generateContent" ) ) ) continue;
			if ( std::any_of( left.begin(), left.end(), [&id]( const QString& w ) { return id.contains( w ); } ) ) continue;
			const QString name = o.value( "displayName" ).toString();
			seen.append( { { id, name.isEmpty() ? ModelLabel( provider, id ) : name }, id.endsWith( QLatin1String( "-latest" ) ), versionOf( id ),
			               id.contains( QLatin1String( "preview" ) ) || id.contains( QLatin1String( "exp" ) ) } );
		}
		// Google's names for its current models first, then the newest version, released before preview
		std::stable_sort( seen.begin(), seen.end(), []( const Seen& a, const Seen& b )
		{
			if ( a.alias != b.alias ) return a.alias;
			if ( a.version != b.version ) return a.version > b.version;
			return !a.preview && b.preview;
		} );
		for ( const Seen& s : seen ) models.append( s.model );
	}
	// the usual model first when the key has it
	const QString usual = DefaultModel( provider );
	for ( int i = 0; i < models.size(); ++i )
		if ( models.at( i ).id == usual && i > 0 ) { models.move( i, 0 ); break; }
	return models;
}

}
