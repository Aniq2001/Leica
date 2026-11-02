//##########################################################################
//#                                                                        #
//#                 LEICA CLOUD MAPPER PLUGIN: qAniqAI                     #
//#                                                                        #
//##########################################################################

#ifndef CC_MODEL_TOOLS_HEADER
#define CC_MODEL_TOOLS_HEADER

#include <array>
#include <cstddef>
#include <functional>
#include <string>
#include <vector>

//! Turning a scan into a 3D model: a closed, coloured surface through the points (screened
//! Poisson reconstruction), trimmed back to where the scan has points, snapped onto the scan and
//! coloured from it. Plain C++ (no Qt, no CloudCompare types) so every step can be tested on its
//! own; the plugin turns the result into a ccMesh.
namespace ModelTools
{
	//! Points with (optional) colours 0..255 and (optional) unit normals, three values each
	struct Points
	{
		std::vector<float> xyz;
		std::vector<float> rgb;    //!< empty = no colours
		std::vector<float> normal; //!< empty = no normals yet
		size_t size() const { return xyz.size() / 3; }
	};

	//! A triangle mesh with a colour per vertex (0..255, may be empty)
	struct Mesh
	{
		std::vector<float>    xyz;
		std::vector<float>    rgb;
		std::vector<unsigned> triangles; //!< three vertex indices each
		size_t vertexCount() const { return xyz.size() / 3; }
		size_t triangleCount() const { return triangles.size() / 3; }
	};

	//! Whether the surface reconstruction was built in (the qPoissonRecon plugin's library)
	bool Available();

	//! The cell size that brings the scan down to at most maxPoints (one averaged point per
	//! cell), never finer than minCell. The scan's own spacing is kept when it is small enough.
	double ThinningCell( const float* xyz, size_t n, size_t maxPoints, double minCell );

	//! The typical distance between neighbouring scan points on a surface (repeated points of
	//! merged scans counted once), from the points around a sample of them within 'radius'.
	double TypicalSpacing( const float* xyz, size_t n, double radius );

	//! One point per cell of a 3D grid: the average position, colour and normal (normals are
	//! added up and made unit length again) of the points in it. rgb / normals may be null.
	Points Thin( const float* xyz, const unsigned char* rgb, const float* normals, size_t n, double cell );

	//! Normals for points that have none: the plane fitted to the points within 'radius' of each
	//! one (at most maxNeighbours of the nearest), then made to agree with each other (a minimum
	//! spanning tree over the 8 nearest points, grown in each separate piece from its most
	//! upward-facing point, facing up), then each piece turned over if most of its clearly
	//! horizontal surfaces face down. Returns false when there are too few points.
	bool EstimateNormals( Points& points, double radius, int maxNeighbours, unsigned threads );

	//! Normals from a fitted plane at each point never know which side is out. After they have
	//! been made consistent with each other, this turns them all over when the ground and the
	//! roofs (surfaces facing mostly up or down) face down more often than up. Returns true when
	//! it turned them.
	bool FaceUp( Points& points );

	//! The same, piece by piece: points closer than linkDistance to each other form one piece
	//! (the building, a tree, a car...), and each piece is turned over on its own vote, because
	//! making the directions agree only works inside a piece. Returns how many pieces were turned.
	size_t FaceUpByPieces( Points& points, double linkDistance );

	//! Settings of the surface reconstruction
	struct SurfaceSettings
	{
		int   depth          = 10;   //!< finest level: 2^depth cells across the scan
		float pointWeight    = 4.0f; //!< how tightly the surface keeps to the points
		float samplesPerNode = 1.5f; //!< fewer = follows finer detail, more = smoother on noise
		unsigned threads     = 1;
	};

	//! Screened Poisson surface through the points (they need normals). Colours are carried
	//! over when the points have them.
	bool Reconstruct( const Points& points, const SurfaceSettings& settings, Mesh& mesh, std::string& error );
	//! The same with the default settings at the given depth
	bool Reconstruct( const Points& points, int depth, unsigned threads, Mesh& mesh, std::string& error );

	//! The level whose cells come closest to 'cell' across the points' extent (8 to 12)
	int DepthFor( const Points& points, double cell );
	//! The size of the finest cells at a level
	double CellSizeAt( const Points& points, int depth );

