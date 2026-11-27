//##########################################################################
//#                                                                        #
//#                 LEICA CLOUD MAPPER PLUGIN: qAniqAI                     #
//#                                                                        #
//##########################################################################

#ifndef CC_WALL_PLANES_HEADER
#define CC_WALL_PLANES_HEADER

// S1.1 of the Complete 3D Outline work order (approved by Aniq for Leica, 21 Nov 2026): a building's walls as planes, and
// its footprint rebuilt from them (23 Nov 2026, St Peter's church: the roof-first outline followed the badly scanned nave
// roof and kept 40 % of the church).
// Plain C++ with no CloudCompare types, so it can be tested on its own (docs/dev/walldrv.cpp).
//
// What it does, for one building:
//  1. The upright surfaces: on a fine grid (0.1 m) the points of two height bands over the ground - the walls at the ground
//     (0.3 m up to 45 % of the building's height, 2 to 5.5 m) and the main walls (45 to 70 % of its height, buildings 7 m
//     or more high) - and a cell holding a stack of points over 60 % of the band is a wall cell (a car, a low wall, a person,
//     a roof and the ground are not). Plants never count.
//  2. The inside: the wall cells closed by 0.5 m, with the roof-first outline (shrunk by its overhang) as the seed, the
//     enclosed cells filled, in each band. Where the walls at the ground stand out in front of the main walls in a strip up to
//     5 m deep (an open arcade, a five-foot way's columns: the shared rule of 23 Nov 2026 - the footprint is the MAIN wall,
//     the arcade an overhang), the strip is an overhang, left out. Walled parts with no roof over them (a yard of screens) go.
//  3. The footprint: the outer edge of what is left, traced and simplified at 0.15 m; each edge refitted to the wall points
//     along it (a trimmed least-squares line through the points within 0.4 m, three rounds: the RANSAC-style refit), turned
//     onto the building's main direction (or 45 degrees to it) when within 5 degrees; corners where the walls meet, a step
//     where two parallel walls are offset; walls in one line joined.
//  4. The walls: one per footprint edge (Wall_NNN), its fit (RMS, points), the stretches of it the scan saw (unscanned
//     stretches left open) and its face as polygons in its own frame (along it, up it).
// Coordinates: local units (a metre = 'unit'), as the plugin's grids and rings.

#include "ccBuildingOutlines.h"

#include <string>
#include <utility>
#include <vector>

namespace WallPlanes
{
	//! a point near the building: x, y, z relative to Params::originX / originY / originZ (local units), h its height over
	//! the ground (metres), green: a plant's colour
	struct WallPoint
	{
		float x = 0.0f, y = 0.0f, z = 0.0f, h = 0.0f;
		bool  green = false;
		float bright = -1.0f; //!< (26 Nov 2026) its light, 0-255 from the scan's colours (the mean of R, G, B); -1 unknown
	};

	struct Params
	{
		double unit    = 1.0;  //!< local units per metre
		double originX = 0.0, originY = 0.0, originZ = 0.0; //!< what the points are relative to (local units)
		double cell    = 0.1;  //!< the grid (metres); 0.2 for a very large building
		double height  = 0.0;  //!< the building's height over the ground (metres; its roof's middle)
		double reach   = 7.0;  //!< how far outside the roof-first outline walls are looked for (metres)
		double arcadeDepth = 5.0; //!< overhang strips up to this deep are left out of the footprint (metres; 0: none)
		bool   snapDirections = true; //!< walls within 5 degrees of the main directions (or 45 degrees) turned onto them
		std::string debug;            //!< a path start: the grids written as PGM pictures there (tests only)
		std::vector<double> othersHeight; //!< the other buildings' heights (metres, as 'others'; 0: unknown; empty: no annexes left out)
		bool   openFront = false; //!< an overhang strip's front must be open (an arcade's arches, a walkway's columns), not a solid wall (on trial: off)
		//! (26 Nov 2026, on trial: 0 off) the open-face cue instead of openFront's fill: an overhang strip is left out only when its outer face
		//! shows a regular row of openings between piers, 0.5 to 2 m up and reaching the ground - bits: 1 openings seen through (empty), 2
		//! openings darker than the piers (the scan's colours), 4 both read together column by column; 7 any (see OpenFaceRow). The strips
		//! along one side (an arcade's bays parted by its buttresses, gaps up to 1.5 m) are judged together; under 10 m2 or with a front
		//! under 4 m they are left out as before (ragged bits of the edge)
		int    openFace = 0;
		//! (26-27 Nov 2026; the dialog's "wall_face_near", on since 27 Nov) a wall's face may stand a little behind its edge: its tops (Wall::faces) from that face's
		//! points instead of the edge's. (A) the empty-edge rule: the depth within 1.5 m whose 0.2 m layer fills the most 0.25 m cells
		//! (2 m or more up, no higher than the edge's own points reach) is 0.2 to 1.0 m BEHIND the edge, and the edge's own layer holds a
		//! quarter of its cells or fewer; tops from 0.25 m round it. (B) the tower rule: a layer 0.2 to 0.5 m behind fills 20 cells or more
		//! over the edge's own top and rises 2 m or more over it; tops from 0.3 m round a line fitted through those points (it may run
		//! askew to the edge) - Wall::faceRule 2, and the 2D drawings then give that side its tower's top. St Peter: the low wall north
		//! of the chancel, 0.75 m behind its edge, drawn at the eaves (13.09 m against 9.55 m); the north-west tower's 2.2 m south face,
		//! 0.4-0.5 m behind, drawn at the aisle's 18.7 m against the tower's 26 m
		bool   faceNear = false;
	};

