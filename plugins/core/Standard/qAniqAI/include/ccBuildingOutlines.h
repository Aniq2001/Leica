//##########################################################################
//#                                                                        #
//#                 LEICA CLOUD MAPPER PLUGIN: qAniqAI                     #
//#                                                                        #
//##########################################################################

#ifndef CC_BUILDING_OUTLINES_HEADER
#define CC_BUILDING_OUTLINES_HEADER

// Building footprints from a grid of "building" cells.
// Plain C++ with no CloudCompare types, so it can be tested on its own.
//
// Grid convention (the same as the DTM code): cell (x, y) covers
// [originX + x * cellSize, originX + (x + 1) * cellSize) in X and the same in Y,
// and is stored at index y * cols + x.

#include <cstddef>
#include <limits>
#include <vector>

namespace BuildingOutlines
{
	struct Point
	{
		double x;
		double y;
	};
	using Ring = std::vector<Point>;

	struct Params
	{
		double cellSize      = 0.5;
		int    closeCells    = 1;     //!< closing radius in cells: bridges small gaps in a roof
		int    openCells     = 1;     //!< opening radius in cells: cuts thin walls, fences and specks
		double minArea       = 20.0;  //!< buildings smaller than this (m2) are dropped
		double holeArea      = 25.0;  //!< holes smaller than this (m2) are filled; larger ones are courtyards
		bool   splitByHeight = true;  //!< separate touching buildings where the roof steps by more than heightStep
		double heightStep    = 2.5;
		double simplify      = 0.0;   //!< Douglas-Peucker tolerance in metres; 0 = 1.5 cells
		bool   square        = true;  //!< straighten edges to the building's main directions
		double squareTolDeg  = 15.0;  //!< edges within this angle of a main direction are snapped
		//! How the cell steps are turned into lines:
		//! 0 = simplified cell edges (buildings mode),
		//! 1 = straight: the steps become straight lines, square corners where the shape is square,
		//! 2 = smooth: the steps become gentle curves,
		//! 3 = grid: the cell steps exactly as traced
		int    edges         = 0;
		//! With edges = 1, only shapes where at least this share of the outline follows two
		//! perpendicular directions get square corners (0 = square every shape)
		double squareShare   = 0.0;
		//! 0 to 3: how strongly ragged edges are ironed out before the lines are drawn
		//! (0 = not at all). Works with every edges setting except grid.
		int    smoothing     = 0;
		//! Square every edge to exact 90 degree corners (as in "Regularize building footprint",
		//! right angles), falling back to the best-fitting rectangle when that is not faithful.
		//! Off: only edges within squareTolDeg of the main directions are squared.
		bool   rightAngles   = false;
		//! Grid units per metre (the cloud's global scale, usually 1). Smoothing, straightening and
		//! squaring work to fixed distances in metres, so a fine grid does not keep metre-sized zigzags.
		double unit          = 1.0;
		//! Buildings seen only as walls (ground or mobile scans): an area closed in by walls that the
		//! scanner could not see into (almost no points inside) is filled as part of the building, up
		//! to this size (m2 in grid units squared). Courtyards with ground points stay open. 0 = off.
		double unseenFillArea = 0.0;
		//! With unseenFillArea: an unseen area is only filled as a building when the walls round it stand at least this
		//! high above the ground (metres; the median of its border) - a yard behind a boundary wall or a fence is not a
		//! building. Needs 'tallAbove' in Extract; 0 = no such test.
		double minWallHeight = 3.0;
		//! With unseenFillArea: fill the yards too - an area closed in by walls (the block of a street scan) is the
		//! building's even where the ground shows through gaps and gateways (a reference set drew each block as one
		//! building; with ground seen inside, only the walls and the unseen corners were). Off: courtyards with
		//! ground points stay open.
		bool fillYards = false;
		//! Buildings joined only by a link under 3 m wide (a covered walkway between two blocks) are split into one building
		//! a block, wherever the 1.5 m within each one's edge taken away leaves two cores of 25 m2 or more
		bool splitNecks = false;
		//! With splitByHeight and 'peerGround': two touching roof parts of a building are two buildings where their own roof
		//! levels (each part's median) stand peerStep metres or more apart and they are peers - the lower at least 75 % as high
		//! above the ground as the higher, the smaller at least half the larger's area (attached blocks of a terrace) - not a
		//! porch, an annex, a wing or a tower on its building
		bool   splitPeers = false;
		double peerStep   = 1.0;
		//! With 'peerGround' too: a porch's roof - a flat part 1.5 m or more under the part it adjoins, 25 m2 or more and 1.5 m
		//! wide, mostly outside that part's convex hull, the roof stepping by a metre or more along half their border - is a
		//! building of its own (the shared way: PostTerra's note 12.2)
		bool   splitPorches = false;
		//! For splitPorches (the shared guard): per cell, whether something stands under its roof (a point from 1 m over the
		//! ground to half a metre under the cell's top). A porch's roof is 20 m long at most and 2.3 m wide or more, open under
		//! its outer edge along 60 % or more, with two columns or more under it; without this grid none is split off
		const std::vector<unsigned char>* underRoof = nullptr;
		//! the ground height under each cell for splitPeers (the same grid as 'ground', which the small parts' test reads)
		const std::vector<float>* peerGround = nullptr;
		//! The ground height under each cell (the same grid as the occupancy, NaN = unknown), or null.
		//! With it, a small part lower than 2.5 m above the ground (a car, a bin, a bush) is not joined
		//! to a much taller building it touches - it stays apart and is dropped as small - when splitting
		//! by height (a low min_height let it in). Only used when its size matches the grid.
		const std::vector<float>* ground = nullptr;
	};

