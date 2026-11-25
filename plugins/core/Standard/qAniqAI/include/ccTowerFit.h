//##########################################################################
//#                                                                        #
//#                 LEICA CLOUD MAPPER PLUGIN: qAniqAI                     #
//#                                                                        #
//##########################################################################

#ifndef CC_TOWER_FIT_HEADER
#define CC_TOWER_FIT_HEADER

// A tower's 3D lines fitted to its own points (25 Nov 2026, Aniq: "some of the line arent accurate"). The tower finder
// (8g) boxes a tower's 0.5 m cells, so its box stood half a cell and more outside its walls (St Peter's west towers: 5.5 m
// boxes round 4.6 m towers, their edges 0.3-1 m off the scan), and its spire was a pyramid from the box's four corners to
// the tip - St Peter's spires are octagonal and stand 2 m from their axis at their foot, the pyramid's edges started 3.9 m
// out and ran over 1 m off the scan.
// Plain C++ with no CloudCompare types.
//
//  1. The box: each side moved onto its wall - the densest 0.1 m layer of points 1 m outside to 1.5 m inside it, along
//     the middle 60 % of the side, over the upper two thirds of the body (its foot meets the roofs and porches round it).
//     A side with no clear layer (30 points, 1.5 times the window's mean) stays; the box stays 1.5 m wide at least.
//  2. The spire: its points over the body's top, in 0.5 m slices and 16 directions round the tip's axis, the 90th
//     percentile of their distance from it in each; per direction its slope (that distance over the height to the tip, the
//     median over the slices). Four corners when the box's diagonals stand out (1.2 times its faces: a pyramid), else
//     eight round the axis at the mean distance; its foot at the body's top, never outside the box.
// Coordinates: local units (a metre = 'unit').

#include "ccBuildingOutlines.h"

#include <vector>

namespace TowerFit
{
	struct Result
	{
		BuildingOutlines::Ring box;             // the body's 4 corners (the given box when not fitted)
		double                 moved[4] = { 0.0, 0.0, 0.0, 0.0 }; // each side moved in (m; out when negative), side i from corner i to i+1
		bool                   boxFitted = false;
		BuildingOutlines::Ring spireFoot;       // the spire's corners at the body's top (empty: not fitted)
		int                    spireSides = 0;  // 4 or 8
		double                 spireRadius = 0.0; // m from the axis at its foot (the mean of its corners)
	};

	//! xyz: the points round the tower (x, y, z triplets, local); box: its 4 corners as found; foot, top: its body's foot and
	//! top (local z); spire: a spire rises to the tip (apexX, apexY, apexZ)
	Result Fit( const std::vector<double>& xyz, const BuildingOutlines::Ring& box, double foot, double top, bool spire,
	            double apexX, double apexY, double apexZ, double unit );
}

#endif