	//! one wall: a vertical plane along one edge of the footprint
	struct Wall
	{
		BuildingOutlines::Point a, b; //!< its ends on the footprint (local units; outside to the right of a -> b)
		double zLow = 0.0, zHigh = 0.0; //!< its lowest and highest points (local units, relative to originZ)
		double rms = 0.0;    //!< the fit's RMS (metres)
		size_t points = 0;   //!< the points within 0.25 m of it
		double seen = 0.0;   //!< the share of its length with points (0.25 m steps)
		double footSeen = 0.0; //!< the share of its length with points at its foot, 0.3 to 2.5 m up (under 30 %: its foot not scanned -
		                       //!< RECONSTRUCTED, e.g. drawn down from the wall seen above an arcade's roof)
		bool   fitted = false; //!< fitted to its points (false: kept from the traced edge - too few points)
		std::vector<std::pair<double, double>> runs; //!< the stretches the scan saw (metres from a)
		std::vector<std::vector<std::pair<double, double>>> faces; //!< each stretch's face: (metres from a, z local) closed
		double faceShift = 0.0; //!< (Params::faceNear) how far its faces were taken off its edge (metres, + = outside); 0: on the edge
		double faceBest = 0.0;  //!< (Params::faceNear, for the debug lines) the nearest face's depth found (metres, + = outside)
		int    faceCells = 0, faceEdgeCells = 0; //!< (Params::faceNear) the cells its layer and the edge's own layer fill
		double faceOwnTop = -1.0; //!< (Params::faceNear) how high the edge's own points reach (metres over the ground; -1 none)
		int    faceRule = 0;      //!< (Params::faceNear) 0 not moved, 1 the empty-edge rule, 2 the tower rule
		int    faceTowerCells = 0; //!< (Params::faceNear) the tower rule's cells over the edge's own top, 0.2-0.5 m behind
		double faceTopMax = -1.0;  //!< (Params::faceNear) the moved face's highest bin top (metres over the ground under its points)
		double faceFitA = 0.0, faceFitB = 0.0; //!< (Params::faceNear) the moved face's line: depth = A + B * metres from a (metres, + = outside)
	};

	struct Result
	{
		BuildingOutlines::Ring footprint;              //!< counter-clockwise (local units); empty when none
		std::vector<BuildingOutlines::Ring> overhangs; //!< the strips left out (arcades, walkways), counter-clockwise
		std::vector<Wall> walls;                       //!< one per footprint edge, in its order
		double support   = 0.0; //!< the share of the footprint's length on walls seen (40 % of their length or more)
		double footSupport = 0.0; //!< the share of the footprint's length whose foot was seen (walls with 30 % of their foot or more)
		double area      = 0.0; //!< m2
		double seedArea  = 0.0; //!< the roof-first outline's area (m2)
		double overhang  = 0.0; //!< how far in from the roof-first outline the walls stand (metres; the seed's shrink)
		double yardsLeftOut = 0.0; //!< m2 of walled parts with no roof left out
		double annexesLeftOut = 0.0; //!< m2 of lower buildings against it left out (annexes: buildings of their own)
		size_t annexes = 0;
		double overhangArea = 0.0; //!< m2 of overhang strips left out
		double solidFrontArea = 0.0; //!< (26 Nov 2026, the open-face cue) m2 of strips kept in: their front is solid, no open arcade
		double mainDirection = 0.0; //!< radians (mod 90 degrees)
		size_t wallCellsLow = 0, wallCellsMid = 0;
		std::string why; //!< what happened (or why there is no footprint)
	};

	//! The building's walls and its footprint from them. 'seed': the roof-first outline (local units, either way round);
	//! 'others': the other buildings' outlines (their cells are never taken)
	Result Find( const std::vector<WallPoint>& points, const BuildingOutlines::Ring& seed, const std::vector<BuildingOutlines::Ring>& others,
	             const Params& params );

	//! the main directions of a ring the shared way (PostTerra's method note 4.1, third issue, 23 Nov 2026): edge directions
	//! mod 180 weighted by length squared; the first holds the most weight within 15 degrees, its edges set aside, the next
	//! found among the rest while it holds 5 % of the whole weight or more; 4 at most; each the weighted mean of its edges
	//! (doubled angles, halved). Radians, in [0, pi)
	std::vector<double> MainDirections( const BuildingOutlines::Ring& ring, double tolDeg = 15.0 );

