//##########################################################################
//#                                                                        #
//#                 LEICA CLOUD MAPPER PLUGIN: qAniqAI                     #
//#                                                                        #
//##########################################################################

#ifndef CC_TERRAIN_TOOLS_HEADER
#define CC_TERRAIN_TOOLS_HEADER

// Terrain analysis (slope, aspect, roughness, hillshade), point classification
// (ground, vegetation by height, buildings) and noise detection.
// Plain C++ with no CloudCompare types, so it can be tested on its own.
//
// Grid convention (the same as the DTM code): cell (x, y) covers
// [originX + x * cellSize, originX + (x + 1) * cellSize) in X and the same in Y,
// is stored at index y * cols + x, and its height is the height at its centre.
// Y is north.

#include "ccBuildingOutlines.h"

#include <cstddef>
#include <cstdint>
#include <unordered_map>
#include <string>
#include <utility>
#include <vector>

namespace TerrainTools
{
	//! Physical memory free right now (bytes), 0 when it cannot be told
	unsigned long long AvailableMemory();

	//! Height at (x, y), interpolated between the four nearest cell centres; 'nodata'
	//! when none of them has a height.
	double HeightAt( const std::vector<double>& heights, int cols, int rows,
	                 double originX, double originY, double cellSize, double nodata,
	                 double x, double y );

	//! Slope in degrees (Horn's method, as in GIS software), aspect in degrees clockwise
	//! from north (the direction the slope faces, -1 where flat) and roughness (RMS residual
	//! of the best plane through the 3 x 3 neighbourhood, in height units) of every cell.
	//! NaN where the cell has no height. Missing neighbours take the cell's own height.
	void Analyse( const std::vector<double>& heights, int cols, int rows, double cellSize, double nodata,
	              std::vector<float>& slope, std::vector<float>& aspect, std::vector<float>& roughness );

	//! Hillshade, 1 (full shadow) to 255 (facing the sun); 0 where the cell has no height.
	//! azimuth: where the sun is, degrees clockwise from north (315 = north-west, the usual);
	//! altitude: sun height above the horizon in degrees (45 usual); zFactor exaggerates relief.
	std::vector<unsigned char> Hillshade( const std::vector<double>& heights, int cols, int rows,
	                                      double cellSize, double nodata,
	                                      double azimuth, double altitude, double zFactor );

	//! Class of a slope: 0 below breaks[0], i when breaks[i-1] <= slope < breaks[i],
	//! breaks.size() at or above the last break; -1 for NaN.
	int SlopeClass( float slope, const std::vector<double>& breaks );

	//! Compass sector of an aspect: 0 N, 1 NE, 2 E, 3 SE, 4 S, 5 SW, 6 W, 7 NW; 8 flat
	//! (no aspect, or a slope under flatSlope degrees).
	int AspectSector( float aspect, float slope, double flatSlope );

	//! Counts points in cubes of 'size' so isolated points (noise in the air, stray returns)
	//! can be found: a point is isolated when the 3 x 3 x 3 block of cubes around it holds
	//! fewer than 'minNeighbours' other points. Add every point, then ask.
	class Neighbourhood
	{
	public:
		//! the cube a point falls in, as add() counts it
		struct Cube
		{
			long long x, y, z;
			bool operator==( const Cube& o ) const { return x == o.x && y == o.y && z == o.z; }
		};

		Neighbourhood( double size, double minX, double minY, double minZ );
		Cube   cube( double x, double y, double z ) const;
		void   add( double x, double y, double z );
		//! points in the 3 x 3 x 3 block around (x, y, z), the point itself included
		size_t around( double x, double y, double z ) const;
		//! around() < minNeighbours + 1, the point's own cube looked at first and no further once the block holds enough
		//! points (the answer only depends on the point's cube: points of the same cube get the same one)
		bool   isolated( const Cube& c, size_t minNeighbours ) const;
		bool   isolated( double x, double y, double z, size_t minNeighbours ) const
		{
			return isolated( cube( x, y, z ), minNeighbours );
		}
		size_t cubes() const { return m_counts.size(); }

	private:
		uint64_t key( long long ix, long long iy, long long iz ) const;
		double m_size;
		double m_minX, m_minY, m_minZ;
		std::unordered_map<uint64_t, uint32_t> m_counts;
	};