	struct Building
	{
		Ring               outer;         //!< counter-clockwise, not repeating the first point
		std::vector<Ring>  holes;         //!< clockwise courtyards
		Ring               smooth;        //!< the true edge as scanned, as a smooth line (counter-clockwise)
		//! The edge as traced, through the middle of the cell sides: the cell steps taken out, not smoothed - a star's
		//! notches 1 m deep are still there (the smooth line rounds them away at 0.4 m cells)
		Ring               traced;
		//! The regular outline: square corners (or 45 degree chamfers) all round, on the building's
		//! main direction. In buildings mode (edges 0 with rightAngles) it is 'outer' itself; with
		//! the other edge styles it comes alongside. Empty when the shape is not a building.
		Ring               regular;
		double             area      = 0.0; //!< outer minus holes (m2)
		double             perimeter = 0.0; //!< length of the outer ring (m)
		int                label     = 0;   //!< value of this building in the label grid (1..n)
		size_t             cells     = 0;
		bool               squared   = false;
		size_t             rawCorners        = 0;   //!< corners of the outline as traced from the cells
		size_t             simplifiedCorners = 0;   //!< after Douglas-Peucker, before squaring
		double             rawArea           = 0.0; //!< area of the outline as traced (m2)
		bool               rightAngled       = false; //!< the outline is a building shape: square corners (or 45 degree chamfers) all round
		//! Share of its cells filled in as the inside of a building seen only as walls (a ground or mobile
		//! scan: closed in by walls, nothing scanned inside - see Params::unseenFillArea). Such a building
		//! has no scanned roof.
		double             wallsOnlyShare    = 0.0;
	};

	struct Stats
	{
		size_t occupied       = 0; //!< building cells before cleaning
		size_t afterCleanup   = 0; //!< after closing, hole filling and opening
		size_t segments       = 0; //!< separate parts before merging
		size_t merged         = 0; //!< small or enclosed parts merged into a neighbour
		size_t tooSmall       = 0; //!< parts dropped for being under minArea
		size_t courtyards     = 0;
		size_t wallEnclosed   = 0; //!< areas closed in by walls and filled as buildings
		size_t necksSplit     = 0; //!< buildings split off where a narrow link joined them to another (Params::splitNecks)
		size_t peersSplit     = 0; //!< attached blocks split off at their own roof level (Params::splitPeers)
		size_t porchesSplit   = 0; //!< porch roofs split off from the building they stand before (Params::splitPorches)
		//! Each step between two such blocks: their labels (as in the label grid returned) and their roof levels (grid units)
		struct PeerStep { int lower = 0, upper = 0; double lowerLevel = 0.0, upperLevel = 0.0; bool porch = false; }; //!< porch: the lower a porch's roof
		std::vector<PeerStep> peerSteps;
	};

	//! Traces the footprints. 'topZ' (highest point per cell, NaN when empty) is only
	//! needed to split touching buildings by height; it may be empty otherwise.
	//! 'labels' receives the building number of every cell (0 = not a building).
	//! 'seen' (optional) marks every cell with any point at all, ground included; it is
	//! needed for params.unseenFillArea.
	std::vector<Building> Extract( const std::vector<unsigned char>& occupancy,
	                               const std::vector<float>&         topZ,
	                               int cols, int rows, double originX, double originY,
	                               const Params& params,
	                               std::vector<int>& labels,
	                               Stats& stats,
	                               const std::vector<unsigned char>& seen = std::vector<unsigned char>(),
	                               const std::vector<float>& tallAbove = std::vector<float>() ); //!< topZ's height above the ground (for minWallHeight)

