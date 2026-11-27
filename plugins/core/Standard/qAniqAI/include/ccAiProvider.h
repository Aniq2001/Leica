#pragma once

//##########################################################################
//#  Leica Cloud Mapper AI - the AI that answers: Gemini (Google), ChatGPT  #
//#  (OpenAI) or Claude (Anthropic), chosen in Settings with its model      #
//##########################################################################

#include <QByteArray>
#include <QList>
#include <QPair>
#include <QString>
#include <QStringList>
#include <QUrl>

class QNetworkRequest;

namespace AiProvider
{
	//! "gemini", "openai", "claude": the setting qAniqAI/provider
	QStringList All();
	//! "Gemini", "ChatGPT", "Claude"
	QString Name( const QString& provider );
	//! "Google", "OpenAI", "Anthropic"
	QString Company( const QString& provider );
	//! where its keys are made ("aistudio.google.com")
	QString KeyPage( const QString& provider );
	//! the settings (group qAniqAI) of its key and of its model: Gemini's are "apiKey" and "model", as before - the key's in the
	//! user edition "user/apiKey" (and "user/openaiKey", "user/claudeKey"): never the developer edition's key (27 Nov 2026)
	QString KeySetting( const QString& provider );
	//! (the developer edition only, 27 Nov 2026) the environment variable a key may come from instead of Settings - on the
	//! developer's own PC, never saved anywhere: LCM_GEMINI_API_KEY, LCM_OPENAI_API_KEY, LCM_CLAUDE_API_KEY
	QString EnvName( const QString& provider );
	//! that variable's key (trimmed); always empty in the user edition, which never reads it
	QString EnvKey( const QString& provider );
	//! the key in use: the environment's when it is set (developer edition), else the one saved in Settings
	QString EffectiveKey( const QString& provider, const QString& savedKey );
	QString ModelSetting( const QString& provider );
	//! the model asked when none was chosen
	QString DefaultModel( const QString& provider );
	//! how long an answer may take (ms): the thinking models of OpenAI and Anthropic take longer
	int Timeout( const QString& provider );

	struct Model
	{
		QString id;    //!< what the API is sent ("claude-opus-5-5")
		QString label; //!< what the user sees ("Claude Opus 5.5")
	};
	//! the models offered before the key's own list is read, the default first
	QList<Model> KnownModels( const QString& provider );
	//! a readable name for a model ("claude-opus-5-5": "Claude Opus 5.5", "gemini-3.8-flash": "Gemini 3.8 Flash")
	QString ModelLabel( const QString& provider, const QString& id );

	//! one turn of the conversation: "user" or "model", its words, its pictures (JPEG or PNG)
	struct Turn
	{
		QString           role;
		QString           text;
		QList<QByteArray> pictures;
	};

	struct Request
	{
		QUrl                                 url;
		QList<QPair<QByteArray, QByteArray>> headers;
		QByteArray                           body; //!< empty: a GET
		bool empty() const { return url.isEmpty(); }
	};

	struct Options
	{
		int  maxTokens = 0;     //!< 0: the provider's usual (8192 for Gemini, 16000 for the thinking models)
		bool jsonOnly  = false; //!< the answer is one JSON object
		bool fallbacks = true;  //!< Claude: a request a model declines is answered by the model Anthropic names for it
		                        //!< (the models that have it: Fable, Opus 5 / 5.5, Sonnet 5.5)
		QString effort;         //!< "low", "medium", "high", "max"; empty: the panel's Effort setting (Effort())
	};

	//! How hard the AI thinks before it answers (the panel's Effort button - the user, 2 Nov: "can you add AI effort"):
	//! "auto" (the model's own), "low" (fast, fewer tokens), "medium", "high", "max" (thinks the most, slowest)
	QString Effort();
	void    SetEffort( const QString& effort );
	QString EffortName( const QString& effort ); //!< "High"

	//! The request asking 'model' of 'provider' to answer 'turns' (the last one the user's) told 'system'
	Request Build( const QString& provider, const QString& apiKey, const QString& model, const QString& system,
	               const QList<Turn>& turns, const Options& options = Options() );
	//! The request for the models of a key
	Request ModelList( const QString& provider, const QString& apiKey );
	//! 'request' as a network request (its address and headers), 'timeoutMs' at most
	QNetworkRequest NetworkRequest( const Request& request, int timeoutMs );

	struct Answer
	{
		QString text;        //!< the words of the answer
		QString declined;    //!< not empty: the AI would not answer, and why
		bool    cut = false; //!< the answer stopped at the length limit
	};
	//! The answer in a reply (HTTP 200); false with 'error' when it has none
	bool Read( const QString& provider, const QByteArray& reply, Answer& answer, QString& error );
	//! The provider's own words for an HTTP error (all three: error.message)
	QString ErrorDetail( const QByteArray& reply );
	//! The error says the model is not there (retired, mistyped, not open to this key)
	bool ModelMissing( int status, const QString& detail );
	//! The error says the key was not accepted
	bool KeyRefused( int status, const QString& detail );
	//! The error is about Claude's fallbacks (a model or an account without them): ask again without
	bool FallbacksRefused( int status, const QString& detail );
	//! The chat models of a key, from the answer to ModelList, the best first
	QList<Model> ReadModelList( const QString& provider, const QByteArray& reply );

	//! The test harness: the file a request is written to instead of being sent (LCM_HARNESS_REQUEST_FILE); empty: it is sent.
	//! A '*' in the name is the request's number ("request.*.json": request.001.json, request.002.json..., the first number
	//! not taken), so every request of a run is kept
	QString HarnessRequestFile();
}