	//! Low points (noise below the surface, as TerraScan's "low points"): a point, or a small group
	//! of at most 'maxGroup' points, lying at least 'depth' below every other point in the columns
	//! of 'cellSize' around it. A sunken floor, a drain or a pit has many points at its level, so it
	//! is not noise. Add every point, then ask.
	//! Points far below the ground around them (multipath reflections, "ghost" copies of buildings
	//! mirrored in glass or water): more than 5 m below the 16th lowest of the lowest points of the
	//! 2 m columns within 11 m. They pull a ground filter's cloth down into them and the ground around
	//! is lost, so they are left out of it. add() every point, finish(), then isDeep().
	class DeepPoints
	{
	public:
		DeepPoints( double unit, double minX, double minY, double maxX, double maxY );
		void add( double x, double y, double z );
		//! after all add()s: the reference level of each column
		void finish();
		bool isDeep( double x, double y, double z ) const;

	private:
		size_t cellOf( double x, double y ) const;
		double m_cell, m_depth, m_minX, m_minY;
		int    m_cols = 0, m_rows = 0;
		std::vector<float> m_lowest; //!< lowest point per column
		std::vector<float> m_level;  //!< the 16th lowest of the columns' lowest points within 11 m
	};

	class LowPoints
	{
	public:
		LowPoints( double cellSize, double minX, double minY, double maxX, double maxY, int maxGroup );
		void add( double x, double y, double z );
		bool isLow( double x, double y, double z, double depth ) const;

	private:
		size_t cellOf( double x, double y, int& cx, int& cy ) const;
		double m_cellSize, m_minX, m_minY;
		int    m_cols = 0, m_rows = 0, m_maxGroup = 5, m_keep = 6;
		std::vector<float>    m_lowest; //!< the m_keep lowest heights of each column, lowest first
		std::vector<uint32_t> m_count;  //!< points per column
	};

	//! The DSM to DTM filter of the photogrammetry suites (PCI Geomatica's DSM2DTM and its DEM editing filters),
	//! on a grid of heights:
	//!  1. the terrain filter takes out whatever stands on the ground up to objectSize across: a progressive
	//!     morphological filter (windows of 3, 5, 9, 17 ... cells up to the object size; a cell rising above the opened
	//!     surface by more than the slope 'gradient' allows over the window is taken out), then each part taken out
	//!     is looked at: when its sides are gentle (less steep than 'gradient' almost all round) it is a hill and goes
	//!     back (not on flat terrain);
	//!  2. bump and pit filters (size in cells, gradient in degrees) take out small bumps and fill small pits left;
	//!  3. a hybrid median (keeps breaklines) and a clamp filter (an average that may move no cell by more than a
	//!     percentage of the cell size) smooth the result.
	//! Every cell taken out is filled from the ground around it (FillGaps).
	struct DsmFilterSettings
	{
		double objectSize   = 100.0; //!< m: the largest thing to take out (a building, a stand of trees)
		double gradient     = 35.0;  //!< degrees: ground sloping less than this is terrain and stays
		int    terrain      = 1;     //!< 0 flat, 1 hilly, 2 mountainous
		std::vector<std::pair<int, double>> bumps; //!< (size in cells, gradient in degrees); size < 0: before the terrain filter
		std::vector<std::pair<int, double>> pits;
		int    median       = 9;     //!< final hybrid median of this size (odd, >= 3); negative: a plain median; 0: none
		int    clampSize    = 0;     //!< final clamp filter: an average over this many cells ...
		double clampPercent = 0.0;   //!< ... moving no cell by more than this % of the cell size
		double startStep    = 0.3;   //!< m: the smallest rise the openings take as the edge of something standing
		double terrainSlope = 0.0;   //!< the steepest the terrain itself rises (rise / run) over a window (0: by terrain type)
		double elevationThreshold = 0.5;  //!< m: a cell within this of the provisional terrain is ground ...
		double elevationScalar    = 1.25; //!< ... plus this times the terrain's slope across a cell
		bool   keepHills    = true;  //!< parts taken out with gentle sides all round go back (hills)
		int    buffer       = 0;     //!< cells around each thing taken out that go with it (the cells mixing roof and ground)
		bool   autoSlope    = false; //!< measure how steep the ground is and allow for it when steeper than terrainSlope
	};
	struct DsmFilterResult
	{
		std::vector<unsigned char> removed; //!< per cell: 1 taken out by the terrain filter, 2 a bump, 3 a pit
		size_t objectCells = 0, bumpCells = 0, pitCells = 0, filled = 0;
		size_t objects     = 0, hillsKept = 0, hillCells = 0; //!< parts taken out; parts kept as terrain (gentle sides)
		double measuredSlope = 0.0, slopeUsed = 0.0; //!< autoSlope: the ground's median slope, and the slope the filter allowed
		std::vector<int> windows; //!< the terrain filter's windows (cells)
		std::string error;
	};
	//! z: heights in local units ('unit' per metre), 'nodata' where there is nothing; cellSize in local units.
	//! Gaps inside the data are filled first. Returns false (result.error) when nothing is left to fill from.
	bool FilterDsm( std::vector<double>& z, int cols, int rows, double cellSize, double unit, double nodata,
	                const DsmFilterSettings& settings, DsmFilterResult& result );