	//! Removes the triangles further than maxDistance from every point (Poisson closes the
	//! surface everywhere, including where nothing was scanned) and the vertices no triangle
	//! uses. Returns how many triangles were removed.
	size_t Trim( Mesh& mesh, const Points& points, double maxDistance );

	//! The same against the full scan (xyz, n points): a triangle stays when its centre and its
	//! three corners are all within maxDistance of a scan point.
	//! holeArea / holeSpan (0: none): the holes trimming would open up to that area and that size across are kept closed with
	//! the surface drawn there (the smooth patch over ground under a tree, a bit of wall not seen); holesClosed counts them
	size_t TrimToScan( Mesh& mesh, const float* xyz, size_t n, double maxDistance, unsigned threads, double holeArea = 0.0, double holeSpan = 0.0,
	                   size_t* holesClosed = nullptr, const double* countBox = nullptr );

	//! Drops the separate pieces of the model with fewer than minTriangles triangles (specks
	//! of noise, a bird, a bit of a passing car). Returns how many triangles were removed.
	size_t RemoveSmallPieces( Mesh& mesh, size_t minTriangles );

	//! Closes the model's small holes (a bit of wall or ground the scanner did not see, gaps in a tree's crown): each loop
	//! of open edges up to maxSpan across and maxEdges long gets a patch - rings drawn in from its edge to its middle, the
	//! heights between relaxed into a smooth surface and the colours blended in from the edge's (or the outline cut into
	//! triangles when the edge cannot all be seen from its middle). Where two holes meet at a corner they stay open, and so
	//! does the edge round a whole small piece (a flat shed roof whose walls were cut away): its middle is the piece itself.
	//! Returns how many holes were closed (with countBox x0, y0, x1, y1: those whose middle is inside it).
	size_t FillSmallHoles( Mesh& mesh, double maxSpan, size_t maxEdges, const double* countBox = nullptr );

	//! Moves each vertex onto the scanned surface under it: the plane through the scan points
	//! (with normals) within 'radius' that face the same way as the model there, by at most
	//! maxMove. Undoes the rounding of the surface fit on edges and corners. Returns the
	//! average move.
	double SnapToScan( Mesh& mesh, const Points& points, double radius, double maxMove, unsigned threads );

	//! Takes the scanner's noise out of flat surfaces without rounding edges (bilateral
	//! filter): each vertex moves along its normal towards the surface of the vertices within
	//! 'radius', counting only those within about 'noise' of its tangent plane, so steps and
	//! corners (much more than the noise) are left as they are.
	void SmoothNoise( Mesh& mesh, double radius, double noise, int iterations, unsigned threads );

	//! How closely the model follows the scan: distances from a sample of scan points to the
	//! model's surface (exact, to the nearest triangle), as the median and the 90th / 99th
	//! percentiles, and the share within 'near'. Points further than 'searchRadius' from every
	//! triangle count as that far.
	struct Deviation
	{
		double median = 0.0, p90 = 0.0, p99 = 0.0, withinNear = 0.0;
		size_t sampled = 0;
	};
	Deviation MeasureDeviation( const Mesh& mesh, const float* xyz, size_t n, size_t samples, double searchRadius, double nearDistance, unsigned threads );

	//! Fewer triangles where the surface is flat and evenly coloured, the shape kept: edges are
	//! collapsed cheapest first (quadric error metric, Garland & Heckbert) while the vertex stays
	//! within about maxError (root mean square) of the planes of the triangles it replaced, no
	//! triangle turns over, the surface stays a clean sheet and its border does not move. Only
	//! edges up to maxEdge long (0 = any) and whose ends differ in colour by at most maxColour
	//! per channel (0 = colour not looked at) are collapsed. Returns how many triangles went.
	//! targetTriangles (0 = none): stop as soon as no more than that many triangles are left - the lightest model of
	//! that many triangles the error allows (a model for the web or ArcGIS: maxError large, colours in a texture).
	size_t Simplify( Mesh& mesh, double maxError, double maxEdge = 0.0, double maxColour = 0.0, size_t targetTriangles = 0 );