	//! How far each cell's top surface is from flat: RMS residual (m) of a plane
	//! through its 3 x 3 neighbourhood. NaN when fewer than 5 neighbours have a height.
	std::vector<float> Roughness( const std::vector<float>& topZ, int cols, int rows, double cellSize );

	//! Building cells from the per-cell measures: a cell counts when its top is flat
	//! enough (roofs) and, when colours are given, not a rough green canopy (trees).
	std::vector<unsigned char> Classify( const std::vector<float>& topZ,
	                                     const std::vector<float>& roughness,
	                                     const std::vector<float>& greenness, // may be empty
	                                     double maxRoughness, double greenLimit,
	                                     size_t& roughCells, size_t& greenCells );

	//! Ground height beside each building: the 20th percentile of 'lowZ' (lowest
	//! non-building point per cell) within 'radius' cells outside its outline.
	//! Returns one value per label (index 0 unused); NaN when nothing was found.
	std::vector<double> GroundBeside( const std::vector<int>& labels, const std::vector<float>& lowZ,
	                                  int cols, int rows, int radius, int labelCount );

	//! The building's envelope, drawn the way CloudCompare's contour tool draws it around a
	//! segmented building: the convex outline of its upper walls and roof. Only the cells that
	//! stand at least half the building's height above the ground count, so awnings, steps,
	//! cars and bushes along the walls are left out, and a corner that was never scanned is
	//! closed with a straight line. 'topAbove' is the height of each cell's top point above the
	//! ground (NaN when empty), 'groundSeen' marks the cells where the ground was seen.
	//! Returns an empty ring when an envelope would not be faithful: when what it adds to the
	//! building is open ground (a yard, the inside of an L or a U), the squared outline is right.
	//! 'lowAbove' (optional, same grid) is the height of each cell's lowest point at least half a
	//! metre above the ground: where a side's outermost line is roof only (an eave, nothing below
	//! it) and a wall reaching down runs along that side within 2 m inside, the side is drawn on
	//! the wall - the building's footprint, not its roof's shadow.
	//! 'wallsOnly': thin pieces under 6 m2 (under 2 m wide: a pole, a lamp arm, a tree against the wall)
	//! that stick out more than 1.5 m are taken off the building's cells before the envelope is drawn - for
	//! a building seen only as walls, whose envelope they would pull out over the street. The caller
	//! compares with the envelope drawn without it.
	Ring Envelope( const std::vector<int>& labels, int label,
	               const std::vector<float>& topAbove, const std::vector<unsigned char>& groundSeen,
	               int cols, int rows, double originX, double originY, double cellSize,
	               double unit, double minHeight, double* buildingHeight = nullptr,
	               const std::vector<float>* lowAbove = nullptr, bool wallsOnly = false );

	//! Signed area (positive = counter-clockwise)
	double SignedArea( const Ring& ring );

	//! The smallest rectangle (any angle) around a ring: its four corners counter-clockwise,
	//! the first side being a long one. Returns false for a degenerate ring.
	bool BoundingRectangle( const Ring& ring, Ring& rectangle );

	//! Sparse scans (a house seen with 1 to 8 points a square metre comes out jagged or rounded):
	//! every right-angled building under 'maxArea' (grid units squared) whose outline fills at least
	//! 'minFill' of a rectangle is drawn as that rectangle - turned the way the buildings within 60 m
	//! run (a street of houses shares one direction), or its own smallest rectangle when that fits
	//! it better. Returns how many were redrawn.
	size_t RectangulateSmall( std::vector<Building>& buildings, double unit, double maxArea, double minFill );

	//! The outline of a building seen from one side (an elevation), traced from a grid of the
	//! cells its points fall in when projected on that side: column u along the side, row v up.
	//! Gaps up to 'closeMetres' are closed, everything inside is filled, and the outer edge is
	//! traced as straight lines. Returns the ring in (u, v) units of the grid (origin at cell
	//! 0, 0); empty when there are too few cells. 'unit' = grid units per metre.
	//! With 'standOnGround', the side is drawn as an elevation drawing is: each column filled from
	//! the ground line (row 0) up to the highest thing in it, so the outline is the roof line on
	//! top and one straight ground line along the bottom (no notches where the foot of the wall
	//! was hidden). Lone specks are dropped first.
	//! With 'fullWidth' (and standOnGround) the outline spans every column, first to last, the
	//! empty ones at either end taking the height of the nearest one seen.
	Ring Silhouette( const std::vector<unsigned char>& occupancy, int cols, int rows,
	                 double cellSize, double unit, double closeMetres, bool standOnGround = false,
	                 bool fullWidth = false );

