//##########################################################################
//#                                                                        #
//#                 LEICA CLOUD MAPPER PLUGIN: qAniqAI                     #
//#                                                                        #
//##########################################################################

#ifndef CC_MODEL_TOOLS_HEADER
#define CC_MODEL_TOOLS_HEADER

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
	bool BakeTexture( const Mesh& mesh, const float* xyz, const unsigned char* rgb, size_t n, double radius, int maxSize, Texture& texture,
	                  unsigned threads );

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
		double    simplifyError = 0.0; //!< how far flat parts could move when made lighter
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
}

#endif
