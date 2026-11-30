//##########################################################################
//#                                                                        #
//#                 LEICA CLOUD MAPPER PLUGIN: qAniqAI                     #
//#                                                                        #
//##########################################################################

#ifndef CC_ROOF_FACES_HEADER
#define CC_ROOF_FACES_HEADER

// A roof's truss from its faces (30 Nov 2026, Aniq: "how can i improve the line of outline 3D" - the plane-based way, on trial):
// the roof put on a height grid (0.25 m), a plane fitted at each cell to its 5 x 5 neighbourhood, the flat cells (RMS under 8 cm)
// grown into roof faces (neighbours within 8 degrees of the seed's slope and 15 cm of its plane; faces of 1.5 m2 or more), each
// face's plane fitted, the faces grown into the cells between them (each such cell to the face whose plane fits it within
// 30 cm). Where two faces meet (a shared border of 2 m or more, their slopes 12 degrees or more apart) the line is the two planes'
// intersection, cut to the length of their border (a border lying over 0.6 m off the intersection is no crease of theirs). The
// lines' ends within 1 m of each other are joined at one corner: the point closest to the planes of all the faces meeting there.
// Each line is a ridge (level, the roof falling away to both sides), a hip (sloping, falling away) or a valley (rising to both
// sides). On St Peter's MERGE scan (AIRBORNE): 46 faces, 62 lines, all within 0.3 m of the scan (the crease way: 39 shown, 93 %).
// Plain C++ on the building outlines' own types.

#include "ccBuildingOutlines.h"

#include <vector>

namespace RoofFaces
{
	struct Stats
	{
		size_t faces = 0, lines = 0, corners = 0;
	};

	//! the roof truss of one building from its roof points (the roof's top surface, grid units; 'unit' grid units to the metre),
	//! inside 'outline'; empty when under two faces are found
	std::vector<BuildingOutlines::RoofLine> Lines( const std::vector<BuildingOutlines::RoofPoint>& points, const BuildingOutlines::Ring& outline,
	                                               double unit, Stats* stats = nullptr );
}

#endif
