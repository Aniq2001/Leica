#pragma once

//##########################################################################
//#  Leica Cloud Mapper AI - what the AI and Tripo have used: tokens counted #
//#  from each answer, Tripo's jobs and credits (kept on this computer)     #
//##########################################################################

#include <QByteArray>
#include <QDateTime>
#include <QList>
#include <QString>

namespace AiUsage
{
	//! Tokens over some days
	struct Tokens
	{
		qint64 requests = 0, prompt = 0, output = 0, cached = 0;
		qint64 total() const { return prompt + output; }
	};

	//! An answer of the AI ("gemini", "openai", "claude"; its HTTP 200 body): its tokens added to today's
	void Record( const QString& provider, const QByteArray& reply );
	//! The AI an address belongs to ("generativelanguage.googleapis.com": "gemini"), or empty
	QString ProviderOf( const QString& url );
	//! Today's, and this month's
	Tokens Today( const QString& provider );
	Tokens ThisMonth( const QString& provider );
	//! The model that really answered last, as the AI named it in its answer, and when (empty: none yet)
	QString LastModel( const QString& provider, QDateTime& when );

	//! The monthly budget the user set for an AI, in tokens (0: none)
	qint64 Budget( const QString& provider );
	void   SetBudget( const QString& provider, qint64 tokens );

#if LCM_WITH_TRIPO
	//! One Tripo job: when, what it was made from ("a picture", "a scan's views"), the credits it took
	struct TripoJob
	{
		QDateTime when;
		QString   kind;
		double    credits = 0.0;
	};
	void RecordTripo( const QString& kind, double credits );
	QList<TripoJob> TripoJobs(); //!< the newest first (30 at most)
	double TripoUsedThisMonth();
	//! Tripo's balance as last read, and when (an invalid time: never)
	void   RememberTripoBalance( double credits );
	double TripoBalance( QDateTime& checked );
#endif

	//! Tokens shown short: "2.0 M", "62 k", "940"
	QString Short( qint64 tokens );
}
