//##########################################################################
//#                                                                        #
//#                 LEICA CLOUD MAPPER - qAniqAI plugin                    #
//#                                                                        #
//#  Survey tools without CloudCompare types, so they can be tested on     #
//#  their own: floor plans from indoor scans, and the changes between     #
//#  two scans of the same place.                                          #
//#                                                                        #
//##########################################################################

#ifndef CC_SURVEY_TOOLS_HEADER
#define CC_SURVEY_TOOLS_HEADER

#include <cstddef>
#include <cstdint>
#include <algorithm>
#include <vector>

namespace SurveyTools
{
	// ------------------------------------------------------------------
	// Floor plans
	// ------------------------------------------------------------------

	//! A floor of a building: a large horizontal surface people stand on
	struct FloorLevel
	{
		double z    = 0.0; //!< height of the floor surface (grid units)
		double area = 0.0; //!< horizontal surface seen at that height (grid units squared)
	};

	//! Finds the floors of a scanned building: the heights where many columns (0.5 m across) have a
	//! thin horizontal surface - a floor, the ground, a ceiling, a roof deck - more than the walls and
	//! furniture around them. Floors less than 'minHeadroom' apart keep the upper one (the slab's top,
	//! not the ceiling under it). Points are thinned on the way in, so any size of cloud goes.
	class LevelFinder
	{
	public:
		LevelFinder( double unit, double minX, double minY, double maxX, double maxY, double minZ, double maxZ, size_t expectedPoints );
		void add( double x, double y, double z );
		//! The floors, lowest first. 'minArea' in grid units squared (default: 30 m2)
		std::vector<FloorLevel> finish( double minArea = -1.0 );
		//! Instead of finish(): every horizontal surface of 'minArea' or more (grid units squared), lowest first - the
		//! ceiling under a slab and the floor on it both (finish() keeps the upper of two less than a metre apart)
		std::vector<FloorLevel> surfaces( double minArea );

	private:
		double m_unit, m_minX, m_minY, m_minZ, m_bin, m_column;
		int    m_cols = 0, m_bins = 0;
		size_t m_keepEvery = 1, m_seen = 0;
		std::vector<uint64_t> m_keys; //!< column * bins + bin of the kept points
	};

	//! A line of a floor plan
	struct PlanLine
	{
		double x0 = 0.0, y0 = 0.0, x1 = 0.0, y1 = 0.0;
		int    kind = 0; //!< 0 wall, 1 door (opening down to the floor), 2 window (wall under it)
		//! m: the wall's thickness as measured on the scan (PlanBuilder::measure) - the line is then the wall's middle; 0: not
		//! measured, the line is a face of the wall (as PlanBuilder::build finds them). A door or window: its wall's
		double thick = 0.0;
	};

	//! The faces of a plan's walls (each measured wall its two faces, else the line itself) - for what wants the faces the cut
	//! went through, as PlanBuilder::build gives them (the furniture beside the walls)
	std::vector<PlanLine> WallFaces( const std::vector<PlanLine>& lines, double unit );

	struct PlanParams
	{
		double unit      = 1.0;  //!< grid units per metre
		double cell      = 0.05; //!< m: the plan's raster
		double minWall   = 0.5;  //!< m: shorter straight runs are furniture or clutter
		double joinGap   = 0.2;  //!< m: breaks in a wall up to this are closed (scanning shadow)
		double minOpening = 0.6; //!< m: narrowest door or window
		double maxOpening = 5.0; //!< m: widest (a garage or shop opening)
		int    minPoints = 2;    //!< points for a plan cell to count as wall
	};

	//! A room of a floor plan: the space closed in by walls, doors and windows
	struct PlanRoom
	{
		std::vector<double> outline;      //!< x0 y0 x1 y1 ... along the wall faces (closed)
		double area = 0.0;                //!< grid units squared
		double cx = 0.0, cy = 0.0;        //!< a point well inside it (for its label)
	};

	//! Tidies a plan for drawing: wall ends within 45 cm of a wall across them are taken to it (clean corners
	//! and T-junctions), and pieces of one wall that now meet are joined. 'angle' = the plan's main direction
	void TidyPlan( std::vector<PlanLine>& lines, double angle, const PlanParams& params );

	//! The rooms of a plan: the spaces closed in by its walls, doors and windows (gaps up to 30 cm are taken
	//! as closed), from 'minArea' to 'maxArea' m2 (an open hall or the outside is not a room)
	std::vector<PlanRoom> FindRooms( const std::vector<PlanLine>& lines, double angle, const PlanParams& params,
	                                 double minArea = 2.0, double maxArea = 2000.0 );