	//! Fills each 'nodata' cell that has data in at least minDirections of the 8 directions (inside the data:
	//! 5 keeps the outside empty) from the nearest data in each direction (inverse distance), then relaxes the
	//! filled cells towards a smooth surface (relaxPasses). Returns the cells filled.
	size_t FillGaps( std::vector<double>& z, int cols, int rows, double nodata, int minDirections, int relaxPasses,
	                 const std::vector<unsigned char>* onlyThese = nullptr, int maxReach = 0 ); //!< onlyThese: just those cells; maxReach: cells (0: any)

	//! Fills the cells marked in 'fill' smoothly from all the data round them, however large the hole (a pyramid of
	//! averages, then bilinear from the coarser level: no star patterns), then relaxes them (relaxPasses).
	void FillSmooth( std::vector<double>& z, int cols, int rows, double nodata, const std::vector<unsigned char>& fill, int relaxPasses );

	//! Square grey-level morphology on a grid ('valid' marks the cells with a height): erosion (min over the
	//! w x w window), dilation (max); w odd. Cells not valid are ignored and come out unchanged.
	void Erode( const std::vector<float>& in, std::vector<float>& out, const std::vector<unsigned char>& valid, int cols, int rows, int w );
	void Dilate( const std::vector<float>& in, std::vector<float>& out, const std::vector<unsigned char>& valid, int cols, int rows, int w );
}

namespace PointClasses
{
	//! ASPRS LAS classes
	enum Class : unsigned char
	{
		Unclassified     = 1,
		Ground           = 2,
		LowVegetation    = 3,
		MediumVegetation = 4,
		HighVegetation   = 5,
		Building         = 6,
		LowPoint         = 7, //!< noise below the ground
	};

	struct Params
	{
		double cellSize            = 0.5;   //!< grid for finding the buildings (grid units)
		double unit                = 1.0;   //!< grid units per metre
		double groundThreshold     = 0.5;   //!< up to this far above the ground model (m) = ground
		double lowPointDepth       = 1.0;   //!< more than this far below it (m) = low point (7)
		double lowVegetationTop    = 2.0;   //!< low vegetation (3) up to this height (m)
		double mediumVegetationTop = 5.0;   //!< medium vegetation (4) up to this, high (5) above
		double buildingMinHeight   = 2.5;   //!< roofs stand at least this high (m)
		double minBuildingArea     = 20.0;  //!< m2
		double maxRoughness        = 0.3;   //!< m: rougher tops are tree canopy
		bool   useColour           = true;  //!< green points and green canopy are vegetation
		double greenLimit          = 0.1;   //!< excess green above which a colour counts as green
		double fillInsides         = 4000.0;//!< m2: buildings seen only as walls are filled up to this
		//! Points above the ground that are neither building nor vegetation-shaped (walls, fences,
		//! cars, poles, wires): false = vegetation by height, like the usual lidar workflows;
		//! true = unclassified (1), and only scattered, leafy points become vegetation.
		bool   othersUnclassified  = false;
		//! (26 Nov 2026, on trial: false) a low thing whose points lie on a thin smooth shell is never a shrub or a tree, whatever its
		//! colour: a cube under 3 m whose 3 x 3 x 3 block holds half of its points or more in smooth cubes (their own points within about
		//! 2.5 cm of a plane, 10 or more) - a parked car's panels, even tinted green - takes no part in the crowns, the shrubs or the
		//! green points' test outside buildings. A clipped hedge's leafy faces and its inside are not smooth (PostTerra's tinted-car case)
		bool   shellGuard          = false;
	};

	//! Excess green of a colour: (2G - R - B) / (R + G + B + 1)
	double ExcessGreen( const unsigned char* rgb );

	//! Two passes over the points: add() every point, finish(), then classify() every point.
	class Classifier
	{
	public:
		Classifier( const Params& params, double minX, double minY, double maxX, double maxY );

