//##########################################################################
//#                                                                        #
//#                 LEICA CLOUD MAPPER PLUGIN: qAniqAI                     #
//#                                                                        #
//##########################################################################

#ifndef CC_WALLS_FIRST_HEADER
#define CC_WALLS_FIRST_HEADER

// The building outlines' "walls first" step (23 Nov 2026, St Peter's church; S1.1 of the Complete 3D Outline work order):
// each building's walls as planes and its footprint from them (WallPlanes::Find), read from the scan - the glue between the
// outline job (ccAniqAIDlg.cpp, its steps 6w and 8b) and the plain C++ of ccWallPlanes.cpp.

#include "ccBuildingOutlines.h"
#include "ccWallPlanes.h"

#include <QString>

#include <functional>
#include <vector>

class ccPointCloud;

namespace WallsFirst
{
	//! what the outline job decides from a building's walls
	struct Choice
	{
		WallPlanes::Result walls;     //!< the walls and the footprint from them (local units)
		double heightM     = 0.0;     //!< the building's height used (its roof's middle over the ground, metres)
		bool   usable      = false;   //!< the footprint holds: walls seen along 60 % of it or more, its area 0.5 to 2.5 times the outline's
		bool   wallsFirst  = false;   //!< the roof is poorly scanned and the walls well: the footprint becomes the building's outline
		QString why;                  //!< in plain words, for the report
	};

	//! Each listed building's walls (the points within 7 m of its outline, at most 6 million; heights over 'groundAt', local
	//! units in, local units out, NaN where none; plants left out by colour when 'colours'). 'forceWalls': 1 always walls first
	//! (when usable), 0 never, -1 by the scan (the roof-first outline covers under 85 % of the walls' footprint, walls seen
	//! along 70 % of it). Each point's light from the colours too (the open-face cue's darkness)
	std::vector<Choice> Find( ccPointCloud* cloud, const std::vector<BuildingOutlines::Building>& buildings, const std::vector<size_t>& which,
	                          const std::function<double( double, double )>& groundAt, double scale, bool colours, int forceWalls,
	                          bool openFront = false, bool annexes = false,
	                          int openFace = 0,   //!< (26 Nov 2026, on trial) the open-face cue (WallPlanes::Params::openFace)
	                          bool faceNear = false ); //!< (26 Nov 2026, on trial) a wall's tops from its nearest face (WallPlanes::Params::faceNear)
}

#endif