	//! An opening in a wall: a window, or a door when it reaches the ground
	struct Opening
	{
		Ring   outline;      //!< in (u, v) grid units, counter-clockwise; always a rectangle (arches get their bounding box)
		double width  = 0.0; //!< grid units
		double height = 0.0;
		bool   door   = false;
		bool   dark   = false; //!< found by its colour (glass, the room behind it)
		bool   recessed = false; //!< found by sitting back from the wall
		bool   behind = false; //!< a shopfront or doorway seen above something in front of it (a parked car, a step), drawn on down to the ground
	};

	//! Windows and doors of one wall, from grids over the wall's plane (column u along the wall,
	//! row v up): 'wall' = cells with points on the wall (within about 0.3 m of its plane),
	//! 'depth' = how far the surface in each cell sits from the wall plane (grid units, negative =
	//! recessed, NaN = no points), 'bright' = how light each cell is (0..255 from the colours or
	//! the intensity, NaN = unknown; may be empty), 'front' = cells with something in front of the
	//! wall (a tree, a car: the wall behind was not scanned). An opening is a patch that is dark
	//! (glass and the room behind it), recessed, or empty, inside the wall's extent, minSize to
	//! maxWidth wide and minSize to maxHeight tall (metres), reasonably rectangular. Doors reach
	//! the ground line (run straight from pier foot to pier foot under shopfronts). Shopfronts
	//! joined to the floors above by a set-back strip are cut off on their own and split at their
	//! piers; the panes of one wide window, parted by glazing bars, are joined into one.
	std::vector<Opening> Openings( const std::vector<unsigned char>& wall, const std::vector<float>& depth,
	                               const std::vector<float>& bright, const std::vector<unsigned char>& front,
	                               int cols, int rows, double cellSize, double unit,
	                               double minSize, double maxWidth, double maxHeight,
	                               double tallDoorSill = 0.4, //!< (25 Nov 2026) an opening 2 m tall or more starting this close to the ground is a door too (metres)
	                               bool speckleFilled = false, //!< (25 Nov 2026) a wall cell with 5 of its 8 neighbours dark or set back is opening too (a gate's bars,
	                                                           //!< a tracery's thin stone: one patch, not fragments)
	                               double slenderMaxHeight = 0.0, //!< (25 Nov 2026) a slender opening (width 0.6 of its height or less) may be this tall (metres)
	                               bool pierGuard = false, //!< (25 Nov 2026) panes with a pier of light wall standing between them (0.15 m or more) stay two windows
	                               std::vector<unsigned char>* pierCells = nullptr, //!< (with pierGuard) out: the grid's pier cells (light wall in upright runs of 0.6 m or more)
	                               bool joinTestC = false ); //!< (26 Nov 2026) the joining test (c) instead (PiecesApart): panes stay two where it keeps them apart

	//! (26 Nov 2026) PostTerra's joining test (c), proposed on 25 Nov 2026 to test in both apps: do two pieces of an opening stay
	//! two? The boxes in a wall grid's (u, v) units, like an Opening's outline. Side by side: wall stands in their gap at 80 % or
	//! more of the 0.2 m height steps of their shared height (a step is wall when one of the gap's cells there has a point within
	//! 0.3 m of the face - 'wall': the any-point test), AND the gap looks more like the wall round the pair (0.1 to 0.6 m over their
	//! heads and under their sills, along the pair) than like the pair's insides, in depth OR in brightness (medians of the cells;
	//! the insides' cells with no points count as seen through, 2.5 m back). One over the other: the any-point test only, across
	//! their shared width in 0.2 m steps. 'why' (optional) gets the figures for a log line.
	bool PiecesApart( const std::vector<unsigned char>& wall, const std::vector<float>& depth, const std::vector<float>& bright,
	                  int cols, int rows, double cellSize, double unit,
	                  double ax0, double ax1, double ay0, double ay1, double bx0, double bx1, double by0, double by1,
	                  bool stacked, char* why = nullptr, size_t whySize = 0 );

	//! A building point for WallFaces(): position and height above the building's base (grid units)
	struct FacePoint
	{
		double x = 0.0, y = 0.0, h = 0.0;
	};