	//! The walls of one floor, from a horizontal cut through it (by default 1.2 m above the floor):
	//! the building's main direction is found, the walls are the straight runs of the cut along that
	//! direction and across it, and the gaps between two runs of one wall are doors (open down to the
	//! floor) or windows (wall under them, seen in a second, low cut 0.15-0.5 m above the floor).
	class PlanBuilder
	{
	public:
		explicit PlanBuilder( const PlanParams& params );
		void addCut( double x, double y ); //!< a point of the cut
		void addLow( double x, double y ); //!< a point of the low cut (under window sills)
		void addFloor( double x, double y ); //!< a point of the floor itself (a few cm either side of its level): where it is open floor
		//! A point of a high cut, under the ceiling (2.15 to 2.45 m up): only what goes on up is there - the walls, not the desks,
		//! shelves and partitions the 1.2 m cut goes through. With enough of them the walls are found in it (the doors and windows
		//! still in the 1.2 m cut: gaps in a wall there, its lintel above them)
		void addHigh( double x, double y, double z );
		//! The plan; 'angle' = the main direction used (radians)
		std::vector<PlanLine> build( double& angle ) const;
		//! The plan's walls measured on the scan (the user, 5 Nov 2026: "the floor plan isnt accurate MAKE IT MOREEE ACCURATE",
		//! with a video of an architect tracing each wall's two faces on the cut): each face put where its points are (their
		//! middle, not its 5 cm cell); the two faces of one wall - parallel, 10 to 65 cm apart, nothing between them in the cut
		//! and no floor (the inside of the wall) - one wall on its middle, as thick as they are apart; a face seen alone given
		//! its wall on the side with no floor (a facade scanned from inside: outwards); the doors and windows put on their
		//! wall's middle. Sets PlanLine::thick. 'angle' as build() gave it
		void measure( std::vector<PlanLine>& lines, double angle ) const;
		size_t cutPoints() const { return m_cut.size() / 2; }

	private:
		PlanParams m_params;
		std::vector<float> m_cut, m_low, m_high;
		std::vector<float> m_highZ;    //!< the high cut's heights (from the first one's)
		double m_hz0 = 0.0;
		//! the high cut's points on something going on up through it (a wall), not on a flat top (a tall cabinet, a shelf, a
		//! light fitting, a duct): their 5 cm cell's points spanning half the cut's height or more
		std::vector<float> standingHigh() const;
		bool useHigh() const { return m_high.size() / 2 >= std::max<size_t>( 2000, m_cut.size() / 40 ); } //!< enough of a high cut to find the walls in
		std::vector<uint64_t> m_floor; //!< the floor's 2.5 cm cells (from the origin), each once after compactFloor()
		size_t m_floorKept = 0;        //!< how many were left by the last compactFloor()
		void compactFloor();
		double m_ox = 0.0, m_oy = 0.0; //!< offset kept out of the floats
		bool   m_haveOrigin = false;
	};

	//! Something standing on a floor inside the building: a chair, a table, a cabinet...
	struct PlanObject
	{
		std::vector<double> outline;  //!< x0 y0 x1 y1 ... (closed): its rectangle (the smallest, at any angle)
		double width  = 0.0;          //!< m: the longer side of its rectangle
		double depth  = 0.0;          //!< m: the shorter side
		double height = 0.0;          //!< m: its top above the floor
		double area   = 0.0;          //!< m2: the floor it covers, seen from above
		double cx = 0.0, cy = 0.0;    //!< its centre (grid units)
		int    kind   = 0;            //!< see PlanObjectName()
	};
	//! "object", "chair", "table", "cabinet", "sofa", "stool" (kind 0 to 5)
	const char* PlanObjectName( int kind );

	struct FurnitureParams
	{
		double unit      = 1.0;  //!< grid units per metre
		double cell      = 0.05; //!< m: the raster (coarser on a very large floor)
		double minHeight = 0.3;  //!< m: anything lower (a mat, a cable, bumps in the floor) is left out
		double maxHeight = 2.2;  //!< m: the tallest furniture; what goes on up towards the ceiling is a wall, a column or a partition
		double minArea   = 0.05; //!< m2
		double maxArea   = 6.0;  //!< m2: a bigger piece is a lump of several things, a stage or a stair, not one piece of furniture
		double wallGap   = 0.12; //!< m: what stands within this of a wall line belongs to the wall
	};