	//! One side of a building's elevations by the shared main-sides rule: the ring's edges [first, last] (indices into the
	//! counter-clockwise ring, last may pass the end), its line (a point and the direction, outside to the right)
	struct MainSide
	{
		size_t first = 0, last = 0;     //!< edges of the ring (edge i runs from corner i to corner i + 1)
		double px = 0.0, py = 0.0;      //!< a point on its line
		double dx = 1.0, dy = 0.0;      //!< its direction (the way round)
		double ax = 0.0, ay = 0.0, bx = 0.0, by = 0.0; //!< its ends, brought square onto its line
		double length = 0.0;            //!< (the ring's units)
	};

	//! The shared main-sides rule (PostTerra's method note 4.1, third issue, 23 Nov 2026), on a counter-clockwise ring in
	//! units of 'metre' a metre:
	//! 1-2. main directions (MainDirections); an edge within 15 degrees of one takes it exactly, the others keep their own;
	//! 3. the walk starts at the first edge of 2 m or more whose previous edge of 2 m or more (shorter ones skipped) turns
	//!    over 15 degrees from it, else at the longest edge;
	//! 4. a following edge joins the side when within 15 degrees of the side's first edge and its middle within 1.5 m of that
	//!    edge's line;
	//! 5. pieces under 2 m of another direction between two edges of the side join it, 8 in a row at most; pieces not
	//!    followed by an edge of the side start a new side;
	//! 6. the side's line: its edges binned by their middles' offset from the first edge's line in 10 cm steps; the step
	//!    holding the most length is the wall's plane, at the length-weighted mean offset of the edges within 15 cm of it;
	//! 7. the first and last corners brought square onto that line (a side under 2 m gets no elevation: the caller's);
	//! 8. a curved wall's pieces (each under 2 m) are not sides of their own (rule 5 and the 2 m test).
	std::vector<MainSide> MainSides( const BuildingOutlines::Ring& ring, double metre );

	//! an arch of an open arcade, on its face: from 'u0' to 'u1' along it, from the ground up to 'top' (the units of the points)
	struct Arch
	{
		double u0 = 0.0, u1 = 0.0, top = 0.0;
		double depth = 0.0; //!< the face's surface (d of the points)
	};

	//! The arches of an open arcade's face (25 Nov 2026, St Peter: the arcade's openings on a sparse drone scan were not found by
	//! the general opening finder). On a grid of 0.25 m: a column is a pier when its points fill half of its height from 0.5 to
	//! 2 m, open when they fill a fifth or less; an arch is a run of open columns 1 to 4 m wide with a pier on both sides within
	//! 0.5 m and the arcade closed over it (the first row from 2 m up filled across half of its width or more, under 6 m, with
	//! more of the face above it): from the ground to that row. 'points': u, d, h of WallPoint (u along the face, d out of it,
	//! h over the ground), 'unit' = units a metre
	std::vector<Arch> ArcadeArches( const std::vector<BuildingOutlines::WallPoint>& points, double length, double unit );

	//! (26 Nov 2026, the open-face cue chosen with PostTerra after 27 Nov: "a regular row of arch openings found on the strip's outer
	//! face" and "darkness in the arches where the scan has colour") Is a face open - an arcade's arches between its piers - or solid?
	//! On a grid of 0.25 m along the face: its surface the median depth of its points 2.5 to 6 m up (else 0.5 to 2 m), the points within
	//! 0.6 m of it. Each 0.25 m column, from 0.5 to 2 m up: 'cue' 1 - a pier when its points fill half of that height, open when they
	//! fill a fifth or less (seen through); 'cue' 2 - by its points' median light (WallPoint bright, 0-255; NaN unknown): dark under 0.66
	//! of the face's light (the 85th percentile of the columns' medians), a pier at 0.8 of it or more ('cue' is a set of bits: open when
	//! any of those asked finds a row). An opening: a run of
	//! open (dark) columns 0.75 to 5 m wide with a pier within 0.5 m on both sides, reaching the ground (at 0.1 to 0.5 m up 60 % of their
	//! columns seen through or dark: a shop window's stall riser is neither). Open: three or more openings in a row along it - of those 0.6
	//! to 1.6 times their median width, each the next a step on or two or three (one missed between; the step the lower quartile of
	//! their spacings, within 30 %) - filling a third of the row's length or more (an arcade's arches are about as wide as its piers or
	//! wider; a solid front's door and windows in a row are not). 'cue' 4 reads both together, column by column (open when seen through
	//! or dark, a pier when filled and not dark); 7 all three. 'points': u, d, h (units; h over the
	//! ground) and bright of WallPoint, 'unit' = units a metre. 'why' (optional) gets the figures
	bool OpenFaceRow( const std::vector<BuildingOutlines::WallPoint>& points, double length, double unit, int cue, std::string* why = nullptr );
}

#endif
