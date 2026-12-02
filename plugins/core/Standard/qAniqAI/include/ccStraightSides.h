//##########################################################################
//#                                                                        #
//#                 LEICA CLOUD MAPPER PLUGIN: qAniqAI                     #
//#                                                                        #
//##########################################################################

#ifndef CC_STRAIGHT_SIDES_HEADER
#define CC_STRAIGHT_SIDES_HEADER

// A side view's outline drawn the way a draughtsman would (25 Nov 2026, Aniq: "some of the line arent straight like the
// building itself"): the side views' tops followed every bump of the scan, so St Peter's big gables came out rounded and its
// towers' sides in S-curves. In the face's own plane (along the wall, up it):
//  1. the outline from its bottom's right end round its top to its bottom's left end simplified (Douglas-Peucker, 'tol': a
//     hump standing 'tol' or more out of the line through its neighbours stays, as straight pieces);
//  2. neighbouring pieces turning less than 'joinDeg' made one straight piece (a least-squares line through their original
//     points, new corners where the lines meet: a rounded gable or an arc comes out as straight slopes);
//  3. pieces shorter than 'minPiece' merged into their neighbours (their two ends become one, at their middle; at the
//     outline's own ends, there);
//  4. pieces within 'flatDeg' of level made level, within 'flatDeg' of upright made upright (the face's ends stay where they
//     are).
// The bottom (vertex 0 to vertex 1) is kept as it is. Plain C++ with no CloudCompare types; units as the ring's.

#include "ccBuildingOutlines.h"

namespace StraightSides
{
	//! the face 'face' (a ring in its plane: x along the wall, y up; vertex 0 to 1 its bottom) straightened
	BuildingOutlines::Ring Straighten( const BuildingOutlines::Ring& face, double tol, double minPiece, double flatDeg, double joinDeg = 12.0 );

	//! the face's top kept at 'top' or under it between 'u0' and 'u1' along it (a tower's side under the tower's body top: its
	//! spire stands back from the wall and is drawn on its own); the face itself when nothing stands over it
	BuildingOutlines::Ring ClipTop( const BuildingOutlines::Ring& face, double u0, double u1, double top );

	//! the narrow bumps on a level wall top (a pinnacle, a gablet) redrawn from the wall top's own points 'samples' (along, up -
	//! the walls' tops every 0.25 m): a bump narrower than 'maxWidth' standing 'minRise' or more over the wall top (the median
	//! of the points within 'window' / 2 along) gets its base edges where the points over the wall top + 'edgeRise' start and
	//! end, and a pointed top (the points narrow to a tip: under half the base wide at 80 % of its height) at their 98th
	//! percentile over the bump's centre, else a flat top at that height between upright sides. St Peter's nave pinnacles,
	//! 0.8 m wide, were drawn as humps 1.6-1.7 m wide. 'redrawn': how many
	//! ('raw': the face's own points near its top - along, up - for the bumps' heights; may be empty)
	//! ('levelSides': a bump only where the wall top is level on each side of it, 1 to 3 m out - not a gable's peak, 2 Dec 2026)
	BuildingOutlines::Ring RedrawBumps( const BuildingOutlines::Ring& face, std::vector<BuildingOutlines::Point> samples, const std::vector<BuildingOutlines::Point>& raw,
	                                    double minRise, double maxWidth, double edgeRise, double window, size_t* redrawn = nullptr,
	                                    bool levelSides = true );

	//! the corners of 'line' that turn more than 'deg' (the bends, for the report)
	size_t Bends( const BuildingOutlines::Ring& line, bool closed, double deg = 10.0 );
}

#endif