	//! The building seen square-on to each of its walls, standing on that wall: for every edge of
	//! 'walls' (the footprint at the ground, counter-clockwise, grid units) at least 'minWall'
	//! metres long, the skyline of the building's points within 'depth' metres behind the wall
	//! (and 'front' metres in front of it: a squared outline can run a little inside the real
	//! facade), from one end of the wall to the other, closed by the wall's straight ground line.
	//! Each face is returned in (u along the wall from its first corner, height above the base);
	//! faces of edges that are too short or have no points are empty. Together with the top and
	//! bottom outlines this is the building's 3D wireframe.
	std::vector<Ring> WallFaces( const Ring& walls, const std::vector<FacePoint>& points,
	                             double cellSize, double unit, double minWall = 1.0, double depth = 3.0, double front = 0.5,
	                             double closeMetres = 1.0 );

	//! A point of a building's roof for RoofWireframe(): position and height, grid units
	struct RoofPoint
	{
		double x = 0.0, y = 0.0, z = 0.0;
	};

	//! One line of a roof's wireframe, in 3D (grid units)
	struct RoofLine
	{
		enum Kind { Ridge = 1, Hip = 2, Valley = 3, Step = 4 };
		int kind = Ridge;
		double x0 = 0.0, y0 = 0.0, z0 = 0.0, x1 = 0.0, y1 = 0.0, z1 = 0.0;
		std::vector<double> path; //!< x, y, z, x, y, z... along the roof from the first end to the second (empty: the straight line)
	};

	//! What RoofWireframe() found
	struct RoofStats
	{
		size_t planes = 0, ridges = 0, hips = 0, valleys = 0, steps = 0;
		double planeArea = 0.0; //!< m2 of roof on the planes found (out of the outline's area)
	};

	//! The lines of a roof (its "truss" as seen from above): its points (the top surface of one building, as dense as
	//! the scan - up to a million) are put on a height grid of 'cell' (grid units) inside 'outline'. Across each cell
	//! the roof a little way to either side is compared: where it folds (15 degrees or more) the cell is on a ridge (level,
	//! the roof falling away on both sides), a hip (sloping) or a valley (the roof rising on both sides); where it jumps in
	//! height (35 cm or more: a wing or a storey higher) on a step. Those cells are grown into straight lines of 1.5 m or
	//! more. A sparse scan (cells over 30 cm) has its roof planes grown instead, and the lines drawn where two of them
	//! meet. Either way, a roof made of planes is then drawn as its roof plan (roofPlan: one closed frame, node to node);
	//! a cone or bell roof (folds meeting at its top) keeps its folds. Flat roofs give no lines but their steps.
	std::vector<RoofLine> RoofWireframe( const std::vector<RoofPoint>& points, const Ring& outline, double unit, double cell,
	                                     RoofStats* stats = nullptr );

	//! An outline moved onto the walls as scanned. Each edge of 'ring' at least 'minEdge' metres long
	//! is fitted to the densest upright surface among 'points' (x, y in grid units; the caller cuts them
	//! to a height band) from 'outside' metres outwards to 'inside' metres inwards of it: where that
	//! surface lies is taken every half metre along the edge, and a straight line fitted through those
	//! places, the ones that disagree left out. An edge keeps its line where the wall was seen along
	//! less than 40 % of it, or where the fit would turn it more than 'maxTurn' degrees. Corners go
	//! where neighbouring lines meet (two lines nearly in line are joined by a short step). Returns how
	//! many edges moved; 0 leaves 'ring' as it was - also when the result would cross itself or change
	//! the area by more than a quarter. 'moves' (optional) gets each edge's shift in metres at its
	//! middle (+ = outwards; NaN = kept). The ring may run either way round.
	//! Short edges between two fitted walls with no wall seen along them (up to 4 m in all: the outline
	//! wandering round a corner that was not seen) are left out where the walls meet near them. With
	//! 'reshape', a corner where both walls stop short of it (40 cm or more) with points carrying on
	//! across between their ends is cut as well, the cut fitted as a wall of its own (a splayed street
	//! corner); without it (refining an outline already fitted, at another height) no corner is cut.
	//! With 'outermost' each half metre takes the outermost surface in the whole band (not the one
	//! nearest the densest along the edge), and the line goes where most of them lie: the ground-floor
	//! walls set back under an overhang or behind the columns of an arcade, which stand in front of
	//! them only here and there.
	//! With 'edgeSpacing' > 0 (the scan's point spacing, grid units) the points are a roof seen from above and each edge
	//! goes onto the roof's outer edge (the outermost points every half metre, plus half the spacing) instead of a wall.
	size_t SnapToWalls( Ring& ring, const std::vector<Point>& points, double unit, double outside, double inside,
	                    double minEdge = 1.5, double maxTurn = 8.0, std::vector<double>* moves = nullptr, bool reshape = true,
	                    bool outermost = false, double edgeSpacing = 0.0 );

