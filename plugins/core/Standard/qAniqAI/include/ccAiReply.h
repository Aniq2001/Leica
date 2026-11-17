#pragma once

//##########################################################################
//#  Leica Cloud Mapper AI - what is done to an AI reply before the user    #
//#  reads it, and to what is sent: the model's leaked reasoning dropped,   #
//#  "no money left" errors told plainly, file paths kept on the PC, and    #
//#  the test harness's mock AI                                             #
//##########################################################################

#include <QByteArray>
#include <QString>

namespace AiReply
{
	//! 'answer' without a leading block of the model's own reasoning - "thought", "Thinking Process:", "Understand the Goal",
	//! "**Thinking", and in Chinese "thinking process:", "thinking", "analysis" (16 Nov 2026: 5 summaries of 2 Nov opened with
	//! it, 2 of the live test in Chinese)
	//! - up to where the answer itself starts: after the reasoning's last character in another script than the user's (a
	//! Chinese block before an English answer), or after its numbered steps (the answer glued to the last one, "...is
	//! included.I have built", or on a line of its own). Empty when only reasoning was there; 'answer' as it is when it does
	//! not start with one. 'userText': what the user typed (a Chinese request may be answered in Chinese)
	QString WithoutLeakedThinking( const QString& answer, const QString& userText, bool* leaked = nullptr );

	//! The provider's "no money left" error - Gemini's monthly spending cap (a 429), OpenAI's insufficient_quota (a 429),
	//! Anthropic's credit balance (a 400) - as the user's message, in plain words; empty for any other error, a plain rate
	//! limit included (that one is tried again)
	QString NoMoneyLeft( const QString& provider, int status, const QByteArray& body );

	//! 'text' as it may leave the PC: absolute Windows and UNC paths shortened to their file (or folder) name, the Windows
	//! user folder to "~" - so no request carries a drive path or the Windows user name
	QString ForAi( const QString& text );

	//! An answer that asks the user something back (a line of it ends with a question mark)
	bool AsksBack( const QString& answer );

	//! A reply text by its name (the table kTexts in ccAiReply.cpp: "spending_cap_gemini", "only_thinking"...), so the texts
	//! can be read from a file later
	QString Text( const char* name );

	//! The test harness's mock AI: LCM_HARNESS_REPLIES=<file.jsonl> (harness --replies; docs/dev/tests/make_replies.py writes
	//! it), one {"status": n, "body": "...", "headers": {"Retry-After": "2"}} a line, handed out in order
	struct Canned
	{
		int        status = 0;
		QByteArray body;
		int        retryAfterMs = -1; //!< from a Retry-After header; -1: none
		QString    forKind;           //!< "summary": kept for a summary request; else the next question's
	};
	//! the variable is set (each request is answered from the file, nothing is sent)
	bool Mocked();
	//! the next canned reply for a request of that kind ("question", "summary", "review": a summary takes the next line marked
	//! "summary", the others the next line not so marked); false when none is left
	bool NextMockReply( const QString& kind, Canned& reply );
}
