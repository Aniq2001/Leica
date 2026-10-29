#pragma once

//##########################################################################
//#  Leica Cloud Mapper AI - pictures made by Gemini from words (and from   #
//#  a photo to start from)                                                 #
//##########################################################################

#include <QByteArray>
#include <QImage>
#include <QJsonObject>
#include <QList>
#include <QString>
#include <QStringList>

#include <functional>

namespace AiProvider
{
	struct Request;
}

namespace PictureAI
{
	//! Asked a few times a second while a request waits: true stops it (the Cancel button)
	using Cancelled = std::function<bool()>;
	//! Told what is happening ("Making the picture with ...")
	using Progress = std::function<void( const QString& )>;

	//! One request to Gemini, waited for here while the application keeps drawing: 'body' POSTed to 'url' (a GET when
	//! 'body' is empty). false with 'error' when no answer came (no connection, cancelled, too long); an answer that is
	//! an HTTP error is true, with its 'status'. The test harness: LCM_HARNESS_REQUEST_FILE gets the body (nothing is
	//! sent), and the file named by LCM_HARNESS_REPLY_FILE, when set, is the answer
	bool Call( const QString& url, const QString& apiKey, const QByteArray& body, int timeoutMs, const Cancelled& cancelled,
	           QByteArray& reply, int& status, QString& error );
	//! The same for a request to any of the AIs (AiProvider::Build): 'who' names it in the errors ("Claude")
	bool Call( const AiProvider::Request& request, const QString& who, int timeoutMs, const Cancelled& cancelled, QByteArray& reply,
	           int& status, QString& error );

	//! The models of this key that make pictures, the best first: Gemini's own picture models (the newest version first,
	//! Flash before Pro at the same version, released before preview), then Imagen. Empty with 'error' when the list
	//! could not be read
	QStringList PictureModels( const QString& apiKey, const Cancelled& cancelled, QString& error );

	struct Picture
	{
		QImage  image;
		QString words; //!< what the model said with it (often nothing)
		QString model; //!< the model that made it
	};

	//! A picture made from 'description', starting from the pictures in 'references' (JPEG or PNG: a photo to change,
	//! a style to follow) when there are any. 'aspect': "16:9", "1:1", "9:16"... or empty (the model's own). The
	//! remembered picture model is tried first (setting qAniqAI/imageModel), then the others of the key; the one that
	//! worked is remembered. false with 'error' in plain words
	bool MakePicture( const QString& apiKey, const QString& description, const QList<QByteArray>& references, const QString& aspect,
	                  const Cancelled& cancelled, const Progress& progress, Picture& out, QString& error );

	//! A question about pictures (JPEG or PNG) that 'model' of 'provider' (AiProvider: "gemini", "openai", "claude")
	//! answers with a JSON object, in 'out' ("what size is this building": a building from a photo). Gemini: Google's
	//! current Flash model when 'model' is not found. false with 'error' in plain words
	bool AskJson( const QString& provider, const QString& apiKey, const QString& model, const QString& question,
	              const QList<QByteArray>& pictures, const Cancelled& cancelled, QJsonObject& out, QString& error );
}