	//! A picture of the model's colours and where each triangle's corners sit on it
	struct Texture
	{
		int width = 0, height = 0;
		std::vector<unsigned char> rgb; //!< width x height x 3, the first row at the top
		std::vector<float>         uv;  //!< 6 per triangle: u, v of its three corners (0..1, v from the bottom)
	};
	//! Paints the model's colours from the scan (xyz, rgb, n points) into a texture of at most maxSize x maxSize: every
	//! triangle gets its own little patch (two triangles share a square, split along its diagonal), and every texel there
	//! the colour of the scan where it lands on the triangle - the scan points within 'radius', the nearest counting most
	//! (twice as far when none is that close, else the model's own colour). A light model keeps the scan's colour detail
	//! that vertex colours lose with its large triangles. False when there is nothing to paint (no colours).
	//! plainWalls (a 2.5D model): the walls keep the model's own plain colour - a scan from the air has none for them
	bool BakeTexture( const Mesh& mesh, const float* xyz, const unsigned char* rgb, size_t n, double radius, int maxSize, Texture& texture,
	                  unsigned threads, bool plainWalls = false );

	//! Colours each vertex from the scan points (full resolution) within 'radius' of it, the
	//! nearest counting most. Vertices with no point that close keep their colour.
	void ColourFromScan( Mesh& mesh, const float* xyz, const unsigned char* rgb, size_t n, double radius, unsigned threads );

	//! The whole job, as the plugin runs it
	struct BuildOptions
	{
		int      detail  = 1;     //!< 0 low (fast, light), 1 medium, 2 high (finest, heavy)
		bool     smooth  = false; //!< take the scanner's noise out of flat surfaces
		double   metre   = 1.0;   //!< coordinate units per metre
		unsigned threads = 1;
		size_t   maxPoints = 0;   //!< at most this many thinned points (0: the detail's own limit), to fit the free memory
		double   cell      = 0.0; //!< the thinning cube to use (0: chosen from the detail's point limit) - set by the tiled build
		bool     check     = true; //!< measure how closely the model follows the scan at the end
		//! the holes kept closed where the scan has no points: up to this area (m2) and this span (m) - a model for
		//! SketchUp closes a roof the scanner did not fully see (30 m); the usual 10 m2 / 8 m keeps what was not scanned open
		double   holeArea = 10.0, holeSpan = 8.0;
		//! (2.5D) a building cut out of its scan, the ground round it gone: a rim of cells at the ground's height all round
		//! it, so its walls go down to the ground (without it they stopped at the roof's edge, a lid on sticks)
		bool     skirt = false;
		//! leave step 7 (made lighter) to the caller: the tiled build does it for one tile while the next one's surface is
		//! built (BuildReport::simplifyEdge / simplifyColour hold what it needs)
		bool     simplifyLater = false;
		//! (tiled build) only the holes closed inside this square (x0, y0, x1, y1) are counted - the tile's own, not those
		//! in the margin it shares with its neighbours (each counted them). x1 < x0: all
		double   countBox[4] = { 0.0, 0.0, -1.0, -1.0 };
	};
	struct BuildReport
	{
		double    spacing = 0.0, cell = 0.0, unit = 0.0, trimDistance = 0.0, surfaceCell = 0.0;
		int       depth   = 0;
		size_t    thinned = 0, trimmed = 0, specks = 0, simplified = 0;
		size_t    holesClosed = 0; //!< small holes closed (the surface's own patch kept, or a new one)
		bool      surface25D  = false; //!< built as a 2.5D surface (BuildSurface25D): one height per cell, walls down to the ground
		size_t    cellsFilled = 0;     //!< (2.5D) cells between scanned ones filled in
		size_t    spikes      = 0;     //!< (2.5D) lone high cells (a bird, a stray point) brought down to their neighbours
		double    simplifyError = 0.0; //!< how far flat parts could move when made lighter
		double    simplifyEdge = 0.0, simplifyColour = 0.0; //!< (simplifyLater) the rest of what Simplify is given
		bool      scanNormals = false;
		size_t    pointLimit  = 0; //!< the thinned-point limit used
		bool      limited     = false; //!< that limit made the thinning cubes larger than the scan's spacing asks for
		Deviation deviation;
	};
	//! Scan (xyz, optional rgb 0..255 and normals, n points) to a coloured model: spacing measured,
	//! points thinned, normals, surface, trimmed to the scan, specks dropped, (smoothed), coloured
	//! from the scan, flat parts made lighter, checked against it. stage( k ) is called as each
	//! step starts (1 to 8).
	bool BuildModel( const float* xyz, const unsigned char* rgb, const float* normals, size_t n, const BuildOptions& options,
	                 Mesh& model, BuildReport& report, std::string& error, const std::function<void( int )>& stage = nullptr );