	//! The edge snap both apps share (PostTerra's 3D method 8b, 18 Nov 2026). Each straight side of 'ring' - a run of edges
	//! within 3 degrees of one direction and on one line (within 0.1 m), 'minSide' metres or longer, on the outline's main
	//! directions within 3 degrees (square to its neighbours; an oblique side stays) - moves onto the 2 % outermost of
	//! 'points' near it, in or out, when that is 'minMove' to 'maxMove' metres away: the points from 'inside' metres inside
	//! it to 'outside' metres outside, 0.5 m from its ends, 30 or more along half its length or more. Every vertex on that
	//! side's line (within 0.05 m, along it) moves with it - a corner of two moved sides takes both moves, a corner of a
	//! moved side and an oblique one the moved side's. x, y in grid units ('unit' per metre); the ring may run either way
	//! round. Returns how many sides moved (0 leaves 'ring' as it was, also when the result would cross itself or change
	//! the area by more than a quarter); 'moves' (optional) gets each moved side's shift in metres (+ = outwards).
	//! 'stepwise' (a wall's points, not a roof's): the 2 % outermost in each half-metre step along the side, and the side
	//! goes where most steps put it (the median), so a column, a post or a car in front of the wall here and there does not
	//! pull it out; half the side's steps (3 points or more each) are needed.
	size_t EdgeSnap( Ring& ring, const std::vector<Point>& points, double unit, double inside = 1.5, double outside = 1.0,
	                 double minMove = 0.05, double maxMove = 0.6, double minSide = 2.0, std::vector<double>* moves = nullptr,
	                 bool stepwise = false );

	//! One point near a wall: u = along the wall from its start, d = signed distance from the
	//! outline edge (positive = outwards), h = height above the wall's base, all in grid units;
	//! bright = 0..255 (NaN = unknown)
	struct WallPoint
	{
		double u = 0.0, d = 0.0, h = 0.0;
		float  bright = std::numeric_limits<float>::quiet_NaN();
	};

	//! The grids Openings() reads, for one wall
	struct WallGrid
	{
		int cols = 0, rows = 0;
		double cellSize = 0.0;
		std::vector<unsigned char> wall, front;
		std::vector<float> depth, bright;
		//! where the wall's surface is, per column: its distance from the outline edge (grid
		//! units). A wall is not always one flat plane along the outline edge: it can run at a
		//! slight angle to it, or step back and forth (a portico, a wing set back)
		std::vector<double> surface;
		int bandedMetres = 0; //!< (banded) metres where an upper band of the wall stands back 0.4 m or more and has its own surface
	};

	//! Builds a wall's grids from the points near it. The wall's surface is found piece by piece
	//! (the most common distance in each metre along the wall, smoothed over its neighbours), so
	//! a wall that drifts or steps away from the outline edge is still seen as wall. 'length' and
	//! 'height' in grid units; 'margin' = extra grid before u = 0 (the harness and the plugin
	//! use 0.25 m). Points are expected within about 2.5 m of the edge.
	WallGrid BuildWallGrid( const std::vector<WallPoint>& points, double length, double height,
	                        double cellSize, double unit, double margin, bool haveBrightness,
	                        bool banded = false ); //!< (25 Nov 2026) 4 m bands of the wall standing 0.4 m or more behind its lowest band get their own surface
	//! The fewest straight sides through a closed run of edge points (counter-clockwise, about evenly spaced, each one
	//! already moved onto the wall or the roof's edge it stands for): the run is cut where a new side pays for itself
	//! (dynamic programming: the squared distances of the points from their side, plus 'lambda' square metres for each
	//! side), each side's line is fitted through its points, turned onto one of the shape's main directions when within
	//! 'snapDeg' degrees of it and set where most of its points lie (the median), sides nearly in line are joined, and
	//! the corners go where neighbouring lines meet - or, where they would meet far from the corner seen (more than
	//! 2.5 m) or run nearly parallel, a short step joins them. 'unit' = grid units per metre. Returns an empty ring when
	//! the result is not a simple polygon.
	Ring FitSides( const std::vector<Point>& points, double unit, double lambda = 6.0, double snapDeg = 12.0 );