		//! 'above' = height above the ground model (grid units; NaN when unknown),
		//! 'rgb' = the point's colour or nullptr
		void add( double x, double y, double z, double above, const unsigned char* rgb );
		//! The first pass on several threads: addBands( n ) first; the caller puts each point in a band by its cellRow() (all
		//! the points of a row in the same band) and adds the points of each band in their order with add() and the band -
		//! different bands at the same time, on threads of their own. The same grids as one point after the other.
		void     addBands( unsigned n );
		unsigned cellRow( double y ) const; //!< the row of the grid a point is in
		void     add( double x, double y, double z, double above, const unsigned char* rgb, unsigned band );

		//! Finds the buildings; returns how many
		size_t finish();

		//! Second pass: the shape of the points around each point (flat surfaces - roofs, walls -
		//! or scattered, as in tree crowns), so trees inside a building's outline are told apart
		void addShape( double x, double y, double z, double above, const unsigned char* rgb = nullptr );
		//! After the second pass; returns how many 0.5 m cubes are vegetation-shaped
		size_t finishShape();

		//! Lidar returns (optional, with the second pass): whether the pulse that gave this point went on to give more
		//! (not its last return). Vegetation lets part of each pulse through, a roof or a wall does not: a metre cube with
		//! at least half its points not-last returns is foliage
		void addReturn( double x, double y, double z, double above, bool notLast );
		//! whether the point's metre cube is mostly not-last returns (three points or more); false without returns
		bool multiReturn( double x, double y, double z ) const;
		size_t multiReturnCubes() const; //!< how many metre cubes are mostly not-last returns

		//! The second pass on several threads: shapeBands( n ) makes n bands, each with cubes of its own. The caller puts each
		//! point in a band by its shapeRow() (all the points of a row in the same band) and adds the points of each band in
		//! their order, with addShape() / addReturn() and the band - different bands at the same time, on threads of their
		//! own. finishShape() puts the bands together: the same cubes with the same sums as one point after the other.
		void     shapeBands( unsigned n );
		unsigned shapeRow( double y ) const; //!< the row of a point's cubes (two rows of cubes, as a metre cube of returns spans)
		void     addShape( double x, double y, double z, double above, const unsigned char* rgb, unsigned band );
		void     addReturn( double x, double y, double z, double above, bool notLast, unsigned band );

		//! What classify() counts as it goes. classify() changes nothing in the classifier, so several threads can classify
		//! points at once, each with a tally of its own (added up afterwards)
		struct Tally
		{
			size_t byReturns = 0; //!< points made vegetation by their returns alone
			//! why a point in a building cell is not vegetation (counts, for testing): 0 no crown cube, 1 roof clutter under
			//! a flat roof, 2 not green at the top of a coloured building, 3 well under the top of its column, 4 vegetation
			size_t whyBuilding[5] = { 0, 0, 0, 0, 0 };
			int    lastWhy = -1; //!< the reason for the last point (testing): 0-4 as above, 5 scattered cube not leafy, 6 no cube
		};
		//! Third pass: the class of each point
		unsigned char classify( double x, double y, double z, double above, const unsigned char* rgb, Tally& tally ) const;

		//! After finishShape(): whether the point lies in a crown-shaped (scattered, clustered) cube.
		//! The building outline tool uses it to tell a tree canopy from a roof.
		bool leafy( double x, double y, double z ) const;

		int    cols() const { return m_cols; }
		int    rows() const { return m_rows; }
		double cellSize() const { return m_params.cellSize; }
		size_t buildingCells() const { return m_buildingCells; }
		double buildingArea() const; //!< m2 of building cells (before the one-cell margin)
		//! After finish(), before the shape pass: the buildings another classifier found on the same points and grid with a
		//! lower buildingMinHeight (low roofs: covered walkways, porches, annexes) added where these have none - so a
		//! building found here stays one even where the lower height joins it to something else. Returns how many
		//! buildings were added standing apart (one against a building found here is part of it; 0 when the grids differ).
		size_t takeLowRoofs( const Classifier& low );
		const std::vector<BuildingOutlines::Building>& buildings() const { return m_buildings; }
		const std::vector<int>& labels() const { return m_labels; }

	private:
		size_t cellOf( double x, double y ) const;

