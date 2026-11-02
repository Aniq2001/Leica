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

	//! The agent's round icon beside its messages (the user, 2 Nov: "can you do like shopee agent kind of icon") - ten of
	//! Leica's own designs, drawn (no picture files): 1 headset agent, 2 robot, 3 smiley, 4 "AI", 5 speech bubble,
	//! 6 sparkles, 7 owl, 8 surveyor's hard hat, 9 scan dots, 10 "LC" monogram. 'who' picks the others' icons: "You" a
	//! person, "Action" a gear, "Error" / "Action failed" an exclamation mark, "Note" an i
	QImage  Avatar( int design, const QString& who, const AiTheme::Theme& theme, int size = 64 );
	int     AgentIconCount();               //!< 10
	QString AgentIconName( int design );    //!< "Headset agent"
	int     AgentIcon();                    //!< the one chosen (the settings), 1 to 10
	void    SetAgentIcon( int design );
	//! the icon resources the styles use: lcm-avatar://ai, you, action, error, note
	QString AvatarUrl( const QString& who );
}