	//! The walls an outline does not follow: of the long straight runs of 'runs' (a traced edge in straight runs; those of
	//! 3 m or more, 'metre' grid units a metre), the share by length along whose middle no side of 'outline' runs within
	//! 'near' and 15 degrees. An eight-pointed star drawn as an octagon loses all of them. 'shortest': the shortest run
	//! that counts, in metres (a small building's walls are shorter: the 12 m star's are 2.5 m)
	double LostWalls( const Ring& runs, const Ring& outline, double metre, double near, double shortest = 3.0 );
	//! A traced edge moved onto the roof's edge as the points show it: every half metre along it (counter-clockwise), the
	//! outermost of 'points' within 30 cm along it and 'inside' to 'outside' grid units across it, plus half the scan's
	//! 'spacing' (the roof goes on to halfway to the next row of points). The grid's cells put the edge up to a cell outside
	//! the roof, cut its points and fill its notches (a 12 m star's, 1 m deep, came out half as deep at 0.4 m cells); the
	//! points keep them. A half metre with no points near keeps its place; where two cross over (at a notch), each takes
	//! the middle move of the five round it. Empty when under half of the edge had points near or the result is not a
	//! simple polygon. 'unit' = grid units per metre.
	Ring EdgeOnPoints( const Ring& edge, const std::vector<Point>& points, double unit, double inside, double outside, double spacing );
	//! What an outline does to the grid's buildings: the share of building 'label's own cells it leaves outside, and the
	//! cells of other buildings it takes in (as a share of the building's own cells)
	void RingOverLabels( const Ring& ring, const std::vector<int>& labels, int cols, int rows, int label, double originX, double originY, double cs,
	                     double& ownOutside, double& othersInside );

	//! The edge as traced: a closed run of edge points (counter-clockwise, each already moved onto the wall or the roof's
	//! edge it stands for) with the single jumps smoothed out (each point's offset from the run's chord replaced by the
	//! median of its five neighbours') and then simplified to within 'tolerance' metres (Douglas-Peucker). For a building
	//! too irregular for a few straight sides. 'unit' = grid units per metre. Empty when the result is not a simple polygon.
	Ring TraceEdge( const std::vector<Point>& points, double unit, double tolerance = 0.2 );

	//! A ring simplified to within 'tolerance' (grid units) of itself (Douglas-Peucker): the steps of a traced grid edge
	//! made straight runs, its one-cell notches dropped
	Ring SimplifyRing( const Ring& ring, double tolerance );
	//! Fills a polygon with triangles (ear clipping): 'outer' and 'holes' as in Building (either way round, not repeating
	//! the first point). 'vertices' gets the outer ring's points (counter-clockwise) followed by each hole's (clockwise),
	//! 'triangles' three indices into them per triangle, counter-clockwise. Returns false when there is nothing to fill
	//! (fewer than three distinct points, or a hole outside the ring).
	bool Triangulate( const Ring& outer, const std::vector<Ring>& holes, std::vector<Point>& vertices, std::vector<unsigned>& triangles );

	//! A ring without repeated points (consecutive, or the first one repeated at the end), turned to run counter-clockwise
	//! (or clockwise). Fewer than three points come back as they are. Triangulate() cleans its rings this way, so a caller
	//! that cleans them first gets its own points back in 'vertices', in order.
	Ring CleanRing( const Ring& ring, bool counterClockwise );