		Params m_params;
		double m_originX, m_originY;
		int    m_cols = 0, m_rows = 0;
		std::vector<float>         m_topZ;     //!< highest point at least buildingMinHeight above the ground
		std::vector<float>         m_topAbove; //!< its height above the ground
		std::vector<float>         m_rgbSum;   //!< colour sums of the points near each top (3 per cell)
		std::vector<int>           m_rgbCount;
		std::vector<unsigned char> m_groundSeen;
		std::vector<unsigned char> m_building; //!< building cells, with a one-cell margin
		std::vector<unsigned char> m_core;     //!< building cells, without it
		std::vector<unsigned char> m_roof;     //!< cells whose top is a roof (flat or evenly sloped, not green)
		std::vector<int>           m_labels;
		std::vector<BuildingOutlines::Building> m_buildings;
		size_t m_buildingCells = 0;
		bool   m_haveColour    = false;

		//! point moments per cube, relative to the cube's centre
		struct Moments
		{
			float n = 0, sx = 0, sy = 0, sz = 0, sxx = 0, sxy = 0, sxz = 0, syy = 0, syz = 0, szz = 0;
			float g = 0, gi = 0; //!< points coloured green (leaves), and at least a little green (leaves in shade)
			float above = 1.0e30f; //!< the lowest point's height above the ground (a hedge stands on it)
		};
		bool m_colourShapes = false; //!< colours were given with the shapes: crowns must be green
		uint64_t cubeKey( double x, double y, double z, long long& ix, long long& iy, long long& iz ) const;
		double   m_cube = 0.5;
		std::unordered_map<uint64_t, Moments>       m_moments;
		std::unordered_map<uint64_t, unsigned char> m_leafy; //!< vegetation-shaped cubes
		//! hedges and shrubs: scattered cubes stacked from the ground up to 6 m in a column (a hedge or a small tree
		//! against a wall, which the crown test rejects as a band or as too small); vegetation even in building cells
		std::unordered_map<uint64_t, unsigned char> m_shrub;
		//! planted beds on buildings: almost all leaf-green scattered cubes on building cells, 4+ touching (a hedge in a planter)
		std::unordered_map<uint64_t, unsigned char> m_planter;
		std::unordered_map<uint64_t, unsigned char> m_scatteredDbg; //!< (testing) the scattered cubes
		std::unordered_map<uint64_t, unsigned> m_leafyColumns; //!< vegetation-shaped cubes per column (x, y)
		//! colour scans: the columns a tree stands in (crown columns, their hollow middles filled, grown one cube out):
		//! everything above the ground in them that is not in a building cell is the tree
		std::vector<unsigned char> m_crownCols;
		long long m_crownX0 = 0, m_crownY0 = 0;
		int       m_crownW = 0, m_crownH = 0;
		bool crownColumn( long long ix, long long iy ) const
		{
			const long long gx = ix - m_crownX0, gy = iy - m_crownY0;
			return !m_crownCols.empty() && gx >= 0 && gy >= 0 && gx < m_crownW && gy < m_crownH && m_crownCols[static_cast<size_t>( gy ) * m_crownW + gx];
		}
		std::unordered_map<uint64_t, unsigned char> m_flat;  //!< cubes whose points lie on a flat surface
		std::unordered_map<uint64_t, unsigned char> m_shell; //!< (shellGuard) low cubes in a thin smooth shell: never vegetation
		std::unordered_map<uint64_t, std::pair<unsigned, unsigned>> m_returns; //!< metre cubes: points, not-last returns
		uint64_t metreKey( double x, double y, double z ) const;
		//! the first pass in bands (addBands): whether each band had colours, put together by finish() (each band on a cache
		//! line of its own: the threads write them)
		struct alignas( 64 ) AddBand
		{
			bool colour = false;
		};
		std::vector<AddBand> m_addBands;
		void addTo( bool& haveColour, double x, double y, double z, double above, const unsigned char* rgb );
		//! the second pass in bands (shapeBands): each band's cubes, metre cubes and whether it had colours, put together by
		//! finishShape()
		struct alignas( 64 ) ShapeBand
		{
			std::unordered_map<uint64_t, Moments>                       moments;
			std::unordered_map<uint64_t, std::pair<unsigned, unsigned>> returns;
			bool colour = false;
		};
		std::vector<ShapeBand> m_bands;
		//! addShape() / addReturn() into the given cubes (the classifier's own, or a band's)
		void addShapeTo( std::unordered_map<uint64_t, Moments>& moments, bool& colour, double x, double y, double z, double above,
		                 const unsigned char* rgb ) const;
		void addReturnTo( std::unordered_map<uint64_t, std::pair<unsigned, unsigned>>& returns, double x, double y, double z, double above,
		                  bool notLast ) const;

	};
}

#endif