	//! The furniture of one floor - anything standing on it inside the building: the points of the storey (its floor up to
	//! the next floor) seen from above, each spot measured from the floor under it (a storey's floor is not one height: a
	//! raised part, a corridor a step up). What stands 0.3 to 2.2 m tall and is not wall (on the plan's wall lines, or going
	//! on up towards the ceiling) is grouped into pieces, a lump of several pulled apart where they touch narrowly; a piece
	//! not under a ceiling (a car, a bin in the yard, the facade seen from outside) is left out. Each piece gets its rectangle
	//! and a kind from its size and height (a guess: a chair is small and up to 1.3 m tall, a table flat on top at 0.6 to
	//! 0.95 m, a cabinet or shelf 1.3 m or taller...)
	class FurnitureFinder
	{
	public:
		//! 'floorZ' the floor, 'topZ' the next floor up (or the roof): grid units
		FurnitureFinder( const FurnitureParams& params, double minX, double minY, double maxX, double maxY, double floorZ, double topZ );
		void add( double x, double y, double z ); //!< any point of the storey (others are ignored)
		//! The pieces, the largest first; 'walls' = the floor's plan (its walls are left out)
		std::vector<PlanObject> finish( const std::vector<PlanLine>& walls );
		//! The plan's wall lines (kind 0) that are no walls of the building: low things under the open sky - a parked car,
		//! a fence, a planter cut through 1.2 m up (1 for those: under a third of the line goes on up past the tallest
		//! furniture, and four places in five along it have no ceiling a metre off on either side). A facade goes on up,
		//! a partition inside has the ceiling over it
		std::vector<unsigned char> standAlone( const std::vector<PlanLine>& lines );

	private:
		void   prepare();                 //!< the floor under every spot, what stands there, the ceiling (once)
		size_t squareOf( size_t c ) const; //!< the metre square of a cell
		FurnitureParams m_params;
		double m_ox = 0.0, m_oy = 0.0, m_floor = 0.0, m_storey = 0.0, m_cs = 1.0, m_coarse = 1.0;
		int    m_cols = 0, m_rows = 0, m_ccols = 0, m_crows = 0;
		std::vector<float>    m_low;  //!< per cell: its lowest point (m from the level's floor), NaN: none
		std::vector<uint64_t> m_bins; //!< per cell: which 10 cm height bins (from 1 m under the level's floor) have points
		bool m_prepared = false;
		std::vector<float>         m_top;     //!< per cell: the top of what stands there, from the floor under it (m), NaN: none
		std::vector<unsigned char> m_tall;    //!< per cell: something just past the tallest furniture (a wall going on up)
		std::vector<unsigned char> m_upper;   //!< per cell: anything past the tallest furniture (a wall, a column, a ceiling)
		std::vector<unsigned char> m_covered; //!< per metre square: a ceiling over half of it
	};

	// ------------------------------------------------------------------
	// Changes between two scans
	// ------------------------------------------------------------------

	//! One area that changed between two scans
	struct ChangeArea
	{
		int    id = 0;
		int    kind = 0;      //!< see ChangeKindName()
		double area = 0.0;    //!< grid units squared
		double volume = 0.0;  //!< signed: added (+) or removed (-), grid units cubed
		double meanChange = 0.0, maxChange = 0.0; //!< height change (signed; max = largest magnitude)
		double cx = 0.0, cy = 0.0;                 //!< centre
		std::vector<double> outline;               //!< x0 y0 x1 y1 ... around the cells (closed)
	};
	const char* ChangeKindName( int kind );

	struct ChangeParams
	{
		double unit      = 1.0;
		double cell      = 0.5;  //!< m
		double threshold = 0.0;  //!< m: smallest height change that counts (0 = from the noise, at least 0.3 m)
		double minArea   = 2.0;  //!< m2: smaller changed patches are left out
	};

	//! Heights of the top surface of each scan on one grid, their difference, the noise level of
	//! the unchanged part, and the areas that rose or sank by more than the threshold - each with
	//! its area, volume and a kind: a new or removed structure (tall, flat on top), vegetation grown
	//! or cut (rough on top), ground raised or lowered (fill, cut, stockpiles), or another change.
	class ChangeFinder
	{
	public:
		ChangeFinder( const ChangeParams& params, double minX, double minY, double maxX, double maxY );
		void addBefore( double x, double y, double z );
		void addAfter( double x, double y, double z );
		//! 'shift' = the median height difference over the unchanged area (a misaligned scan),
		//! which is taken out before anything else; 'noise' = the spread of what is left there
		std::vector<ChangeArea> finish( bool removeShift, double& shift, double& noise, double& threshold );

		int    cols() const { return m_cols; }
		int    rows() const { return m_rows; }
		double originX() const { return m_ox; }
		double originY() const { return m_oy; }
		double cellSize() const { return m_cell; }
		//! after finish(): the height difference per cell (NaN where only one scan has points)
		const std::vector<float>& difference() const { return m_diff; }
		const std::vector<float>& after() const { return m_after; }
		const std::vector<int>&   areaOfCell() const { return m_label; }
		//! after finish(): the spread of the differences over the unchanged part. Much more than the noise when
		//! the surface moved broadly (smoothly over large areas), or the scans are tilted against each other
		double spread() const { return m_spread; }

	private:
		ChangeParams m_params;
		double m_ox, m_oy, m_cell;
		int    m_cols = 0, m_rows = 0;
		std::vector<float> m_before, m_after, m_beforeLow, m_afterLow, m_diff;
		std::vector<int>   m_label;
		double             m_spread = 0.0;
	};