	//! What kind of scan it is, for the model: points per square metre of the ground plan it covers, and how many of its
	//! roof edges (a step of 3 m or more between two 1 m cells) have points on the wall below them - a drone photo survey or
	//! a street scan sees walls, airborne lidar hardly any
	struct ScanLook
	{
		double density   = 0.0; //!< points per m2
		double wallShare = 0.0; //!< 0..1
		size_t steps     = 0;   //!< roof edges looked at
	};
	ScanLook LookAtScan( const float* xyz, size_t n, double metre );

	//! A 2.5D model: one height per cell - the top of what was scanned there; the gaps between scanned cells filled in,
	//! lone spikes (a bird) brought down - its cells' centres joined into triangles, so every roof gets walls straight
	//! down to the ground beside it and nothing is open. For a scan from the air: airborne lidar sees roofs and the ground
	//! and hardly any walls, and the surface fitted through the points (BuildModel) left a gap where each wall should be
	//! and its roofs floating. Coloured from the points at the top of each cell; flat parts made lighter as BuildModel
	//! does; checked against the scan. stage( k ) as BuildModel's (1, 3, 7, 8).
	//! classes (optional, per point - the file's LAS classes): the trees are told by them (3 to 5) and the buildings (6)
	//! are never taken for trees; without them, by their layers and their green
	bool BuildSurface25D( const float* xyz, const unsigned char* rgb, const unsigned char* classes, size_t n, const BuildOptions& options,
	                      Mesh& model, BuildReport& report, std::string& error, const std::function<void( int )>& stage = nullptr );

	//! The same job for a big site, tile by tile: one thinning cube for the whole scan (from a point budget several times
	//! a single build's, since each tile is built on its own and only its points are in memory at once), each tile built
	//! with 'overlap' metres of its neighbours around it and cut back to its own square, the pieces put together. Keeps
	//! the detail of the scan on a site a single build would have to coarsen. 'tile' metres square (0: chosen from the
	//! budget). progress( tile, tiles, step ) as each tile's step starts; 'stop' (optional) ends the job early.
	struct TiledReport : BuildReport
	{
		int    tiles = 0, built = 0;
		double tileSize = 0.0;
	};
	bool BuildModelTiled( const float* xyz, const unsigned char* rgb, const float* normals, size_t n, const BuildOptions& options,
	                      size_t pointBudget, double tile, double overlap, Mesh& model, TiledReport& report, std::string& error,
	                      const std::function<void( int, int, int )>& progress = nullptr, const std::function<bool()>& stop = nullptr );

	// ------------------------------------------------------------------
	// A building from a photo (or from the sizes the user gave)
	// ------------------------------------------------------------------

