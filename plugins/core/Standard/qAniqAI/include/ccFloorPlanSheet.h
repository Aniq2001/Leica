#pragma once

// Leica Cloud Mapper AI plugin
// A floor plan drawn as a sheet, like an architect's: walls with their thickness, doors with their swing, windows in the
// walls, rooms named with their area, the furniture, dimensions, a scale bar, a north arrow and a title block - on A3 at
// a true scale, in one of ten styles (the user, 2 Nov 2026: a picture of an estate agent's plan, "should be like this",
// then "make a button", "list me 10 style")

#include "ccSurveyTools.h"

#include <QImage>
#include <QString>

#include <vector>

namespace FloorPlanSheet
{
	//! One floor to draw: its plan lines, rooms and furniture as the floor plan job found them (grid units)
	struct Plan
	{
		std::vector<SurveyTools::PlanLine>   lines;   //!< walls (kind 0), doors (1), windows (2)
		std::vector<SurveyTools::PlanRoom>   rooms;
		std::vector<SurveyTools::PlanObject> objects; //!< the furniture
		double  angle = 0.0;  //!< the plan's main direction (radians): drawn turned so that its walls run square on the sheet
		double  unit  = 1.0;  //!< grid units per metre
		QString title;        //!< the building or scan
		QString level;        //!< "Level 1 - floor at 40.08 m"
	};

	//! The styles: 0 Architect, 1 Blueprint, 2 Coloured rooms, 3 Leica dark, 4 Presentation, 5 CAD lines, 6 Hand sketch,
	//! 7 Measured survey, 8 Minimal, 9 Outline only
	int     StyleCount();
	QString StyleName( int style );   //!< "Architect"
	QString StyleKey( int style );    //!< "architect" (settings, actions)
	QString StyleNote( int style );   //!< one line on what it looks like
	//! The style a request names ("blueprint", "colour the rooms", "like an architect", "style 3"...), -1 none
	int     StyleFromWords( const QString& text );

	//! The sheet: A3 landscape, 'dpi' pixels an inch into 'image' (150: 2480 x 1754); with 'pdfPath' also a PDF of it (vector,
	//! printable at the scale written on it). 'scaleNote' = "1:100 on A3". False when the plan has no walls
	bool Draw( const Plan& plan, int style, int dpi, QImage& image, const QString& pdfPath, QString& scaleNote );

	//! The ten styles of one floor side by side (5 x 2, each with its number and name): to choose one
	QImage Preview( const Plan& plan, int width = 2600 );
}