	// ------------------------------------------------------------------
	// Footprint lines: the walls of the buildings, seen from the top, as straight CAD lines
	// ------------------------------------------------------------------

	struct FootprintParams
	{
		double unit        = 1.0;  //!< grid units per metre
		double cell        = 0.25; //!< m: the grid the walls are found on
		double minSpan     = 1.8;  //!< m: a wall stands at least this high in a cell (cars, bushes and kerbs do not)
		int    minPoints   = 4;    //!< wall points for a cell to count
		double minLine     = 1.0;  //!< m: shorter lines are dropped
		double fitTol      = 0.25; //!< m: points this far from a wall's line belong to it
		double splitGap    = 1.0;  //!< m: a wall's points are cut into two lines at a break this long
		double joinGap     = 3.5;  //!< m: pieces of one straight wall up to this far apart are joined
		double joinOffset  = 0.35; //!< m: ... when they are this close to one line
		double bendReach   = 2.0;  //!< m: a facade that bends a little (a curved street) is joined at the bend
		double cornerReach = 1.5;  //!< m: walls meeting at a corner are extended or trimmed to it
		double snapAngle   = 6.0;  //!< degrees: lines this close to a main direction of the site are made exactly parallel to it (0 = off)
		bool   lumpyWalls  = true; //!< without normals: a patchy column (30-60% filled) is a wall when the columns beside it fill
		                           //!< it in (the rough walls of a drone photo survey, under the eaves)
	};

	//! A footprint line, in the same units and coordinates as the points
	struct FootprintLine
	{
		double x0 = 0.0, y0 = 0.0, x1 = 0.0, y1 = 0.0;
		double z       = 0.0;   //!< foot of the wall (low end of its points)
		int    points  = 0;     //!< wall points it was fitted to
		double rms     = 0.0;   //!< how far those points are from it (grid units)
		bool   squared = false; //!< turned onto one of the site's main directions
		double leafy   = 0.0;   //!< share of those points coloured like leaves (0 when no colours were given)
	};

	struct FootprintResult
	{
		std::vector<uint32_t>      wallPoints;  //!< indices (into the candidates given) of the points on the walls
		std::vector<FootprintLine> lines;
		std::vector<double>        directions;  //!< the site's main wall directions, radians in [0, pi)
		size_t wallCells = 0, gridCols = 0, gridRows = 0;
		double cellUsed  = 0.0;                 //!< m (larger than asked for on a very large site)
	};

	//! The footprint of the buildings as straight lines along their walls. 'xyz' = all points (x y z, stride 3),
	//! 'candidates' = the points whose normal is near horizontal (walls, car sides, leaves...), with that normal's
	//! x and y in 'nx', 'ny'. Cells where those points stand at least minSpan high are walls; each wall's points
	//! (grouped by facing direction) get a straight line fitted to them, cut at breaks; pieces of one wall are
	//! joined, lines near the site's main directions are squared to them, and corners are closed.
	//! Without normals ('nx' and 'ny' empty), every point is a candidate and each wall cell faces across the line that
	//! the wall cells around it form (a heap of them - a tree, a corner - faces no way and is left out).
	//! 'leafy' (optional, one per candidate): 1 where the point is coloured like leaves, for FootprintLine::leafy.
	FootprintResult FootprintLines( const float* xyz, const std::vector<uint32_t>& candidates, const std::vector<float>& nx,
	                                const std::vector<float>& ny, const FootprintParams& params,
	                                const std::vector<uint8_t>* leafy = nullptr );

	//! Tracing a slice of a scan (the PostTerra tutorial's colour index: every wall cut at one height) into lines
	struct SliceTraceParams
	{
		double unit      = 1.0;  //!< grid units per metre
		double cell      = 0.1;  //!< m: the grid the slice is drawn on
		double closeGap  = 0.2;  //!< m: gaps up to this wide in a wall are bridged
		double fatWidth  = 0.6;  //!< m: parts of the slice wider than this (a roof or a floor cut flat) are traced round their edge
		double simplify  = 0.05; //!< m: the lines keep within this of the slice (Douglas-Peucker)
		double minLength = 0.5;  //!< m: shorter lines are dropped
		double minSpeck  = 0.1;  //!< m2: specks of the slice smaller than this are dropped
	};

	struct TracedLine
	{
		std::vector<double> x, y;
		bool                closed = false;
	};

	//! The lines along a slice of a scan, seen from the top: down the middle of each wall it cuts (a thin band of points),
	//! round the edge of anything wider. 'xy' = the slice points (x y, stride 2), in grid units.
	std::vector<TracedLine> TraceSlice( const std::vector<double>& xy, const SliceTraceParams& params, double* cellUsed = nullptr );
}

#endif