	//! A point near a building for the column search: plan position and height above the ground (grid units)
	struct ColumnPoint
	{
		double x;
		double y;
		double h;
	};
	//! How columns and posts are looked for (metres, turned to grid units by 'unit')
	struct ColumnParams
	{
		double cell         = 0.05; //!< grid cell
		double low          = 0.3;  //!< the band above the ground a column must fill: from ...
		double high         = 2.8;  //!< ... to
		int    slices       = 10;   //!< height slices in the band
		double fill         = 0.8;  //!< share of the slices with points (including the lowest and the highest two)
		double minSize      = 0.2;  //!< its longest side (or diameter) at least
		double maxSize      = 1.2;  //!< and at most
		double frontDepth   = 1.5;  //!< in front: its middle at most this far inside the outline (the outer edge of a five-foot way, a porch, an arcade)
		double outsideReach = 0.6;  //!< or this far outside it
		double ringIn       = 0.35; //!< on its own: the ring round it from this far ...
		double ringOut      = 0.9;  //!< ... to this far holds little else standing:
		double ringShare    = 0.08; //!< at most this share of its cells
		double maxDrift     = 0.15; //!< straight: the middle of each slice within this of the middle
		double aboveReach   = 3.0;  //!< something held up: points up to this far above the band ...
		size_t minAbove     = 5;    //!< ... at least this many, over it
		double unit         = 1.0;  //!< grid units per metre
	};
	struct Column
	{
		Ring   outline;          //!< counter-clockwise, at the ground (a rectangle, or 16 points round a round one)
		double cx = 0.0, cy = 0.0;
		double width = 0.0;      //!< metres (the diameter of a round one)
		double depth = 0.0;
		double height = 0.0;     //!< the band it was seen standing in (metres)
		double top = 0.0;        //!< metres above the ground: up to what it holds (a beam, a walkway's ceiling), else as high as it was seen
		bool   round = false;
		bool   oneSide = false;  //!< only one or two faces seen: its size across is taken as its width
		size_t points = 0;
	};
	struct ColumnStats
	{
		size_t candidates = 0, tooBig = 0, tooSmall = 0, notInFront = 0, notAlone = 0, notStraight = 0, holdsNothing = 0, inWall = 0, found = 0;
	};
	//! The columns and posts in front of a building (outline: its top outline; bottom: where its ground-floor walls
	//! stand, or null; theta: its main direction, radians). Interior columns are left out.
	std::vector<Column> FindColumns( const std::vector<ColumnPoint>& points, const Ring& outline, const Ring* bottom, double theta,
	                                 const ColumnParams& params, ColumnStats* stats = nullptr );

	//! The insides of buildings a scan never saw: areas closed in all round by scanned cells (not open to the scan's
	//! outside through a gap of more than a cell or two), at least 'minArea' (m2), most of their border (60 %) standing
	//! 'tallHeight' metres or more above the lowest point within 5 m (walls - not the ground round a pond or a clearing).
	//! 'seen' = the cells with points, 'top' / 'low' = their highest and lowest point (grid units; anything where not
	//! seen), 'cell' in grid units, 'unit' = grid units per metre. Returns their area (grid units squared); 'tallArea' gets
	//! the area of the scanned cells standing that tall, 'regions' how many insides. From the street (a terrestrial or
	//! mobile scan) a building's inside is never seen and its walls are thin, so the insides add up to a good share of the
	//! tall area; from above the roofs are seen.
	double UnseenInsides( const std::vector<unsigned char>& seen, const std::vector<float>& top, const std::vector<float>& low,
	                      int cols, int rows, double cell, double unit, double minArea, double tallHeight,
	                      double* tallArea = nullptr, size_t* regions = nullptr );

	//! Steps in a wall that the squared outline runs straight across (a wing set back, a bay standing out, a recessed
	//! entrance): every half metre along each edge the wall's outer face among 'points' (x, y in grid units, cut to a
	//! height band by the caller) within 'reach' metres either side, split into straight runs of at least 'minRun'
	//! metres that stand at least 'minStep' metres apart; each run becomes a piece of the outline at its own distance,
	//! with a square step between (where the side of the step was scanned, or else where one run's points give way to
	//! the next). Corners move along their other edge. Edges whose wall was not seen along enough of it are left
	//! alone, and so is a step that would make the outline cross itself. The ring may run either way round; returns
	//! how many steps were put in.
	size_t AddWallSteps( Ring& ring, const std::vector<Point>& points, double unit, double minStep = 0.4, double minRun = 1.5,
	                     double reach = 2.0 );

	//! Puts back the corners a squared outline cut off: a short edge ('maxLength' grid units at most) at about 45 degrees
	//! between two edges square to each other is a chamfer; where the cells of 'label' in 'labels' (a grid of 'cols' x
	//! 'rows' cells of 'cell' from originX / originY) fill at least 'minCover' of the triangle it cuts off (an outer corner) -
	//! or leave at least that share of it empty (an inner corner) - the two edges are run on to meet. Returns how many.
	size_t RestoreCorners( Ring& ring, const std::vector<int>& labels, int cols, int rows, int label, double originX, double originY,
	                       double cell, double maxLength, double minCover = 0.5 );

	//! The same, told by the walls as scanned ('points': x, y in grid units, cut to a height band by the caller): a cut
	//! corner is squared where the wall's points run on along both sides into the corner (twice as densely as along
	//! the cut, 20 points at least), and left cut where they follow the cut (a splayed street corner) or were not seen.
	size_t RestoreCorners( Ring& ring, const std::vector<Point>& points, double unit, double maxLength );
}

#endif