	//! A building as the user described it, or as Gemini read it off a photo: its size, storeys, roof, windows, colours
	struct BuildingSpec
	{
		double width        = 12.0; //!< m, along the front
		double depth        = 10.0; //!< m, front to back
		int    storeys      = 2;
		double storeyHeight = 3.2;  //!< m
		int    roof         = 0;    //!< 0 flat, 1 gable (its ridge along the front), 2 hip, 3 shed (a single slope, high at the front),
		                            //!< 4 curved (arched, wavy, a dome or a shell: the front's outline carried straight back)
		double roofHeight   = 0.0;  //!< m from the eaves to the ridge (0: a third of the depth for a pitched roof)
		double parapet      = 0.5;  //!< m, round a flat roof
		double overhang     = 0.4;  //!< m, the eaves of a pitched roof past the walls
		int    frontWindows = 3;    //!< per storey along the front (and the back)
		int    sideWindows  = 2;    //!< per storey along each side
		double windowWidth  = 1.2, windowHeight = 1.5, sill = 0.9; //!< m
		int    door         = 1;    //!< 0 none, 1 in the middle of the front, 2 at its left, 3 at its right
		bool   shopfront    = false; //!< the ground floor glazed all along the front (a shop)
		unsigned char wall[3] = { 214, 204, 186 }, roofColour[3] = { 128, 72, 58 }, glass[3] = { 64, 86, 108 },
		              frame[3] = { 238, 238, 232 }, doorColour[3] = { 105, 72, 48 }, base[3] = { 150, 145, 138 };
		//! A wall as photographed, straightened (top row first, 3 bytes a pixel), drawn on its wall from the ground to the
		//! eaves; none: the wall is drawn in its colour with its windows
		struct WallPhoto
		{
			int width = 0, height = 0;
			std::vector<unsigned char> rgb;
			bool valid() const { return width > 1 && height > 1 && rgb.size() >= static_cast<size_t>( width ) * height * 3; }
		};
		WallPhoto photos[4]; //!< the front, the back, the left side, the right side (left and right as seen facing the front)
		//! A curved roof's front outline: [s, t] in metres, s along the front from 0 to the width (rising), t the building's
		//! top there. Fewer than 3 points: an arch from the eaves up to the roof's height. The front's photo then reaches
		//! from the ground to the outline's top (not the eaves)
		std::vector<std::array<double, 2>> outline;
		//! A curved building seen from the side too: the side's outline, [s, t] in metres with s along the depth from the
		//! front. With it the building is what both outlines allow (each point as high as the lower of the two there),
		//! each part painted from the photo that faces it most
		std::vector<std::array<double, 2>> sideOutline;
		bool roundPlan = false; //!< the same from every side (a dome, a round tower): the front's outline turned round its middle
	};

	//! A picture of a scan (top row first, 3 bytes a pixel)
	struct ScanView
	{
		int width = 0, height = 0;
		std::vector<unsigned char> rgb;
	};
	//! Four pictures of a scan as if photographed straight on (no perspective) from the front (-y), the back (+y), the left
	//! (-x) and the right (+x), in that order, each as seen from there (the left's picture has the back on its left): every
	//! point drawn where it is, the nearest one in front, the gaps between points filled, white round the building.
	//! xyz from the scan's lowest corner (x, y, z >= 0), rgb its colours (null: grey by height), 'pixel' metres a pixel
	void ScanViews( const float* xyz, const unsigned char* rgb, size_t n, double pixel, ScanView views[4] );

	//! A curved building's front read off its photo (rgb, width x height, top row first). 'rough' is its outline as the
	//! AI pointed at it - shares of the picture from its top left, from the bottom-left corner on the ground, up and over
	//! the building's top, to the bottom-right corner on the ground; each column's top is then moved onto the picture's
	//! sharpest edge close to it (the building against the sky). Gives the outline along the base from the bottom-left
	//! corner ('outline': [along, up] in pixels, along rising), and the picture's part to straighten for the front: its
	//! corners (shares: bottom-left, bottom-right, top-right, top-left - for StraightenPhoto) from the base to just over
	//! the top. False when the outline makes no building (too few points, a base too short)
	bool TraceOutline( const unsigned char* rgb, int width, int height, const std::vector<std::array<double, 2>>& rough,
	                   std::vector<std::array<double, 2>>& outline, double corners[8] );

	//! A wall straightened out of a photo: its four corners in the picture (x, y as shares of its width and height
	//! from the top left, in the order bottom-left, bottom-right, top-right, top-left) mapped onto an outW x outH picture
	//! (top row first, 3 bytes a pixel). False when the corners make no four-sided wall
	bool StraightenPhoto( const unsigned char* rgb, int width, int height, const double corners[8], int outW, int outH,
	                      std::vector<unsigned char>& out );

	//! The building as a mesh with one texture: four walls (with the gable's triangle on each end of a gable roof), the
	//! roof, each face drawn on its own part of the texture - a wall its photo when it has one, every other wall in
	//! its colour with its windows storey by storey, the door at the front. x along the front, y to the back, z up from the
	//! ground, 'metre' units a metre
	bool BuildingFromSpec( const BuildingSpec& spec, double metre, Mesh& mesh, Texture& texture );

	//! Points on a textured mesh's faces about every 'spacing' (its units), each coloured from the texture where it lands:
	//! the model as a point cloud (to save as LAS)
	void SampleTexturedMesh( const Mesh& mesh, const Texture& texture, double spacing, std::vector<float>& xyz,
	                         std::vector<unsigned char>& rgb );
}

#endif
