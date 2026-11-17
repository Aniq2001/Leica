#pragma once

//##########################################################################
//#  Leica Cloud Mapper AI - how the panel reads the words of a request     #
//#  without the AI: the word lists the phrase recognisers share, and the   #
//#  readings made from them (the floor a request names, a count)           #
//##########################################################################

#include <QJsonValue>
#include <QString>
#include <QStringList>

class QRegularExpression;

namespace Understand
{
	//! One word list: its name, what it is for, and its words as a regular expression (case-insensitive). All of them are
	//! rows of one table (kWords in ccUnderstand.cpp), not scattered through the recognisers, so they can move into the
	//! shared Leica / PostTerra AI folder later and be read from a file
	struct WordList
	{
		const char* name;
		const char* pattern;
		const char* meaning;
	};
	//! every list, in the table's order
	const WordList* WordLists( int* count );

	//! the list called 'name' as a regular expression (an unknown name: one that matches nothing)
	const QRegularExpression& Words( const char* name );
	//! 'text' has words of the list called 'name'
	bool Has( const QString& text, const char* name );

	//! The floor a request names, the Malaysian way (as the AI is told: the ground floor is level 1, the first floor level 2):
	//! "level 2", "floor 2", "tingkat 2", "2nd level" 2; "ground floor", "tingkat bawah" 1; "first floor" 2, "second floor"
	//! and "2nd floor" 3; "top floor", "tingkat atas" "top". Undefined (QJsonValue::Undefined) when it names none. A height
	//! ("aras 12 m") is not a floor
	QJsonValue LevelFromWords( const QString& text );

	//! A count written with its size word: "100k" 100,000, "1.5 million" 1,500,000, "20 ribu" 20,000, "100000 points" 100,000
	//! when 'things' (a regular expression, e.g. "points?") follows the number; with 'things' empty, only a number with a size
	//! word after it counts ("make it lighter 100k"). 0 when there is none
	double CountFromWords( const QString& text, const QString& things = QString() );
}
