#pragma once

// Leica Cloud Mapper AI plugin
// A floor plan drawn as a sheet, like an architect's: walls with their thickness, doors with their swing, windows in the
// walls, rooms named with their area, the furniture, dimensions, a scale bar, a north arrow and a title block - on A3 at
// a true scale, in one of ten styles (the user, 2 Nov 2026: a picture of an estate agent's plan, "should be like this",
// then "make a button", "list me 10 style")

#include "ccSurveyTools.h"

#include <QImage>
#include <QPointF>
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
		bool    furniture = true; //!< the furniture drawn (else only used to name the rooms - "rooms only, no furniture")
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

	//! What each room probably is, in the order of plan.rooms, from its size and shape and the furniture standing in it:
	//! "Corridor", "Store" (a small one), "Open area" (a very big one), "Meeting room" (a table and chairs round it), "Lounge"
	//! (a sofa), "Office" (desks, chairs), "Store room" (shelves only), else "Room" - numbered when there are several of a
	//! kind, the largest first ("Office 1", "Office 2"; "Room 1" always). For the labels on the floor, the sheet and the DXF
	//! (the user, 5 Nov 2026: "put label on the floor so they understand what room is that")
	std::vector<QString> RoomNames( const Plan& plan );

	//! A space the rooms leave out: closed in by the walls once their gaps up to 2 m are closed - an open-plan hall that
	//! runs into a corridor, which FindRooms does not take for a room (it needs it closed all round)
	struct Space
	{
		QString name;               //!< "Open area", or "Corridor" when long and narrow ("Open area 2" when there are several)
		QPointF at;                 //!< where its name goes (plan coordinates): the point inside it furthest from its walls
		double  area  = 0.0;        //!< m2, about (its gaps closed)
		double  width = 0.0, depth = 0.0; //!< m, its box along the plan's walls
	};
	std::vector<Space> OpenSpaces( const Plan& plan );

	//! What of the plan is inside the building (the user, 5 Nov 2026: "i want the floorplan only inside the office"), from the
	//! spaces its walls close in once their gaps up to 2 m are closed: 'lines' - each plan line borders one (not a porch's
	//! wall, a fence, a shed standing outside) - and 'objects' - each piece of furniture stands in one. All of it when the
	//! walls close nothing in
	void Inside( const Plan& plan, std::vector<bool>& lines, std::vector<bool>& objects );

	//! The plan as a CAD drawing, drawn the way the Architect style draws it, in the plan's own coordinates (grid units, as its
	//! lines; angles in degrees anticlockwise): the walls as their two faces and filled, the doors with their leaf and swing,
	//! the windows, the rooms named with their area, the furniture, the dimensions and a title - for a DXF that looks like the
	//! sheet (the user, 5 Nov 2026, with an estate agent's plan: "make the floorplan like this also ... can save as DXF")
	struct Cad
	{
		struct Line  { QString layer; std::vector<QPointF> pts; bool closed = false; };
		struct Solid { QString layer; std::vector<QPointF> pts; };  //!< a filled triangle or four-sided piece, its corners in order round it
		struct Arc   { QString layer; QPointF centre; double radius = 0.0, start = 0.0, end = 360.0; }; //!< 0 to 360: a circle
		struct Text  { QString layer; QPointF at; double height = 0.0, angle = 0.0; QString text; };    //!< centred on 'at'
		std::vector<Line>  lines;
		std::vector<Solid> solids;
		std::vector<Arc>   arcs;
		std::vector<Text>  texts;
	};
	//! Its layers: WALLS (the faces), WALLS_FILL, DOORS, WINDOWS, ROOM_NAMES, FURNITURE, DIMENSIONS, TITLE. False when the plan
	//! has no walls
	bool ToCad( const Plan& plan, Cad& cad );

	//! The walls' outline as an architect traces it on the cut (the user's video, 5 Nov 2026: "do it like this"): each wall's
	//! two faces at its measured thickness, the walls that meet one outline, the doors and windows cut out of it - closed rings
	//! in the plan's own coordinates (grid units, as its lines)
	std::vector<std::vector<QPointF>> WallOutlines( const Plan& plan );
}
