#pragma once

// Leica Cloud Mapper AI plugin
// The conversation's look: twenty chat styles (the user, 2 Nov 2026: "can you list 20 kind of chat style", then "just build
// it in, let the user choose which is better") - the step report (its own view) and nineteen ways of drawing the text chat

#include "ccAiTheme.h"

#include <QDateTime>
#include <QImage>
#include <QList>
#include <QPair>
#include <QString>

namespace ChatStyles
{
	//! One entry of the conversation: a message (who and what), or pictures
	struct Message
	{
		QString   who;      //!< "You", "Assistant", "Action", "Action failed", "Error", "Note"; empty: pictures only
		QString   colour;   //!< the name's colour the dialog gave
		QString   text;
		bool      markdown = false;
		QDateTime at;
		QList<QPair<QString, QImage>> pictures; //!< (tooltip or file, preview)
		QString   link;     //!< the file a picture opens
	};

	int     Count();                 //!< 20
	QString Key( int style );        //!< "steps", "classic", "bubbles"...
	QString Name( int style );       //!< "Bubbles"
	QString Note( int style );       //!< what it looks like
	int     IndexOf( const QString& key ); //!< -1 none

	//! the chat box's own style sheet for 'key' (its background and font: the terminal's black, the report's serif); empty:
	//! the panel's
	QString BoxStyleSheet( const QString& key, const AiTheme::Theme& theme );
	//! one entry as HTML in style 'key'; 'number' = which request of the user's it follows (1, 2...); pictures as
	//! <img src="lcm-chat://pictureBase+i">
	QString Html( const QString& key, const Message& m, int number, int pictureBase, const AiTheme::Theme& theme );
	//! the newest entry first (the dashboard)
	bool NewestFirst( const QString& key );
}
