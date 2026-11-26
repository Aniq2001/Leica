//##########################################################################
//#                                                                        #
//#                 LEICA CLOUD MAPPER PLUGIN: qAniqAI                     #
//#                                                                        #
//##########################################################################

#include "ccTerrainTools.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cmath>
#include <exception>
#include <limits>
#include <thread>
#include <vector>

namespace
{
	const double kPi = 3.14159265358979323846;
	const float  kNaN = std::numeric_limits<float>::quiet_NaN();

	//! The 3 x 3 neighbourhood of a cell, a missing neighbour taking the cell's own height.
	//! n[dy + 1][dx + 1], dy = +1 is north. Returns how many neighbours had a height.
	int neighbours( const std::vector<double>& h, int cols, int rows, double nodata, int x, int y, double n[3][3] )
	{
		const double e = h[static_cast<size_t>( y ) * cols + x];
		int valid = 0;
		for ( int dy = -1; dy <= 1; ++dy )
		{
			for ( int dx = -1; dx <= 1; ++dx )
			{
				const int nx = x + dx;
				const int ny = y + dy;
				double v = e;
				if ( nx >= 0 && ny >= 0 && nx < cols && ny < rows )
				{
					const double w = h[static_cast<size_t>( ny ) * cols + nx];
					if ( w != nodata )
					{
						v = w;
						++valid;
					}
				}
				n[dy + 1][dx + 1] = v;
			}
		}
		return valid; // the centre included
	}

	//! Horn's gradient: dz/dx (east) and dz/dy (north)
	void gradient( const double n[3][3], double cellSize, double& dzdx, double& dzdy )
	{
		// n[2][*] is the row to the north, n[0][*] the row to the south
		dzdx = ( ( n[2][2] + 2.0 * n[1][2] + n[0][2] ) - ( n[2][0] + 2.0 * n[1][0] + n[0][0] ) ) / ( 8.0 * cellSize );
		dzdy = ( ( n[2][0] + 2.0 * n[2][1] + n[2][2] ) - ( n[0][0] + 2.0 * n[0][1] + n[0][2] ) ) / ( 8.0 * cellSize );
	}
}

namespace TerrainTools
{
	double HeightAt( const std::vector<double>& heights, int cols, int rows,
	                 double originX, double originY, double cellSize, double nodata,
	                 double x, double y )
	{
		if ( cols <= 0 || rows <= 0 || cellSize <= 0.0 )
		{
			return nodata;
		}
		// position in cell-centre units
		const double fx = ( x - originX ) / cellSize - 0.5;
		const double fy = ( y - originY ) / cellSize - 0.5;
		const int    x0 = static_cast<int>( std::floor( fx ) );
		const int    y0 = static_cast<int>( std::floor( fy ) );
		const double tx = fx - x0;
		const double ty = fy - y0;

		double sum = 0.0;
		double weights = 0.0;
		double nearest = nodata;
		double nearestWeight = -1.0;
		for ( int dy = 0; dy <= 1; ++dy )
		{
			for ( int dx = 0; dx <= 1; ++dx )
			{
				const int cx = x0 + dx;
				const int cy = y0 + dy;
				if ( cx < 0 || cy < 0 || cx >= cols || cy >= rows )
				{
					continue;
				}
				const double v = heights[static_cast<size_t>( cy ) * cols + cx];
				if ( v == nodata )
				{
					continue;
				}
				const double w = ( dx ? tx : 1.0 - tx ) * ( dy ? ty : 1.0 - ty );
				sum     += w * v;
				weights += w;
				if ( w > nearestWeight )
				{
					nearestWeight = w;
					nearest = v;
				}
			}
		}
		if ( weights > 1e-6 )
		{
			return sum / weights;
		}
		return nearest; // on the edge of the data: the nearest cell with a height, or nodata
	}

	void Analyse( const std::vector<double>& heights, int cols, int rows, double cellSize, double nodata,
	              std::vector<float>& slope, std::vector<float>& aspect, std::vector<float>& roughness )
	{
		const size_t n = static_cast<size_t>( cols ) * rows;
		slope.assign( n, kNaN );
		aspect.assign( n, kNaN );
		roughness.assign( n, kNaN );
		if ( cellSize <= 0.0 )
		{
			return;
		}
		for ( int y = 0; y < rows; ++y )
		{
			for ( int x = 0; x < cols; ++x )
			{
				const size_t i = static_cast<size_t>( y ) * cols + x;
				if ( heights[i] == nodata )
				{
					continue;
				}
				double nb[3][3];
				neighbours( heights, cols, rows, nodata, x, y, nb );
				double dzdx = 0.0;
				double dzdy = 0.0;
				gradient( nb, cellSize, dzdx, dzdy );
				const double g = std::sqrt( dzdx * dzdx + dzdy * dzdy );
				slope[i] = static_cast<float>( std::atan( g ) * 180.0 / kPi );
				if ( g < 1e-9 )
				{
					aspect[i] = -1.0f;
				}
				else
				{
					// the slope faces downhill: (-dzdx, -dzdy), measured clockwise from north
					double a = std::atan2( -dzdx, -dzdy ) * 180.0 / kPi;
					if ( a < 0.0 ) a += 360.0;
					if ( a >= 360.0 ) a -= 360.0;
					a += 0.0; // no "-0" for due north
					aspect[i] = static_cast<float>( a );
				}

				// roughness: least-squares plane through the cells that have a height
				double sx = 0, sy = 0, sz = 0, sxx = 0, syy = 0, sxy = 0, sxz = 0, syz = 0;
				int    m = 0;
				double zs[9], xs[9], ys[9];
				for ( int dy = -1; dy <= 1; ++dy )
				{
					for ( int dx = -1; dx <= 1; ++dx )
					{
						const int nx = x + dx;
						const int ny = y + dy;
						if ( nx < 0 || ny < 0 || nx >= cols || ny >= rows )
						{
							continue;
						}
						const double v = heights[static_cast<size_t>( ny ) * cols + nx];
						if ( v == nodata )
						{
							continue;
						}
						const double px = dx * cellSize;
						const double py = dy * cellSize;
						xs[m] = px; ys[m] = py; zs[m] = v; ++m;
						sx += px; sy += py; sz += v;
						sxx += px * px; syy += py * py; sxy += px * py;
						sxz += px * v; syz += py * v;
					}
				}
				if ( m < 5 )
				{
					continue;
				}
				// centred normal equations for z = a x + b y + c
				const double mx = sx / m, my = sy / m, mz = sz / m;
				const double cxx = sxx - m * mx * mx;
				const double cyy = syy - m * my * my;
				const double cxy = sxy - m * mx * my;
				const double cxz = sxz - m * mx * mz;
				const double cyz = syz - m * my * mz;
				const double det = cxx * cyy - cxy * cxy;
				double a = 0.0, b = 0.0;
				if ( std::fabs( det ) > 1e-12 )
				{
					a = ( cxz * cyy - cyz * cxy ) / det;
					b = ( cyz * cxx - cxz * cxy ) / det;
				}
				double ss = 0.0;
				for ( int k = 0; k < m; ++k )
				{
					const double r = zs[k] - ( mz + a * ( xs[k] - mx ) + b * ( ys[k] - my ) );
					ss += r * r;
				}
				roughness[i] = static_cast<float>( std::sqrt( ss / m ) );
			}
		}
	}

	std::vector<unsigned char> Hillshade( const std::vector<double>& heights, int cols, int rows,
	                                      double cellSize, double nodata,
	                                      double azimuth, double altitude, double zFactor )
	{
		const size_t n = static_cast<size_t>( cols ) * rows;
		std::vector<unsigned char> shade( n, 0 );
		if ( cellSize <= 0.0 )
		{
			return shade;
		}
		const double az  = azimuth * kPi / 180.0;
		const double alt = altitude * kPi / 180.0;
		// towards the sun: east, north, up
		const double lx = std::sin( az ) * std::cos( alt );
		const double ly = std::cos( az ) * std::cos( alt );
		const double lz = std::sin( alt );
		for ( int y = 0; y < rows; ++y )
		{
			for ( int x = 0; x < cols; ++x )
			{
				const size_t i = static_cast<size_t>( y ) * cols + x;
				if ( heights[i] == nodata )
				{
					continue;
				}
				double nb[3][3];
				neighbours( heights, cols, rows, nodata, x, y, nb );
				double dzdx = 0.0;
				double dzdy = 0.0;
				gradient( nb, cellSize, dzdx, dzdy );
				const double nx = -zFactor * dzdx;
				const double ny = -zFactor * dzdy;
				const double len = std::sqrt( nx * nx + ny * ny + 1.0 );
				const double lit = ( nx * lx + ny * ly + lz ) / len;
				shade[i] = static_cast<unsigned char>( std::max( 1.0, std::min( 255.0, std::round( 254.0 * std::max( 0.0, lit ) ) + 1.0 ) ) );
			}
		}
		return shade;
	}

	int SlopeClass( float slope, const std::vector<double>& breaks )
	{
		if ( std::isnan( slope ) )
		{
			return -1;
		}
		int c = 0;
		while ( c < static_cast<int>( breaks.size() ) && slope >= breaks[static_cast<size_t>( c )] )
		{
			++c;
		}
		return c;
	}

	int AspectSector( float aspect, float slope, double flatSlope )
	{
		if ( std::isnan( aspect ) || aspect < 0.0f || std::isnan( slope ) || slope < flatSlope )
		{
			return 8;
		}
		return static_cast<int>( std::floor( ( aspect + 22.5 ) / 45.0 ) ) % 8;
	}

	Neighbourhood::Neighbourhood( double size, double minX, double minY, double minZ )
		: m_size( size > 0.0 ? size : 1.0 )
		, m_minX( minX )
		, m_minY( minY )
		, m_minZ( minZ )
	{
	}

	uint64_t Neighbourhood::key( long long ix, long long iy, long long iz ) const
	{
		const long long limit = ( 1LL << 21 ) - 1;
		ix = std::max( 0LL, std::min( limit, ix ) );
		iy = std::max( 0LL, std::min( limit, iy ) );
		iz = std::max( 0LL, std::min( limit, iz ) );
		return ( static_cast<uint64_t>( ix ) << 42 ) | ( static_cast<uint64_t>( iy ) << 21 ) | static_cast<uint64_t>( iz );
	}

	Neighbourhood::Cube Neighbourhood::cube( double x, double y, double z ) const
	{
		// one cube of margin below the minimum, so the block around a point never goes negative
		return { static_cast<long long>( std::floor( ( x - m_minX ) / m_size ) ) + 1,
		         static_cast<long long>( std::floor( ( y - m_minY ) / m_size ) ) + 1,
		         static_cast<long long>( std::floor( ( z - m_minZ ) / m_size ) ) + 1 };
	}

	void Neighbourhood::add( double x, double y, double z )
	{
		const Cube c = cube( x, y, z );
		++m_counts[key( c.x, c.y, c.z )];
	}

	size_t Neighbourhood::around( double x, double y, double z ) const
	{
		const Cube c = cube( x, y, z );
		size_t total = 0;
		for ( long long dz = -1; dz <= 1; ++dz )
		{
			for ( long long dy = -1; dy <= 1; ++dy )
			{
				for ( long long dx = -1; dx <= 1; ++dx )
				{
					const auto it = m_counts.find( key( c.x + dx, c.y + dy, c.z + dz ) );
					if ( it != m_counts.end() )
					{
						total += it->second;
					}
				}
			}
		}
		return total;
	}

	bool Neighbourhood::isolated( const Cube& c, size_t minNeighbours ) const
	{
		// The owner, 11 and 14 Nov 2026: "can you improve performance on leica". around() looked up all 27 cubes for
		// every point (400 million look-ups on 15 M points). The counts are never negative, so once the sum reaches
		// minNeighbours + 1 the cubes left cannot bring it under: the point's own cube first (in a scan it nearly always
		// holds enough on its own), the 26 others only while the sum is short. The same 27 cubes as around() (at the
		// far edge of the keys a neighbour is the edge cube counted again, as there), so the same answer.
		const size_t enough = minNeighbours + 1;
		size_t total = 0;
		const auto own = m_counts.find( key( c.x, c.y, c.z ) );
		if ( own != m_counts.end() )
		{
			total = own->second;
		}
		if ( total >= enough )
		{
			return false;
		}
		for ( long long dz = -1; dz <= 1; ++dz )
		{
			for ( long long dy = -1; dy <= 1; ++dy )
			{
				for ( long long dx = -1; dx <= 1; ++dx )
				{
					if ( dx == 0 && dy == 0 && dz == 0 )
					{
						continue;
					}
					const auto it = m_counts.find( key( c.x + dx, c.y + dy, c.z + dz ) );
					if ( it != m_counts.end() )
					{
						total += it->second;
						if ( total >= enough )
						{
							return false;
						}
					}
				}
			}
		}
		return true;
	}
}

namespace TerrainTools
{
	DeepPoints::DeepPoints( double unit, double minX, double minY, double maxX, double maxY )
		: m_cell( 2.0 * ( unit > 0.0 ? unit : 1.0 ) )
		, m_depth( 5.0 * ( unit > 0.0 ? unit : 1.0 ) )
		, m_minX( minX )
		, m_minY( minY )
	{
		m_cols = std::max( 1, static_cast<int>( ( maxX - minX ) / m_cell ) + 1 );
		m_rows = std::max( 1, static_cast<int>( ( maxY - minY ) / m_cell ) + 1 );
		m_lowest.assign( static_cast<size_t>( m_cols ) * m_rows, std::numeric_limits<float>::infinity() );
	}

	size_t DeepPoints::cellOf( double x, double y ) const
	{
		const int cx = std::max( 0, std::min( m_cols - 1, static_cast<int>( ( x - m_minX ) / m_cell ) ) );
		const int cy = std::max( 0, std::min( m_rows - 1, static_cast<int>( ( y - m_minY ) / m_cell ) ) );
		return static_cast<size_t>( cy ) * m_cols + cx;
	}

	void DeepPoints::add( double x, double y, double z )
	{
		float& low = m_lowest[cellOf( x, y )];
		if ( z < low ) low = static_cast<float>( z );
	}

	void DeepPoints::finish()
	{
		const int r = 5; // 11 x 11 columns of 2 m: 22 m across
		m_level.assign( m_lowest.size(), -std::numeric_limits<float>::infinity() );
		std::vector<float> around;
		around.reserve( ( 2 * r + 1 ) * ( 2 * r + 1 ) );
		for ( int y = 0; y < m_rows; ++y )
		{
			for ( int x = 0; x < m_cols; ++x )
			{
				around.clear();
				for ( int yy = std::max( 0, y - r ); yy <= std::min( m_rows - 1, y + r ); ++yy )
				{
					for ( int xx = std::max( 0, x - r ); xx <= std::min( m_cols - 1, x + r ); ++xx )
					{
						const float v = m_lowest[static_cast<size_t>( yy ) * m_cols + xx];
						if ( v < std::numeric_limits<float>::infinity() ) around.push_back( v );
					}
				}
				// the 16th lowest: a patch of reflections up to 15 columns (60 m2) cannot pull it down, and
				// ground seen in only a few columns (under a forest canopy, between towers) still sets it
				const size_t k = 15;
				if ( around.size() < 2 * ( k + 1 ) ) continue; // too little around to tell (the edge of the data)
				std::nth_element( around.begin(), around.begin() + static_cast<long>( k ), around.end() );
				m_level[static_cast<size_t>( y ) * m_cols + x] = around[k];
			}
		}
		std::vector<float>().swap( m_lowest );
	}

	bool DeepPoints::isDeep( double x, double y, double z ) const
	{
		if ( m_level.empty() ) return false;
		return z < m_level[cellOf( x, y )] - m_depth;
	}

	LowPoints::LowPoints( double cellSize, double minX, double minY, double maxX, double maxY, int maxGroup )
		: m_cellSize( cellSize > 0.0 ? cellSize : 1.0 )
		, m_minX( minX )
		, m_minY( minY )
		, m_maxGroup( std::max( 1, maxGroup ) )
		, m_keep( std::max( 1, maxGroup ) + 1 )
	{
		m_cols = std::max( 1, static_cast<int>( ( maxX - minX ) / m_cellSize ) + 1 );
		m_rows = std::max( 1, static_cast<int>( ( maxY - minY ) / m_cellSize ) + 1 );
		const size_t n = static_cast<size_t>( m_cols ) * m_rows;
		m_lowest.assign( n * static_cast<size_t>( m_keep ), std::numeric_limits<float>::infinity() );
		m_count.assign( n, 0 );
	}

	size_t LowPoints::cellOf( double x, double y, int& cx, int& cy ) const
	{
		cx = std::max( 0, std::min( m_cols - 1, static_cast<int>( ( x - m_minX ) / m_cellSize ) ) );
		cy = std::max( 0, std::min( m_rows - 1, static_cast<int>( ( y - m_minY ) / m_cellSize ) ) );
		return static_cast<size_t>( cy ) * m_cols + cx;
	}

	void LowPoints::add( double x, double y, double z )
	{
		int cx, cy;
		const size_t c = cellOf( x, y, cx, cy );
		++m_count[c];
		float* low = &m_lowest[c * static_cast<size_t>( m_keep )];
		const float v = static_cast<float>( z );
		if ( !( v < low[m_keep - 1] ) )
		{
			return;
		}
		int k = m_keep - 1;
		while ( k > 0 && low[k - 1] > v )
		{
			low[k] = low[k - 1];
			--k;
		}
		low[k] = v;
	}

	bool LowPoints::isLow( double x, double y, double z, double depth ) const
	{
		int cx, cy;
		cellOf( x, y, cx, cy );
		const float limit = static_cast<float>( z + depth );
		int    near  = 0; // points up to 'depth' above this one (itself included)
		size_t total = 0;
		for ( int dy = -1; dy <= 1; ++dy )
		{
			for ( int dx = -1; dx <= 1; ++dx )
			{
				const int nx = cx + dx;
				const int ny = cy + dy;
				if ( nx < 0 || ny < 0 || nx >= m_cols || ny >= m_rows )
				{
					continue;
				}
				const size_t c = static_cast<size_t>( ny ) * m_cols + nx;
				total += m_count[c];
				const float* low = &m_lowest[c * static_cast<size_t>( m_keep )];
				for ( int k = 0; k < m_keep && low[k] < limit; ++k )
				{
					if ( ++near > m_maxGroup )
					{
						return false;
					}
				}
			}
		}
		// something must stand above it for it to be "below the surface"
		return total >= static_cast<size_t>( near ) + 5;
	}
}

namespace PointClasses
{
	double ExcessGreen( const unsigned char* rgb )
	{
		const double r = rgb[0];
		const double g = rgb[1];
		const double b = rgb[2];
		return ( 2.0 * g - r - b ) / ( r + g + b + 1.0 );
	}

	// crown detection (update 46), tested on the Autzen city lidar (trees and buildings labelled),
	// Sample-Layout (street scan) and Kuching (drone photogrammetry):
	static const double kCubeCells    = 2.0;  //!< the shape cubes: at least twice the grid cell (sparse scans)
	static const double kMinCluster   = 10.0; //!< fewest crown cubes around a crown cube, for big cubes
	static const int    kGrowPasses   = 2;    //!< crowns grown into the scattered cubes touching them, twice
	static const int    kGrowPassesColour = 10; //!< in a colour scan: the grey rest of the tree (branches, the trunk, the shaded
	                                            //!< underside) joins by touch too, cube by cube away from the green, outside buildings
	static const double kGreyRoof     = 0.03; //!< excess green under which a colour is no leaf (roof edges)
	static const int    kColumnCubes  = 2;    //!< a point under / over 2+ crown cubes is part of the tree
	static const double kFlatSpread   = 0.04; //!< a cube this flat is a surface: its green is paint
	static const double kCanopyShare  = 0.35; //!< a "building" with this share of crown (at its top) is a canopy
	static const double kCanopyShareSquare = 0.55; //!< ... or this share, when its corners are square
	static const double kUnderTop     = 1.5;  //!< m: under a building's top, crown shapes are indoor clutter
	// in a colour scan (photogrammetry, coloured lidar) a crown is green as well as scattered: a rough roof, a tall
	// building's noisy top, cars and balconies are scattered too, but grey. Measured on a drone scan of Kuching: real
	// crown cubes have 50-100 % green points (median 88 %), the building cubes taken for trees 0-5 % (90th centile 50 %)
	static const double kCrownGreen   = 0.3;  //!< share of green points for a scattered cube to seed a crown
	static const double kCrownGreenish = 0.3; //!< share of at-least-a-little-green points for a cube to belong to a crown
	static const double kPlanterGreen  = 0.8; //!< share of green points for a cube on a building to be a planted bed
	static const size_t kPlanterCubes  = 4;   //!< fewest touching such cubes (half a metre each) for a planted bed

	Classifier::Classifier( const Params& params, double minX, double minY, double maxX, double maxY )
		: m_params( params )
		, m_originX( minX )
		, m_originY( minY )
	{
		if ( m_params.cellSize <= 0.0 )
		{
			m_params.cellSize = 0.5 * m_params.unit;
		}
		// the cubes the shape of the points is judged in: half a metre, or bigger on a sparse
		// (airborne) scan, so each 3 x 3 x 3 block still holds enough points to tell a crown from a roof
		m_cube = std::max( 0.5 * m_params.unit, kCubeCells * m_params.cellSize );
		m_cols = std::max( 1, static_cast<int>( ( maxX - minX ) / m_params.cellSize ) + 1 );
		m_rows = std::max( 1, static_cast<int>( ( maxY - minY ) / m_params.cellSize ) + 1 );
		const size_t n = static_cast<size_t>( m_cols ) * m_rows;
		m_topZ.assign( n, kNaN );
		m_topAbove.assign( n, kNaN );
		m_groundSeen.assign( n, 0 );
		if ( m_params.useColour )
		{
			m_rgbSum.assign( n * 3, 0.0f );
			m_rgbCount.assign( n, 0 );
		}
	}

	size_t Classifier::cellOf( double x, double y ) const
	{
		const int cx = std::max( 0, std::min( m_cols - 1, static_cast<int>( ( x - m_originX ) / m_params.cellSize ) ) );
		const int cy = std::max( 0, std::min( m_rows - 1, static_cast<int>( ( y - m_originY ) / m_params.cellSize ) ) );
		return static_cast<size_t>( cy ) * m_cols + cx;
	}

	void Classifier::add( double x, double y, double z, double above, const unsigned char* rgb )
	{
		addTo( m_haveColour, x, y, z, above, rgb );
	}

	void Classifier::addBands( unsigned n )
	{
		m_addBands.clear();
		m_addBands.resize( std::max( 1u, n ) );
	}

	unsigned Classifier::cellRow( double y ) const
	{
		// (as cellOf finds the cell's row)
		return static_cast<unsigned>( cellOf( m_originX, y ) / static_cast<size_t>( m_cols ) );
	}

	void Classifier::add( double x, double y, double z, double above, const unsigned char* rgb, unsigned band )
	{
		addTo( m_addBands[band].colour, x, y, z, above, rgb );
	}

	void Classifier::addTo( bool& haveColour, double x, double y, double z, double above, const unsigned char* rgb )
	{
		if ( std::isnan( above ) )
		{
			return;
		}
		const size_t c = cellOf( x, y );
		const double unit = m_params.unit;
		if ( above < 0.5 * unit )
		{
			m_groundSeen[c] = 1;
		}
		if ( above < m_params.buildingMinHeight * unit )
		{
			return;
		}
		// the top of the cell, and the colour of the points in its top half metre (a new top
		// more than half a metre higher starts the colour again)
		const float top = m_topZ[c];
		if ( std::isnan( top ) || z > top )
		{
			if ( !m_rgbCount.empty() && ( std::isnan( top ) || z > top + 0.5 * unit ) )
			{
				m_rgbSum[3 * c] = m_rgbSum[3 * c + 1] = m_rgbSum[3 * c + 2] = 0.0f;
				m_rgbCount[c] = 0;
			}
			m_topZ[c]     = static_cast<float>( z );
			m_topAbove[c] = static_cast<float>( above );
		}
		if ( rgb && !m_rgbCount.empty() && z >= m_topZ[c] - 0.5 * unit )
		{
			m_rgbSum[3 * c]     += rgb[0];
			m_rgbSum[3 * c + 1] += rgb[1];
			m_rgbSum[3 * c + 2] += rgb[2];
			++m_rgbCount[c];
			if ( !haveColour ) haveColour = true;
		}
	}

	size_t Classifier::finish()
	{
		// (a first pass made in bands: whether any band had colours)
		for ( const AddBand& band : m_addBands ) m_haveColour = m_haveColour || band.colour;
		std::vector<AddBand>().swap( m_addBands );
		const size_t n = m_topZ.size();
		const double cs = m_params.cellSize;

		// roofs are flat or evenly sloped, tree canopy is rough and green
		std::vector<float> green;
		if ( m_haveColour )
		{
			green.assign( n, kNaN );
			for ( size_t c = 0; c < n; ++c )
			{
				if ( m_rgbCount[c] > 0 )
				{
					const float r = m_rgbSum[3 * c], g = m_rgbSum[3 * c + 1], b = m_rgbSum[3 * c + 2];
					green[c] = ( 2.0f * g - r - b ) / ( r + g + b + 1.0f );
				}
			}
		}
		const std::vector<float> rough = BuildingOutlines::Roughness( m_topZ, m_cols, m_rows, cs );
		size_t roughCells = 0;
		size_t greenCells = 0;
		const std::vector<unsigned char> occupancy = BuildingOutlines::Classify( m_topZ, rough, green,
		                                                                         m_params.maxRoughness * m_params.unit,
		                                                                         m_params.greenLimit, roughCells, greenCells );

		// the buildings, as the building outline tool finds them
		BuildingOutlines::Params p;
		p.cellSize       = cs;
		p.closeCells     = std::max( 1, static_cast<int>( std::ceil( 0.5 * m_params.unit / ( 2.0 * cs ) - 1e-9 ) ) );
		p.openCells      = 1;
		p.minArea        = m_params.minBuildingArea * m_params.unit * m_params.unit;
		p.holeArea       = 25.0 * m_params.unit * m_params.unit;
		p.splitByHeight  = true;
		p.heightStep     = 2.5 * m_params.unit;
		p.square         = true;
		p.edges          = 0;
		p.squareShare    = 0.8;
		p.smoothing      = 2;
		p.rightAngles    = true;
		p.unit           = m_params.unit;
		p.unseenFillArea = m_params.fillInsides * m_params.unit * m_params.unit;
		BuildingOutlines::Stats stats;
		m_buildings = BuildingOutlines::Extract( occupancy, m_topZ, m_cols, m_rows, m_originX, m_originY, p, m_labels, stats, m_groundSeen );

		// building cells: the labels of the shapes that are buildings (square corners all round)
		int maxLabel = 0;
		for ( const BuildingOutlines::Building& b : m_buildings )
		{
			maxLabel = std::max( maxLabel, b.label );
		}
		std::vector<unsigned char> isBuilding( static_cast<size_t>( maxLabel ) + 1, 0 );
		// for classifying points, a large flat roof is a building even when its outline cannot be
		// squared (partly scanned, odd shapes): it only has to be broad, not a strip along a wall or fence
		const double u = m_params.unit;
		const double broadArea = std::max( m_params.minBuildingArea, 50.0 ) * u * u;
		size_t count = 0;
		for ( const BuildingOutlines::Building& b : m_buildings )
		{
			if ( b.label <= 0 )
			{
				continue;
			}
			const double width = b.perimeter > 0.0 ? 2.0 * b.area / b.perimeter : 0.0; // a strip's width
			if ( b.rightAngled || ( b.area >= broadArea && width >= 4.0 * u ) )
			{
				isBuilding[static_cast<size_t>( b.label )] = 1;
				++count;
			}
		}
		// thin parts joined to a building (its walls, a canopy along it) belong to it
		if ( count > 0 )
		{
			std::vector<unsigned char> touches( isBuilding.size(), 0 );
			for ( int y = 0; y < m_rows; ++y )
			{
				for ( int x = 0; x < m_cols; ++x )
				{
					const int l = m_labels[static_cast<size_t>( y ) * m_cols + x];
					if ( l <= 0 || l > maxLabel || isBuilding[static_cast<size_t>( l )] )
					{
						continue;
					}
					for ( int dy = -1; dy <= 1 && !touches[static_cast<size_t>( l )]; ++dy )
					{
						for ( int dx = -1; dx <= 1; ++dx )
						{
							const int nx = x + dx;
							const int ny = y + dy;
							if ( nx < 0 || ny < 0 || nx >= m_cols || ny >= m_rows )
							{
								continue;
							}
							const int k = m_labels[static_cast<size_t>( ny ) * m_cols + nx];
							if ( k > 0 && k <= maxLabel && k != l && isBuilding[static_cast<size_t>( k )] )
							{
								touches[static_cast<size_t>( l )] = 1;
								break;
							}
						}
					}
				}
			}
			for ( size_t l = 1; l < touches.size(); ++l )
			{
				if ( touches[l] )
				{
					isBuilding[l] = 1;
					++count;
				}
			}
		}
		// roof cells, and the cells beside them: a building's outline also takes in the trees in its
		// corners and courtyards, and their points are not building points
		std::vector<unsigned char> nearRoof( n, 0 );
		for ( int y = 0; y < m_rows; ++y )
		{
			for ( int x = 0; x < m_cols; ++x )
			{
				if ( !occupancy[static_cast<size_t>( y ) * m_cols + x] )
				{
					continue;
				}
				for ( int dy = -1; dy <= 1; ++dy )
				{
					for ( int dx = -1; dx <= 1; ++dx )
					{
						const int nx = x + dx;
						const int ny = y + dy;
						if ( nx >= 0 && ny >= 0 && nx < m_cols && ny < m_rows )
						{
							nearRoof[static_cast<size_t>( ny ) * m_cols + nx] = 1;
						}
					}
				}
			}
		}
		m_roof = occupancy;
		std::vector<unsigned char> core( n, 0 );
		m_buildingCells = 0;
		for ( size_t c = 0; c < n && c < m_labels.size(); ++c )
		{
			const int l = m_labels[c];
			if ( l > 0 && l <= maxLabel && isBuilding[static_cast<size_t>( l )] && ( nearRoof[c] || std::isnan( m_topZ[c] ) ) )
			{
				core[c] = 1;
				++m_buildingCells;
			}
		}
		// one cell of margin: wall points and eaves just outside the roof cells
		m_building = core;
		for ( int y = 0; y < m_rows; ++y )
		{
			for ( int x = 0; x < m_cols; ++x )
			{
				if ( !core[static_cast<size_t>( y ) * m_cols + x] )
				{
					continue;
				}
				for ( int dy = -1; dy <= 1; ++dy )
				{
					for ( int dx = -1; dx <= 1; ++dx )
					{
						const int nx = x + dx;
						const int ny = y + dy;
						if ( nx >= 0 && ny >= 0 && nx < m_cols && ny < m_rows )
						{
							m_building[static_cast<size_t>( ny ) * m_cols + nx] = 1;
						}
					}
				}
			}
		}
		m_core.swap( core );
		// the grids used on the way are no longer needed
		std::vector<float>().swap( m_rgbSum );
		std::vector<int>().swap( m_rgbCount );
		return count;
	}

	size_t Classifier::takeLowRoofs( const Classifier& low )
	{
		const size_t n = m_core.size();
		if ( low.m_cols != m_cols || low.m_rows != m_rows || low.m_core.size() != n || m_labels.size() != n || low.m_labels.size() != n
		     || m_building.size() != n || m_topZ.size() != n || low.m_topZ.size() != n )
		{
			return 0;
		}
		// the low buildings that are not buildings here, each as a shape of its own (the canopy test of the shape pass
		// judges it by its label: a smooth crown at 2 m is no roof)
		int maxLabel = 0;
		for ( int l : m_labels ) maxLabel = std::max( maxLabel, l );
		if ( m_roof.size() != n ) m_roof.assign( n, 0 );
		std::vector<unsigned char> added( n, 0 );
		std::unordered_map<int, int> labelOf;
		for ( size_t c = 0; c < n; ++c )
		{
			if ( !low.m_core[c] || m_core[c] || low.m_labels[c] <= 0 ) continue;
			auto it = labelOf.find( low.m_labels[c] );
			if ( it == labelOf.end() ) it = labelOf.emplace( low.m_labels[c], maxLabel + 1 + static_cast<int>( labelOf.size() ) ).first;
			m_core[c]   = 1;
			m_labels[c] = it->second;
			if ( std::isnan( m_topZ[c] ) ) m_topZ[c] = low.m_topZ[c];
			if ( low.m_roof.size() == n && low.m_roof[c] ) m_roof[c] = 1;
			added[c] = 1;
			++m_buildingCells;
		}
		// their one-cell margin; and which of them stand apart (a canopy or annex against a building is part of it, not
		// one more building)
		std::unordered_map<int, bool> joined;
		for ( int y = 0; y < m_rows; ++y )
		{
			for ( int x = 0; x < m_cols; ++x )
			{
				const size_t c = static_cast<size_t>( y ) * m_cols + x;
				if ( !added[c] ) continue;
				bool& touches = joined[m_labels[c]];
				for ( int dy = -1; dy <= 1; ++dy )
				{
					for ( int dx = -1; dx <= 1; ++dx )
					{
						const int nx = x + dx;
						const int ny = y + dy;
						if ( nx < 0 || ny < 0 || nx >= m_cols || ny >= m_rows ) continue;
						const size_t k = static_cast<size_t>( ny ) * m_cols + nx;
						m_building[k] = 1;
						if ( m_core[k] && !added[k] ) touches = true;
					}
				}
			}
		}
		size_t apart = 0;
		for ( const auto& entry : joined ) apart += entry.second ? 0 : 1;
		return apart;
	}

	bool Classifier::leafy( double x, double y, double z ) const
	{
		if ( m_leafy.empty() ) return false;
		long long ix, iy, iz;
		return m_leafy.count( cubeKey( x, y, z, ix, iy, iz ) ) > 0;
	}

	double Classifier::buildingArea() const
	{
		const double metres = m_params.cellSize / m_params.unit;
		return static_cast<double>( m_buildingCells ) * metres * metres;
	}

	uint64_t Classifier::cubeKey( double x, double y, double z, long long& ix, long long& iy, long long& iz ) const
	{
		const long long offset = 1LL << 20; // Z can be negative
		ix = static_cast<long long>( std::floor( ( x - m_originX ) / m_cube ) ) + 4;
		iy = static_cast<long long>( std::floor( ( y - m_originY ) / m_cube ) ) + 4;
		iz = static_cast<long long>( std::floor( z / m_cube ) ) + offset;
		const long long limit = ( 1LL << 21 ) - 1;
		ix = std::max( 0LL, std::min( limit, ix ) );
		iy = std::max( 0LL, std::min( limit, iy ) );
		iz = std::max( 0LL, std::min( limit, iz ) );
		return ( static_cast<uint64_t>( ix ) << 42 ) | ( static_cast<uint64_t>( iy ) << 21 ) | static_cast<uint64_t>( iz );
	}

	uint64_t Classifier::metreKey( double x, double y, double z ) const
	{
		long long ix, iy, iz;
		cubeKey( x, y, z, ix, iy, iz ); // 0.5 m cubes, two of them to the metre
		const uint64_t mask = ( 1ULL << 21 ) - 1;
		return ( ( static_cast<uint64_t>( ix >> 1 ) & mask ) << 42 ) | ( ( static_cast<uint64_t>( iy >> 1 ) & mask ) << 21 ) | ( static_cast<uint64_t>( iz >> 1 ) & mask );
	}

	void Classifier::addReturn( double x, double y, double z, double above, bool notLast )
	{
		addReturnTo( m_returns, x, y, z, above, notLast );
	}

	void Classifier::addReturn( double x, double y, double z, double above, bool notLast, unsigned band )
	{
		addReturnTo( m_bands[band].returns, x, y, z, above, notLast );
	}

	void Classifier::addReturnTo( std::unordered_map<uint64_t, std::pair<unsigned, unsigned>>& returns, double x, double y, double z,
	                              double above, bool notLast ) const
	{
		if ( std::isnan( above ) || above <= m_params.groundThreshold * m_params.unit ) return;
		std::pair<unsigned, unsigned>& r = returns[metreKey( x, y, z )];
		++r.first;
		if ( notLast ) ++r.second;
	}

	void Classifier::shapeBands( unsigned n )
	{
		m_bands.clear();
		m_bands.resize( std::max( 1u, n ) );
	}

	unsigned Classifier::shapeRow( double y ) const
	{
		// (as cubeKey finds the cube's row; two cube rows to a metre row, as metreKey)
		long long ix, iy, iz;
		cubeKey( m_originX, y, 0.0, ix, iy, iz );
		return static_cast<unsigned>( iy >> 1 );
	}

	bool Classifier::multiReturn( double x, double y, double z ) const
	{
		if ( m_returns.empty() ) return false;
		const auto it = m_returns.find( metreKey( x, y, z ) );
		return it != m_returns.end() && it->second.first >= 3 && 2 * it->second.second >= it->second.first;
	}

	size_t Classifier::multiReturnCubes() const
	{
		size_t n = 0;
		for ( const auto& r : m_returns ) if ( r.second.first >= 3 && 2 * r.second.second >= r.second.first ) ++n;
		return n;
	}

	void Classifier::addShape( double x, double y, double z, double above, const unsigned char* rgb )
	{
		addShapeTo( m_moments, m_colourShapes, x, y, z, above, rgb );
	}

	void Classifier::addShape( double x, double y, double z, double above, const unsigned char* rgb, unsigned band )
	{
		ShapeBand& b = m_bands[band];
		addShapeTo( b.moments, b.colour, x, y, z, above, rgb );
	}

	void Classifier::addShapeTo( std::unordered_map<uint64_t, Moments>& moments, bool& colour, double x, double y, double z, double above,
	                             const unsigned char* rgb ) const
	{
		if ( std::isnan( above ) || above <= m_params.groundThreshold * m_params.unit )
		{
			return;
		}
		// only where it can change the answer: in building cells, or everywhere when other
		// objects are to be told from vegetation
		if ( !m_params.othersUnclassified && ( m_building.empty() || !m_building[cellOf( x, y )] ) )
		{
			return;
		}
		long long ix, iy, iz;
		const uint64_t k = cubeKey( x, y, z, ix, iy, iz );
		// relative to the cube's centre, so floats keep their precision
		const double cx = x - ( m_originX + ( ix - 4 + 0.5 ) * m_cube );
		const double cy = y - ( m_originY + ( iy - 4 + 0.5 ) * m_cube );
		const double cz = z - ( ( iz - ( 1LL << 20 ) + 0.5 ) * m_cube );
		Moments& m = moments[k];
		m.n   += 1.0f;
		m.sx  += static_cast<float>( cx );
		m.sy  += static_cast<float>( cy );
		m.sz  += static_cast<float>( cz );
		m.sxx += static_cast<float>( cx * cx );
		m.sxy += static_cast<float>( cx * cy );
		m.sxz += static_cast<float>( cx * cz );
		m.syy += static_cast<float>( cy * cy );
		m.syz += static_cast<float>( cy * cz );
		m.szz += static_cast<float>( cz * cz );
		m.above = std::min( m.above, static_cast<float>( above ) );
		if ( rgb && m_params.useColour )
		{
			// leaves are green; in shade still a little green (G at least R). A scan with colours wants its crowns green
			if ( !colour ) colour = true;
			const double eg = ExcessGreen( rgb );
			if ( eg > m_params.greenLimit && rgb[1] > rgb[0] ) m.g += 1.0f;
			if ( eg > kGreyRoof && rgb[1] >= rgb[0] ) m.gi += 1.0f;
		}
	}

	namespace
	{
		//! Eigenvalues of a symmetric 3 x 3 matrix, largest first
		void eigenvalues( double a00, double a01, double a02, double a11, double a12, double a22,
		                  double& l1, double& l2, double& l3 )
		{
			const double p1 = a01 * a01 + a02 * a02 + a12 * a12;
			if ( p1 < 1e-30 )
			{
				double d[3] = { a00, a11, a22 };
				std::sort( d, d + 3 );
				l1 = d[2]; l2 = d[1]; l3 = d[0];
				return;
			}
			const double q  = ( a00 + a11 + a22 ) / 3.0;
			const double p2 = ( a00 - q ) * ( a00 - q ) + ( a11 - q ) * ( a11 - q ) + ( a22 - q ) * ( a22 - q ) + 2.0 * p1;
			const double p  = std::sqrt( p2 / 6.0 );
			const double b00 = ( a00 - q ) / p, b11 = ( a11 - q ) / p, b22 = ( a22 - q ) / p;
			const double b01 = a01 / p, b02 = a02 / p, b12 = a12 / p;
			double r = ( b00 * ( b11 * b22 - b12 * b12 ) - b01 * ( b01 * b22 - b12 * b02 ) + b02 * ( b01 * b12 - b11 * b02 ) ) / 2.0;
			r = std::max( -1.0, std::min( 1.0, r ) );
			const double phi = std::acos( r ) / 3.0;
			l1 = q + 2.0 * p * std::cos( phi );
			l3 = q + 2.0 * p * std::cos( phi + 2.0 * kPi / 3.0 );
			l2 = 3.0 * q - l1 - l3;
		}
	}

	namespace
	{
		//! runs f(begin, end, part) over [0, n) in as many parts as the machine has cores (one when n is small); an exception
		//! in a part (out of memory) is thrown again here once every part has ended (thrown in a thread, it ended the program)
		template <typename F> void parallelParts( size_t n, unsigned& parts, F f )
		{
			parts = std::max( 1u, std::min( 16u, std::thread::hardware_concurrency() ) );
			if ( n < 20000 ) parts = 1;
			std::vector<std::thread> threads;
			std::vector<std::exception_ptr> failed( parts );
			const size_t chunk = ( n + parts - 1 ) / parts;
			for ( unsigned t = 0; t < parts; ++t )
			{
				const size_t a = t * chunk, b = std::min( n, a + chunk );
				if ( a >= b ) break;
				auto run = [&f, &failed, a, b, t]()
				{
					try
					{
						f( a, b, t );
					}
					catch ( ... )
					{
						failed[t] = std::current_exception();
					}
				};
				if ( t + 1 < parts && b < n )
				{
					try
					{
						threads.emplace_back( run );
						continue;
					}
					catch ( ... ) // (no thread to be had: this part here, in turn)
					{
					}
				}
				run();
			}
			for ( std::thread& th : threads ) th.join();
			for ( const std::exception_ptr& e : failed )
				if ( e ) std::rethrow_exception( e );
		}
	}

	size_t Classifier::finishShape()
	{
		m_leafy.clear();
		m_flat.clear();
		m_shrub.clear();
		// a second pass made in bands (on several threads): the bands' cubes put together - each cube is in one band only, its
		// sums made from its points in their order
		for ( ShapeBand& band : m_bands )
		{
			m_moments.merge( band.moments );
			m_returns.merge( band.returns );
			m_colourShapes = m_colourShapes || band.colour;
		}
		std::vector<ShapeBand>().swap( m_bands );
		if ( m_moments.empty() )
		{
			return 0;
		}
		const long long mask = ( 1LL << 21 ) - 1;
		auto keyOf = []( long long ix, long long iy, long long iz )
		{
			return ( static_cast<uint64_t>( ix ) << 42 ) | ( static_cast<uint64_t>( iy ) << 21 ) | static_cast<uint64_t>( iz );
		};
		// scattered cubes: the points in the 3 x 3 x 3 block around them do not lie on a surface
		// or a line (smallest spread over largest, "sphericity", above 0.1)
		std::unordered_map<uint64_t, unsigned char> scattered;
		scattered.reserve( m_moments.size() );
		m_scatteredDbg.clear();
		// (the cubes in parts, one per core: each part reads the moments and notes its scattered and flat cubes)
		std::vector<uint64_t> momentKeys;
		momentKeys.reserve( m_moments.size() );
		for ( const auto& entry : m_moments ) momentKeys.push_back( entry.first );
		std::vector<std::vector<std::pair<uint64_t, unsigned char>>> found( 16 );
		unsigned parts = 1;
		parallelParts( momentKeys.size(), parts, [&]( size_t a, size_t b, unsigned part )
		{
		std::vector<std::pair<uint64_t, unsigned char>>& mine = found[part];
		for ( size_t q = a; q < b; ++q )
		{
			const std::pair<const uint64_t, Moments> entry( momentKeys[q], Moments() );
			const long long ix = static_cast<long long>( entry.first >> 42 ) & mask;
			const long long iy = static_cast<long long>( entry.first >> 21 ) & mask;
			const long long iz = static_cast<long long>( entry.first ) & mask;
			double n = 0, sx = 0, sy = 0, sz = 0, sxx = 0, sxy = 0, sxz = 0, syy = 0, syz = 0, szz = 0;
			for ( long long dz = -1; dz <= 1; ++dz )
			{
				for ( long long dy = -1; dy <= 1; ++dy )
				{
					for ( long long dx = -1; dx <= 1; ++dx )
					{
						const auto it = m_moments.find( keyOf( ix + dx, iy + dy, iz + dz ) );
						if ( it == m_moments.end() )
						{
							continue;
						}
						const Moments& a = it->second;
						// moments about this cube's centre: shift by the offset between the centres
						const double ox = dx * m_cube, oy = dy * m_cube, oz = dz * m_cube;
						n   += a.n;
						sx  += a.sx + a.n * ox;
						sy  += a.sy + a.n * oy;
						sz  += a.sz + a.n * oz;
						sxx += a.sxx + 2.0 * ox * a.sx + a.n * ox * ox;
						syy += a.syy + 2.0 * oy * a.sy + a.n * oy * oy;
						szz += a.szz + 2.0 * oz * a.sz + a.n * oz * oz;
						sxy += a.sxy + oy * a.sx + ox * a.sy + a.n * ox * oy;
						sxz += a.sxz + oz * a.sx + ox * a.sz + a.n * ox * oz;
						syz += a.syz + oz * a.sy + oy * a.sz + a.n * oy * oz;
					}
				}
			}
			if ( n < 5.0 )
			{
				continue;
			}
			const double mx = sx / n, my = sy / n, mz = sz / n;
			double l1 = 0, l2 = 0, l3 = 0;
			eigenvalues( sxx / n - mx * mx, sxy / n - mx * my, sxz / n - mx * mz,
			             syy / n - my * my, syz / n - my * mz, szz / n - mz * mz, l1, l2, l3 );
			if ( l1 > 1e-12 && std::max( 0.0, l3 ) / l1 > 0.1 )
			{
				mine.push_back( { entry.first, 1 } );
			}
			// a flat surface (a wall, a roof, a painted sign): its colour says nothing about trees
			else if ( kFlatSpread > 0.0 && l1 > 1e-12 && n >= 10.0 && std::max( 0.0, l3 ) / l1 < kFlatSpread && ( l2 - l3 ) / l1 > 0.3 )
			{
				mine.push_back( { entry.first, 2 } );
			}
		}
		} );
		for ( const auto& part : found )
			for ( const auto& kv : part )
			{
				if ( kv.second == 1 ) scattered[kv.first] = 1;
				else m_flat[kv.first] = 1;
			}
		std::vector<std::vector<std::pair<uint64_t, unsigned char>>>().swap( found );
		// (shellGuard, on trial) the low cubes in a thin smooth shell - a car's panels, a box, a low wall - whatever their colour: their own
		// points lie within about 2.5 cm of a plane (the smallest spread of 10 points or more), and half of the points of the 3 x 3 x 3 block
		// round a cube under 3 m are in such cubes (a car's edges and corners go with its panels); they seed no crown and no shrub, and
		// their green points are no leaves (outside buildings, in classify)
		m_shell.clear();
		if ( m_params.shellGuard )
		{
			std::unordered_map<uint64_t, unsigned char> smooth;
			const double thin = 0.025 * m_params.unit;
			for ( const auto& entry : m_moments )
			{
				const Moments& a = entry.second;
				if ( a.n < 10.0f ) continue;
				const double n = a.n, mx = a.sx / n, my = a.sy / n, mz = a.sz / n;
				double l1 = 0, l2 = 0, l3 = 0;
				eigenvalues( a.sxx / n - mx * mx, a.sxy / n - mx * my, a.sxz / n - mx * mz, a.syy / n - my * my, a.syz / n - my * mz, a.szz / n - mz * mz, l1, l2, l3 );
				if ( l1 > 1e-12 && std::max( 0.0, l3 ) < thin * thin ) smooth[entry.first] = 1;
			}
			for ( const auto& entry : m_moments )
			{
				if ( entry.second.above > 3.0f * static_cast<float>( m_params.unit ) ) continue;
				const long long ix = static_cast<long long>( entry.first >> 42 ) & mask;
				const long long iy = static_cast<long long>( entry.first >> 21 ) & mask;
				const long long iz = static_cast<long long>( entry.first ) & mask;
				double all = 0.0, onShell = 0.0;
				for ( long long dz = -1; dz <= 1; ++dz )
					for ( long long dy = -1; dy <= 1; ++dy )
						for ( long long dx = -1; dx <= 1; ++dx )
						{
							const uint64_t k = keyOf( ix + dx, iy + dy, iz + dz );
							const auto it = m_moments.find( k );
							if ( it == m_moments.end() ) continue;
							all += it->second.n;
							if ( smooth.count( k ) ) onShell += it->second.n;
						}
				if ( all >= 20.0 && onShell * 2.0 >= all ) m_shell[entry.first] = 1;
			}
			for ( const auto& entry : m_shell ) scattered.erase( entry.first );
		}
		std::vector<uint64_t>().swap( momentKeys );
		// in a colour scan, which scattered cubes are green (a crown seed) and at least a little green (part of a crown)
		std::unordered_map<uint64_t, unsigned char> crownColour; // 2 = green, 1 = a little green, absent = grey
		if ( m_colourShapes )
		{
			crownColour.reserve( scattered.size() );
			for ( const auto& entry : scattered )
			{
				const auto it = m_moments.find( entry.first );
				if ( it == m_moments.end() || it->second.n < 1.0f ) continue;
				const Moments& m = it->second;
				if ( m.g >= kCrownGreen * m.n ) crownColour[entry.first] = 2;
				else if ( m.gi >= kCrownGreenish * m.n ) crownColour[entry.first] = 1;
			}
		}
		auto greenEnough = [&]( uint64_t key, unsigned char need ) -> bool
		{
			if ( !m_colourShapes ) return true;
			const auto it = crownColour.find( key );
			return it != crownColour.end() && it->second >= need;
		};
		// vegetation: scattered cubes in a cluster of them (a crown), not a band of them along a
		// roof edge, a parapet or a wall corner - at least 30 in the 5 x 5 x 5 block around, and
		// spread in every direction seen from above (a band along an edge runs one way). In a colour
		// scan the seed is green and the cluster counts the cubes that are at least a little green
		std::vector<uint64_t> scatteredKeys;
		scatteredKeys.reserve( scattered.size() );
		for ( const auto& entry : scattered ) scatteredKeys.push_back( entry.first );
		std::vector<std::vector<uint64_t>> leafyParts( 16 );
		parallelParts( scatteredKeys.size(), parts, [&]( size_t a, size_t b, unsigned part )
		{
		for ( size_t q = a; q < b; ++q )
		{
			const std::pair<const uint64_t, unsigned char> entry( scatteredKeys[q], 1 );
			if ( !greenEnough( entry.first, 2 ) ) continue;
			const long long ix = static_cast<long long>( entry.first >> 42 ) & mask;
			const long long iy = static_cast<long long>( entry.first >> 21 ) & mask;
			const long long iz = static_cast<long long>( entry.first ) & mask;
			double count = 0, sx = 0, sy = 0, sxx = 0, syy = 0, sxy = 0;
			for ( long long dz = -2; dz <= 2; ++dz )
			{
				for ( long long dy = -2; dy <= 2; ++dy )
				{
					for ( long long dx = -2; dx <= 2; ++dx )
					{
						const uint64_t nk = keyOf( ix + dx, iy + dy, iz + dz );
						if ( scattered.count( nk ) && greenEnough( nk, 1 ) )
						{
							count += 1.0;
							sx  += static_cast<double>( dx );
							sy  += static_cast<double>( dy );
							sxx += static_cast<double>( dx * dx );
							syy += static_cast<double>( dy * dy );
							sxy += static_cast<double>( dx * dy );
						}
					}
				}
			}
			// (30 of the 125 half-metre cubes around; fewer for bigger cubes, as a crown holds fewer of them)
			const double halfCube = 0.5 * m_params.unit / m_cube;
			if ( count < std::max( kMinCluster, 30.0 * halfCube * halfCube ) )
			{
				continue;
			}
			const double mx = sx / count, my = sy / count;
			const double cxx = sxx / count - mx * mx, cyy = syy / count - my * my, cxy = sxy / count - mx * my;
			const double half = 0.5 * ( cxx + cyy );
			const double disc = std::sqrt( std::max( 0.0, half * half - ( cxx * cyy - cxy * cxy ) ) );
			const double widest = half + disc, narrowest = half - disc;
			if ( widest > 1e-9 && narrowest / widest >= 0.5 )
			{
				leafyParts[part].push_back( entry.first );
			}
		}
		} );
		for ( const auto& part : leafyParts )
			for ( uint64_t k : part ) m_leafy[k] = 1;
		std::vector<std::vector<uint64_t>>().swap( leafyParts );
		// the rest of each crown: scattered cubes touching a leafy one. In a colour scan the green decides where a crown
		// starts, not where it ends: a tree's branches, trunk and shaded underside are grey and scattered, and join by
		// touch, pass after pass, as long as they stand outside the building cells (a rough roof edge or a balcony next
		// to a tree does not - and a green cube joins anywhere)
		auto inBuildingCell = [&]( uint64_t key ) -> bool
		{
			if ( m_building.empty() ) return false;
			const long long ix = static_cast<long long>( key >> 42 ) & mask;
			const long long iy = static_cast<long long>( key >> 21 ) & mask;
			const size_t cell = cellOf( m_originX + ( ix - 4 + 0.5 ) * m_cube, m_originY + ( iy - 4 + 0.5 ) * m_cube );
			return cell < m_building.size() && m_building[cell];
		};
		// planted beds on buildings (hedges and shrubs in planters on a podium or a roof garden, 28 Oct 2026): in a colour
		// scan, scattered cubes on building cells that are almost all leaf-green (80 % of their points and more - the greenish
		// sheen of a drone scan on walls and parapets is 0-5 %, at most half), four or more of them touching. A green
		// point in one is vegetation, though its cube is neither crown-shaped nor stacked 1.5 m high
		m_planter.clear();
		if ( m_colourShapes && !m_building.empty() )
		{
			std::unordered_map<uint64_t, unsigned char> veryGreen;
			for ( const auto& entry : scattered )
			{
				const auto it = m_moments.find( entry.first );
				if ( it == m_moments.end() || it->second.n < 8.0f || it->second.g < kPlanterGreen * it->second.n ) continue;
				// (a plant stands up: its points spread 10 cm and more in height - moss or a green strip on a roof lies flat,
				// the DUN's olive gutter within 10 cm)
				const Moments& mo = it->second;
				const double   mz = mo.sz / mo.n, vz = mo.szz / mo.n - mz * mz;
				if ( vz < 0.01 * m_params.unit * m_params.unit ) continue;
				if ( inBuildingCell( entry.first ) ) veryGreen[entry.first] = 1;
			}
			std::unordered_map<uint64_t, unsigned char> seen;
			for ( const auto& entry : veryGreen )
			{
				if ( seen.count( entry.first ) ) continue;
				std::vector<uint64_t> group{ entry.first }, stack{ entry.first };
				seen[entry.first] = 1;
				while ( !stack.empty() )
				{
					const uint64_t key = stack.back();
					stack.pop_back();
					const long long ix = static_cast<long long>( key >> 42 ) & mask, iy = static_cast<long long>( key >> 21 ) & mask, iz = static_cast<long long>( key ) & mask;
					for ( int dx = -1; dx <= 1; ++dx )
						for ( int dy = -1; dy <= 1; ++dy )
							for ( int dz = -1; dz <= 1; ++dz )
							{
								const uint64_t nk = keyOf( ix + dx, iy + dy, iz + dz );
								if ( !veryGreen.count( nk ) || seen.count( nk ) ) continue;
								seen[nk] = 1;
								group.push_back( nk );
								stack.push_back( nk );
							}
				}
				if ( group.size() >= kPlanterCubes )
					for ( uint64_t k : group ) m_planter[k] = 1;
			}
		}
		const int growPasses = m_colourShapes ? kGrowPassesColour : kGrowPasses;
		// (each pass looks at the scattered cubes in parts, one per core: each part reads the crowns as they stood when the pass
		// began and notes the cubes touching them, which join after the pass - the owner, 14 Nov 2026: "can you improve
		// performance on leica")
		std::vector<std::vector<uint64_t>> grownParts( 16 );
		for ( int pass = 0; pass < growPasses; ++pass )
		{
			for ( auto& part : grownParts ) part.clear();
			parallelParts( scatteredKeys.size(), parts, [&]( size_t a, size_t b, unsigned part )
			{
			for ( size_t q = a; q < b; ++q )
			{
				const uint64_t key = scatteredKeys[q];
				if ( m_leafy.count( key ) )
				{
					continue;
				}
				if ( m_colourShapes && !greenEnough( key, 1 ) && ( pass >= kGrowPassesColour || inBuildingCell( key ) ) )
				{
					continue;
				}
				const long long ix = static_cast<long long>( key >> 42 ) & mask;
				const long long iy = static_cast<long long>( key >> 21 ) & mask;
				const long long iz = static_cast<long long>( key ) & mask;
				bool touches = false;
				for ( long long dz = -1; dz <= 1 && !touches; ++dz )
				{
					for ( long long dy = -1; dy <= 1 && !touches; ++dy )
					{
						for ( long long dx = -1; dx <= 1 && !touches; ++dx )
						{
							touches = m_leafy.count( keyOf( ix + dx, iy + dy, iz + dz ) ) > 0;
						}
					}
				}
				if ( touches )
				{
					grownParts[part].push_back( key );
				}
			}
			} );
			size_t grown = 0;
			for ( const auto& part : grownParts )
			{
				for ( uint64_t k : part )
				{
					m_leafy[k] = 1;
				}
				grown += part.size();
			}
			if ( grown == 0 ) break;
		}
		std::vector<std::vector<uint64_t>>().swap( grownParts );
		std::vector<uint64_t>().swap( scatteredKeys );
		// a "building" that is mostly crown is a tree canopy taken for a roof (a dense photogrammetry
		// canopy can be as smooth as a roof over a metre): its cells are no building
		if ( kCanopyShare > 0.0 && !m_labels.empty() && !m_building.empty() )
		{
			int maxLabel = 0;
			for ( int l : m_labels ) maxLabel = std::max( maxLabel, l );
			std::vector<double> all( static_cast<size_t>( maxLabel ) + 1, 0.0 ), crown( all );
			for ( const auto& entry : m_moments )
			{
				const long long ix = static_cast<long long>( entry.first >> 42 ) & mask;
				const long long iy = static_cast<long long>( entry.first >> 21 ) & mask;
				const double cx = m_originX + ( ix - 4 + 0.5 ) * m_cube, cy = m_originY + ( iy - 4 + 0.5 ) * m_cube;
				const size_t cell = cellOf( cx, cy );
				if ( cell >= m_labels.size() || !m_building[cell] ) continue;
				// only the top of the column: a canopy is crown at the top, a building's rooms are under its roof
				const double cz = ( static_cast<long long>( entry.first & static_cast<uint64_t>( mask ) ) - ( 1LL << 20 ) + 0.5 ) * m_cube;
				if ( std::isnan( m_topZ[cell] ) || cz < m_topZ[cell] - kUnderTop * m_params.unit ) continue;
				const int l = m_labels[cell];
				if ( l <= 0 ) continue;
				all[static_cast<size_t>( l )] += entry.second.n;
				if ( m_leafy.count( entry.first ) ) crown[static_cast<size_t>( l )] += entry.second.n;
			}
			// a shape with square corners needs more crown than a merely broad one: a real building with
			// trees over its courtyard or along its walls can have a third of its top in crowns
			std::vector<unsigned char> square( all.size(), 0 );
			for ( const BuildingOutlines::Building& b : m_buildings )
			{
				if ( b.label > 0 && static_cast<size_t>( b.label ) < square.size() && b.rightAngled ) square[static_cast<size_t>( b.label )] = 1;
			}
			std::vector<unsigned char> canopy( all.size(), 0 );
			bool any = false;
			for ( size_t l = 1; l < all.size(); ++l )
			{
				if ( all[l] > 0.0 && crown[l] >= ( square[l] ? kCanopyShareSquare : kCanopyShare ) * all[l] ) { canopy[l] = 1; any = true; }
			}
			if ( any )
			{
				for ( size_t c = 0; c < m_labels.size(); ++c )
				{
					const int l = m_labels[c];
					if ( l > 0 && canopy[static_cast<size_t>( l )] ) m_building[c] = 0;
				}
			}
		}
		// the columns crowns stand in: branches and trunks inside a crown are part of the tree
		m_leafyColumns.clear();
		// hedges and shrubs against walls: the crown test wants a round cluster of 30 cubes and more, so a hedge (a band
		// along a wall) or a small tree in a building's margin is not a crown, and in a building cell its points were
		// classed as the building (Zurich lidar: 11% of the vegetation). A column of scattered cubes standing on the
		// ground (its lowest cube within a metre of it), 1 to 6 m tall with no gap, in a cell whose top is not a roof
		// (so the furniture of an indoor scan, under a ceiling, stays out) is a shrub; in a colour scan half its cubes
		// must be at least a little green.
		{
			std::unordered_map<uint64_t, std::vector<std::pair<long long, float>>> columns; // (iz, lowest height above ground)
			for ( const auto& entry : scattered )
			{
				const auto it = m_moments.find( entry.first );
				if ( it == m_moments.end() ) continue;
				columns[entry.first >> 21].push_back( { static_cast<long long>( entry.first ) & mask, it->second.above } );
			}
			const long long minRun = std::max( 2LL, static_cast<long long>( std::lround( 1.0 * m_params.unit / m_cube ) ) );
			const long long maxRun = std::max( minRun, static_cast<long long>( std::lround( 6.0 * m_params.unit / m_cube ) ) );
			size_t dbgRoof = 0, dbgLow = 0, dbgRun = 0, dbgGreen = 0;
			for ( auto& col : columns )
			{
				std::vector<std::pair<long long, float>>& cubes = col.second;
				std::sort( cubes.begin(), cubes.end() );
				const long long ix = static_cast<long long>( col.first >> 21 ) & mask, iy = static_cast<long long>( col.first ) & mask;
				const size_t cell = cellOf( m_originX + ( ix - 4 + 0.5 ) * m_cube, m_originY + ( iy - 4 + 0.5 ) * m_cube );
				const bool   roofCell = !m_roof.empty() && cell < m_roof.size() && m_roof[cell] && !std::isnan( m_topZ[cell] );
				for ( size_t a = 0; a < cubes.size(); )
				{
					size_t b = a + 1;
					while ( b < cubes.size() && cubes[b].first == cubes[b - 1].first + 1 ) ++b;
					const long long run = static_cast<long long>( b - a );
					// under a roof or a ceiling (the cell's top more than a metre above the column): indoor clutter, not a hedge
					if ( roofCell && m_topZ[cell] > ( cubes[b - 1].first - ( 1LL << 20 ) + 1 ) * m_cube + 1.0 * m_params.unit ) { ++dbgRoof; a = b; continue; }
					if ( cubes[a].second <= 1.0f * static_cast<float>( m_params.unit ) ) ++dbgLow;
					if ( cubes[a].second <= 1.0f * static_cast<float>( m_params.unit ) && run >= minRun && run <= maxRun ) ++dbgRun;
					if ( cubes[a].second <= 1.0f * static_cast<float>( m_params.unit ) && run >= minRun && run <= maxRun )
					{
						size_t greenish = 0;
						for ( size_t k = a; k < b; ++k ) if ( !m_colourShapes || greenEnough( keyOf( ix, iy, cubes[k].first ), 1 ) ) ++greenish;
						if ( greenish * 2 >= static_cast<size_t>( run ) )
							for ( size_t k = a; k < b; ++k ) m_shrub[keyOf( ix, iy, cubes[k].first )] = 1;
					}
					a = b;
				}
			}
#ifdef RT_FULL
			fprintf( stderr, "SHRUB cubes %zu (scattered %zu, leafy %zu, columns %zu, in roof cells %zu, runs from the ground %zu, of the right height %zu; cube %.2f, unit %.2f)\n",
			         m_shrub.size(), scattered.size(), m_leafy.size(), columns.size(), dbgRoof, dbgLow, dbgRun, m_cube, m_params.unit );
#endif
		}
		std::unordered_map<uint64_t, Moments>().swap( m_moments );
#ifdef RT_FULL
		m_scatteredDbg = scattered; // (testing: the "Why" field)
#endif
		for ( const auto& entry : m_leafy ) m_leafyColumns[entry.first >> 21] += 1;
		// in a colour scan the whole tree goes, not only its crown-shaped cubes: a photogrammetry crown is a shell - smooth
		// on top (not scattered), hollow inside, its branches and trunk grey - so the tree is taken column by column: the
		// columns with a crown cube, the hollow middles among them filled (up to 100 m2), grown one cube out
		m_crownCols.clear();
		if ( m_colourShapes && !m_leafyColumns.empty() )
		{
			long long x0 = std::numeric_limits<long long>::max(), y0 = x0, x1 = std::numeric_limits<long long>::min(), y1 = x1;
			for ( const auto& c : m_leafyColumns )
			{
				const long long ix = static_cast<long long>( c.first >> 21 ) & mask, iy = static_cast<long long>( c.first ) & mask;
				x0 = std::min( x0, ix ); x1 = std::max( x1, ix ); y0 = std::min( y0, iy ); y1 = std::max( y1, iy );
			}
			const long long W = x1 - x0 + 5, H = y1 - y0 + 5;
			if ( W > 0 && H > 0 && W * H <= 60000000LL )
			{
				m_crownX0 = x0 - 2; m_crownY0 = y0 - 2; m_crownW = static_cast<int>( W ); m_crownH = static_cast<int>( H );
				m_crownCols.assign( static_cast<size_t>( W * H ), 0 );
				for ( const auto& c : m_leafyColumns )
				{
					const long long ix = static_cast<long long>( c.first >> 21 ) & mask, iy = static_cast<long long>( c.first ) & mask;
					m_crownCols[static_cast<size_t>( iy - m_crownY0 ) * m_crownW + ( ix - m_crownX0 )] = 1;
				}
				// the hollow middles: parts of the non-crown area that do not reach the edge and are small
				const size_t maxHole = static_cast<size_t>( 100.0 * m_params.unit * m_params.unit / ( m_cube * m_cube ) );
				std::vector<int> comp( m_crownCols.size(), -1 );
				std::vector<size_t> stack;
				for ( size_t start = 0; start < m_crownCols.size(); ++start )
				{
					if ( m_crownCols[start] || comp[start] >= 0 ) continue;
					std::vector<size_t> cells;
					bool edge = false;
					stack.assign( 1, start );
					comp[start] = 1;
					while ( !stack.empty() )
					{
						const size_t c = stack.back();
						stack.pop_back();
						cells.push_back( c );
						const int cx = static_cast<int>( c % m_crownW ), cy = static_cast<int>( c / m_crownW );
						if ( cx == 0 || cy == 0 || cx == m_crownW - 1 || cy == m_crownH - 1 ) edge = true;
						const int dx[4] = { 1, -1, 0, 0 }, dy[4] = { 0, 0, 1, -1 };
						for ( int d = 0; d < 4; ++d )
						{
							const int nx = cx + dx[d], ny = cy + dy[d];
							if ( nx < 0 || ny < 0 || nx >= m_crownW || ny >= m_crownH ) continue;
							const size_t n = static_cast<size_t>( ny ) * m_crownW + nx;
							if ( m_crownCols[n] || comp[n] >= 0 ) continue;
							comp[n] = 1;
							stack.push_back( n );
						}
					}
					if ( !edge && cells.size() <= maxHole )
						for ( size_t c : cells ) m_crownCols[c] = 2;
				}
				// grown one cube out: the crown's outer shell and the lowest branches
				std::vector<unsigned char> grown( m_crownCols );
				for ( int cy = 0; cy < m_crownH; ++cy )
					for ( int cx = 0; cx < m_crownW; ++cx )
					{
						if ( m_crownCols[static_cast<size_t>( cy ) * m_crownW + cx] ) continue;
						bool near = false;
						for ( int dy = -1; dy <= 1 && !near; ++dy )
							for ( int dx = -1; dx <= 1 && !near; ++dx )
							{
								const int nx = cx + dx, ny = cy + dy;
								if ( nx >= 0 && ny >= 0 && nx < m_crownW && ny < m_crownH && m_crownCols[static_cast<size_t>( ny ) * m_crownW + nx] ) near = true;
							}
						if ( near ) grown[static_cast<size_t>( cy ) * m_crownW + cx] = 3;
					}
				m_crownCols.swap( grown );
			}
		}
		return m_leafy.size();
	}

	unsigned char Classifier::classify( double x, double y, double z, double above, const unsigned char* rgb, Tally& tally ) const
	{
		if ( std::isnan( above ) )
		{
			return Unclassified;
		}
		const double h = above / m_params.unit; // metres
		if ( h < -m_params.lowPointDepth )
		{
			return LowPoint;
		}
		if ( h <= m_params.groundThreshold )
		{
			return Ground;
		}
		// green, not yellow: yellow paint has as much excess green as leaves, but more red than green
		bool green = m_params.useColour && rgb && ExcessGreen( rgb ) > m_params.greenLimit && rgb[1] > rgb[0];
		// (shellGuard: a low thin smooth shell - a parked car - outside the buildings is no plant, whatever its colour)
		bool shell = false;
		if ( !m_shell.empty() )
		{
			long long ix, iy, iz;
			shell = m_shell.count( cubeKey( x, y, z, ix, iy, iz ) ) > 0 && !( !m_building.empty() && m_building[cellOf( x, y )] );
			if ( shell ) green = false;
		}
		if ( green && !m_flat.empty() )
		{
			// green paint on a wall is not a tree
			long long ix, iy, iz;
			green = !m_flat.count( cubeKey( x, y, z, ix, iy, iz ) );
		}
		bool leafy = green;
		if ( !leafy && !m_leafy.empty() )
		{
			long long ix, iy, iz;
			leafy = m_leafy.count( cubeKey( x, y, z, ix, iy, iz ) ) > 0;
		}
		const size_t cell = cellOf( x, y );
		const bool inBuilding = !m_building.empty() && m_building[cell];
		if ( shell ) leafy = false;
		bool shrub = false;
		if ( !m_shrub.empty() && !shell )
		{
			long long ix, iy, iz;
			shrub = m_shrub.count( cubeKey( x, y, z, ix, iy, iz ) ) > 0;
			if ( shrub ) leafy = true;
		}
		// on a building cell, green alone is not leaves: the greenish sheen of a drone scan on walls, parapets, arcade edges,
		// pool shelters and covered walkways under the trees went with them (26 Oct, "fix the removing trees": 104,000
		// points of kch_cbd_1's buildings, 139,000 of the DUN's). A green point there is a tree only when its cube is
		// scattered like a crown, or its column holds a stack of crown (1.5 m of foliage)
		if ( green && !shrub && inBuilding )
		{
			long long ix, iy, iz;
			const uint64_t k = cubeKey( x, y, z, ix, iy, iz );
			const bool shapeLeafy = !m_leafy.empty() && m_leafy.count( k ) > 0;
			const auto it = m_leafyColumns.find( k >> 21 );
			const bool crownStack = it != m_leafyColumns.end() && it->second >= 3;
			// (a hedge in a planter on the building - leaf green, more green than blue: a pool on a podium is cyan, G-B -15)
			const bool planted    = !m_planter.empty() && m_planter.count( k ) > 0 && rgb && rgb[1] > rgb[2];
			if ( !shapeLeafy && !crownStack && !planted ) { green = false; leafy = false; }
		}
		int why = leafy ? 4 : 0;
		if ( !inBuilding && !m_crownCols.empty() )
		{
			// a colour scan: the whole tree, column by column - the smooth top of the crown, its hollow middle, the grey
			// branches and the trunk under it, whatever their cubes look like
			long long ix, iy, iz;
			cubeKey( x, y, z, ix, iy, iz );
			if ( crownColumn( ix, iy ) ) leafy = true;
		}
		// scattered points up to 3 m under a flat roof are roof clutter (edges, parapets, stair boxes,
		// tanks, balconies), not a tree: a tree over a roof makes the top of its cells rough
		// ... unless the column holds a stack of crown cubes (three and more, 1.5 m of foliage): a tree over the roof
		// edge, not a parapet (on city lidar the clutter rule had taken twice as many tree points as parapet points)
		if ( leafy && !green && !shrub && inBuilding && !m_roof.empty() && m_roof[cell] && !std::isnan( m_topZ[cell] )
		     && z >= m_topZ[cell] - 3.0 * m_params.unit )
		{
			long long ix, iy, iz;
			const uint64_t k  = cubeKey( x, y, z, ix, iy, iz );
			const auto     it = m_leafyColumns.find( k >> 21 );
			if ( it == m_leafyColumns.end() || it->second < 3 )
			{
				leafy = false;
				why   = 1;
			}
		}
		// in a colour scan, the same near the top of any building cell (a rough roof edge: eaves,
		// gutters, dormers) when the point is not even slightly green: leaves are, even in shade
		if ( leafy && !shrub && inBuilding && m_params.useColour && rgb && ExcessGreen( rgb ) < kGreyRoof && !std::isnan( m_topZ[cell] )
		     && z >= m_topZ[cell] - 3.0 * m_params.unit )
		{
			leafy = false;
			why   = 2;
		}
		// inside a building, well under the top of its column: furniture, people, stairs and the
		// clutter of an indoor scan, not a tree (a crown over a building is at the top of its cells)
		if ( leafy && !green && !shrub && inBuilding && !std::isnan( m_topZ[cell] ) && z < m_topZ[cell] - kUnderTop * m_params.unit )
		{
			// ... unless the top of the column is itself crown: the lower branches of a tree in a courtyard
			long long ix, iy, iz;
			if ( !m_leafy.count( cubeKey( x, y, m_topZ[cell], ix, iy, iz ) ) ) { leafy = false; why = 3; }
		}
		if ( !leafy && inBuilding )
		{
			++tally.whyBuilding[why];
#ifdef RT_FULL
			if ( why == 0 )
			{
				long long ix, iy, iz;
				const uint64_t k = cubeKey( x, y, z, ix, iy, iz );
				why = m_scatteredDbg.count( k ) ? 5 : 6;
			}
#endif
			tally.lastWhy = why;
			return Building;
		}
		tally.lastWhy = why;
		// inside a crown's column (enough leafy cubes above or below): a branch or the trunk
		if ( !leafy && kColumnCubes > 0 && !m_leafyColumns.empty() )
		{
			long long ix, iy, iz;
			const uint64_t k = cubeKey( x, y, z, ix, iy, iz );
			const auto it = m_leafyColumns.find( k >> 21 );
			leafy = ( it != m_leafyColumns.end() && static_cast<int>( it->second ) >= kColumnCubes );
		}
		// lidar with its returns: outside the buildings, a metre of mostly not-last returns is foliage (the pulse went on
		// through it) - a hedge, a small tree, the thin edge of a crown that the shape test found too sparse
		if ( !leafy && multiReturn( x, y, z ) )
		{
			leafy = true;
			++tally.byReturns;
		}
		if ( m_params.othersUnclassified && !leafy )
		{
			return Unclassified;
		}
		if ( h < m_params.lowVegetationTop )
		{
			return LowVegetation;
		}
		if ( h < m_params.mediumVegetationTop )
		{
			return MediumVegetation;
		}
		return HighVegetation;
	}
}

// ---- free memory, for choosing a way that fits (at the end of the file: windows.h defines macros
// such as 'near' and 'far' that would clash with names above) ----
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#elif defined( __linux__ )
#include <cstdio>
#include <cstring>
#include <fstream>
#include <string>
#include <unistd.h>
#endif

namespace TerrainTools
{
	unsigned long long AvailableMemory()
	{
#ifdef _WIN32
		MEMORYSTATUSEX status;
		status.dwLength = sizeof( status );
		return GlobalMemoryStatusEx( &status ) ? static_cast<unsigned long long>( status.ullAvailPhys ) : 0ULL;
#elif defined( __linux__ )
		// as on Windows: free memory plus the cache the system can drop (MemAvailable), and no more than a
		// memory cgroup (a container) still allows
		unsigned long long avail = 0;
		{
			std::ifstream meminfo( "/proc/meminfo" );
			std::string   key;
			unsigned long long kb = 0;
			while ( meminfo >> key >> kb )
			{
				if ( key == "MemAvailable:" ) { avail = kb * 1024ULL; break; }
				meminfo.ignore( 256, '\n' );
			}
		}
		if ( avail == 0 )
		{
			const long pages = sysconf( _SC_AVPHYS_PAGES ), size = sysconf( _SC_PAGE_SIZE );
			if ( pages > 0 && size > 0 ) avail = static_cast<unsigned long long>( pages ) * static_cast<unsigned long long>( size );
		}
		auto number = []( const std::string& path, const char* key ) -> unsigned long long
		{
			std::ifstream in( path );
			std::string   word;
			unsigned long long value = 0;
			if ( !key ) return ( in >> value ) ? value : 0ULL; // "max" reads as 0: no limit
			while ( in >> word >> value ) if ( word == key ) return value;
			return 0ULL;
		};
		std::string dir; // the memory cgroup: v2 (one tree) or v1 (the "memory" controller)
		unsigned long long limit = 0, usage = 0, dropable = 0;
		{
			std::ifstream groups( "/proc/self/cgroup" );
			std::string   line;
			while ( std::getline( groups, line ) )
			{
				const size_t a = line.find( ':' ), b = line.find( ':', a + 1 );
				if ( a == std::string::npos || b == std::string::npos ) continue;
				const std::string controllers = line.substr( a + 1, b - a - 1 ), path = line.substr( b + 1 );
				if ( controllers == "memory" ) { dir = "/sys/fs/cgroup/memory" + path; break; }
				if ( controllers.empty() && dir.empty() ) dir = "/sys/fs/cgroup" + path;
			}
		}
		if ( !dir.empty() )
		{
			limit = number( dir + "/memory.max", nullptr );
			if ( limit ) { usage = number( dir + "/memory.current", nullptr ); dropable = number( dir + "/memory.stat", "inactive_file" ); }
			else
			{
				limit = number( dir + "/memory.limit_in_bytes", nullptr );
				usage = number( dir + "/memory.usage_in_bytes", nullptr );
				dropable = number( dir + "/memory.stat", "total_inactive_file" );
			}
		}
		if ( limit > 0 && limit < ( 1ULL << 60 ) )
		{
			const unsigned long long used = usage > dropable ? usage - dropable : usage;
			const unsigned long long left = limit > used ? limit - used : 0ULL;
			if ( left < avail ) avail = left;
		}
		return avail;
#else
		return 0ULL;
#endif
	}
}

// ---------------------------------------------------------------------------
// DSM to DTM filter (the photogrammetry suites' way: terrain filter, bump / pit filters, median, clamp)
// ---------------------------------------------------------------------------
namespace
{
	const float  kBig = std::numeric_limits<float>::max();
	const double kPiF = 3.14159265358979323846;

	//! min (or max) over a window of w (odd) cells along a line of n values (stride apart): van Herk / Gil-Werman,
	//! a few operations per cell whatever the window
	void runningExtreme( const float* in, float* out, int n, ptrdiff_t stride, int w, bool isMin, std::vector<float>& g, std::vector<float>& h )
	{
		const int r      = w / 2;
		const int padded = n + 2 * r;
		const int len    = ( ( padded + w - 1 ) / w ) * w;
		g.resize( static_cast<size_t>( len ) );
		h.resize( static_cast<size_t>( len ) );
		const float neutral = isMin ? kBig : -kBig;
		auto at = [&]( int k ) { const int i = k - r; return ( i >= 0 && i < n ) ? in[i * stride] : neutral; };
		if ( isMin )
		{
			for ( int b0 = 0; b0 < len; b0 += w )
			{
				g[b0] = at( b0 );
				for ( int k = b0 + 1; k < b0 + w; ++k ) g[k] = std::min( g[k - 1], at( k ) );
				h[b0 + w - 1] = at( b0 + w - 1 );
				for ( int k = b0 + w - 2; k >= b0; --k ) h[k] = std::min( h[k + 1], at( k ) );
			}
			for ( int i = 0; i < n; ++i ) out[i * stride] = std::min( h[i], g[i + w - 1] );
		}
		else
		{
			for ( int b0 = 0; b0 < len; b0 += w )
			{
				g[b0] = at( b0 );
				for ( int k = b0 + 1; k < b0 + w; ++k ) g[k] = std::max( g[k - 1], at( k ) );
				h[b0 + w - 1] = at( b0 + w - 1 );
				for ( int k = b0 + w - 2; k >= b0; --k ) h[k] = std::max( h[k + 1], at( k ) );
			}
			for ( int i = 0; i < n; ++i ) out[i * stride] = std::max( h[i], g[i + w - 1] );
		}
	}

	void morph( const std::vector<float>& in, std::vector<float>& out, const std::vector<unsigned char>& valid, int cols, int rows, int w, bool isMin )
	{
		const size_t n = static_cast<size_t>( cols ) * rows;
		std::vector<float> src( n ), mid( n );
		const float neutral = isMin ? kBig : -kBig;
		for ( size_t k = 0; k < n; ++k ) src[k] = valid[k] ? in[k] : neutral;
		if ( w <= 1 ) { out = in; return; }
		std::vector<float> g, h;
		for ( int y = 0; y < rows; ++y )
			runningExtreme( &src[static_cast<size_t>( y ) * cols], &mid[static_cast<size_t>( y ) * cols], cols, 1, w, isMin, g, h );
		std::vector<float> res( n );
		for ( int x = 0; x < cols; ++x )
			runningExtreme( &mid[x], &res[x], rows, cols, w, isMin, g, h );
		out.resize( n );
		for ( size_t k = 0; k < n; ++k ) out[k] = valid[k] ? res[k] : in[k];
	}

	//! opening (erode, then dilate): what is left when everything narrower than w is shaved off the top
	void opening( const std::vector<float>& in, std::vector<float>& out, const std::vector<unsigned char>& valid, int cols, int rows, int w )
	{
		std::vector<float> e;
		morph( in, e, valid, cols, rows, w, true );
		morph( e, out, valid, cols, rows, w, false );
	}
	//! closing (dilate, then erode): pits narrower than w filled
	void closing( const std::vector<float>& in, std::vector<float>& out, const std::vector<unsigned char>& valid, int cols, int rows, int w )
	{
		std::vector<float> d;
		morph( in, d, valid, cols, rows, w, false );
		morph( d, out, valid, cols, rows, w, true );
	}

	//! Fills the cells marked in 'fill' smoothly from all the data round them, however large the hole: averages of
	//! the data over a pyramid of ever coarser grids (2 x 2 cells at each step), then each empty cell takes the
	//! bilinear value of the level above ("push-pull"); then the filled cells are relaxed. No star patterns.
	void pushPullFill( std::vector<double>& z, int cols, int rows, double nodata, const std::vector<unsigned char>& fill, int relaxPasses )
	{
		struct Level { int w = 0, h = 0; std::vector<double> v; std::vector<unsigned char> has; };
		std::vector<Level> pyr( 1 );
		pyr[0].w = cols; pyr[0].h = rows;
		pyr[0].v.assign( static_cast<size_t>( cols ) * rows, 0.0 );
		pyr[0].has.assign( pyr[0].v.size(), 0 );
		bool anyEmpty = false;
		for ( size_t k = 0; k < pyr[0].v.size(); ++k )
		{
			if ( z[k] != nodata && !fill[k] ) { pyr[0].v[k] = z[k]; pyr[0].has[k] = 1; }
			else anyEmpty = true;
		}
		while ( anyEmpty && ( pyr.back().w > 1 || pyr.back().h > 1 ) )
		{
			const Level& a = pyr.back();
			Level b;
			b.w = ( a.w + 1 ) / 2; b.h = ( a.h + 1 ) / 2;
			b.v.assign( static_cast<size_t>( b.w ) * b.h, 0.0 );
			b.has.assign( b.v.size(), 0 );
			anyEmpty = false;
			for ( int y = 0; y < b.h; ++y )
				for ( int x = 0; x < b.w; ++x )
				{
					double s = 0.0;
					int    c = 0;
					for ( int oy = 0; oy < 2; ++oy )
						for ( int ox = 0; ox < 2; ++ox )
						{
							const int ax = 2 * x + ox, ay = 2 * y + oy;
							if ( ax >= a.w || ay >= a.h ) continue;
							const size_t q = static_cast<size_t>( ay ) * a.w + ax;
							if ( a.has[q] ) { s += a.v[q]; ++c; }
						}
					const size_t k = static_cast<size_t>( y ) * b.w + x;
					if ( c ) { b.v[k] = s / c; b.has[k] = 1; } else anyEmpty = true;
				}
			pyr.push_back( std::move( b ) );
			if ( pyr.size() > 40 ) break;
		}
		for ( size_t l = pyr.size() - 1; l-- > 0; )
		{
			Level& a = pyr[l];
			const Level& b = pyr[l + 1];
			for ( int y = 0; y < a.h; ++y )
				for ( int x = 0; x < a.w; ++x )
				{
					const size_t k = static_cast<size_t>( y ) * a.w + x;
					if ( a.has[k] ) continue;
					// bilinear from the coarser level (its cells' centres sit at 2x + 0.5 here)
					const double fx = std::max( 0.0, std::min( double( b.w - 1 ), ( x + 0.5 ) / 2.0 - 0.5 ) );
					const double fy = std::max( 0.0, std::min( double( b.h - 1 ), ( y + 0.5 ) / 2.0 - 0.5 ) );
					const int x0 = static_cast<int>( fx ), y0 = static_cast<int>( fy ), x1 = std::min( b.w - 1, x0 + 1 ), y1 = std::min( b.h - 1, y0 + 1 );
					const double tx = fx - x0, ty = fy - y0;
					double s = 0.0, wsum = 0.0;
					const int xs[2] = { x0, x1 }, ys[2] = { y0, y1 };
					const double wx[2] = { 1.0 - tx, tx }, wy[2] = { 1.0 - ty, ty };
					for ( int j = 0; j < 2; ++j )
						for ( int i = 0; i < 2; ++i )
						{
							const size_t q = static_cast<size_t>( ys[j] ) * b.w + xs[i];
							if ( !b.has[q] ) continue;
							s += wx[i] * wy[j] * b.v[q];
							wsum += wx[i] * wy[j];
						}
					if ( wsum > 0.0 ) { a.v[k] = s / wsum; a.has[k] = 1; }
				}
		}
		for ( size_t k = 0; k < z.size(); ++k )
			if ( fill[k] && pyr[0].has[k] ) z[k] = pyr[0].v[k];
		// relax the filled cells (the seams of the levels smoothed out)
		for ( int pass = 0; pass < relaxPasses; ++pass )
			for ( int y = 0; y < rows; ++y )
				for ( int x = 0; x < cols; ++x )
				{
					const size_t k = static_cast<size_t>( y ) * cols + x;
					if ( !fill[k] || z[k] == nodata ) continue;
					double s = 0.0;
					int    c = 0;
					for ( int oy = -1; oy <= 1; ++oy )
						for ( int ox = -1; ox <= 1; ++ox )
						{
							if ( !ox && !oy ) continue;
							const int nx = x + ox, ny = y + oy;
							if ( nx < 0 || ny < 0 || nx >= cols || ny >= rows ) continue;
							const double v = z[static_cast<size_t>( ny ) * cols + nx];
							if ( v == nodata ) continue;
							s += v;
							++c;
						}
					if ( c ) z[k] = s / c;
				}
	}

	double medianOf( std::vector<double>& v )
	{
		const size_t m = v.size() / 2;
		std::nth_element( v.begin(), v.begin() + static_cast<std::ptrdiff_t>( m ), v.end() );
		double med = v[m];
		if ( v.size() % 2 == 0 && m > 0 ) med = 0.5 * ( med + *std::max_element( v.begin(), v.begin() + static_cast<std::ptrdiff_t>( m ) ) );
		return med;
	}
}

namespace TerrainTools
{
	void FillSmooth( std::vector<double>& z, int cols, int rows, double nodata, const std::vector<unsigned char>& fill, int relaxPasses )
	{
		pushPullFill( z, cols, rows, nodata, fill, relaxPasses );
	}

	void Erode( const std::vector<float>& in, std::vector<float>& out, const std::vector<unsigned char>& valid, int cols, int rows, int w )
	{
		morph( in, out, valid, cols, rows, w, true );
	}
	void Dilate( const std::vector<float>& in, std::vector<float>& out, const std::vector<unsigned char>& valid, int cols, int rows, int w )
	{
		morph( in, out, valid, cols, rows, w, false );
	}

	size_t FillGaps( std::vector<double>& z, int cols, int rows, double nodata, int minDirections, int relaxPasses,
	                 const std::vector<unsigned char>* onlyThese, int maxReach )
	{
		const size_t n = static_cast<size_t>( cols ) * rows;
		if ( n == 0 ) return 0;
		std::vector<double>        vsum( n, 0.0 ), wsum( n, 0.0 );
		std::vector<unsigned char> dirs( n, 0 );
		// eight sweeps: in each, every empty cell learns the nearest height behind it in that direction
		const int dxs[8] = { 1, -1, 0, 0, 1, 1, -1, -1 }, dys[8] = { 0, 0, 1, -1, 1, -1, 1, -1 };
		std::vector<double> prevVal( static_cast<size_t>( cols ) ), curVal( static_cast<size_t>( cols ) );
		std::vector<int>    prevDist( static_cast<size_t>( cols ) ), curDist( static_cast<size_t>( cols ) );
		for ( int d = 0; d < 8; ++d )
		{
			const int dx = dxs[d], dy = dys[d];
			const double step = ( dx != 0 && dy != 0 ) ? std::sqrt( 2.0 ) : 1.0;
			std::fill( prevDist.begin(), prevDist.end(), -1 );
			for ( int yi = 0; yi < rows; ++yi )
			{
				const int y = dy >= 0 ? yi : rows - 1 - yi; // the row before (y - dy) is done first
				for ( int xi = 0; xi < cols; ++xi )
				{
					const int x = dx >= 0 ? xi : cols - 1 - xi;
					const size_t k = static_cast<size_t>( y ) * cols + x;
					int    dist = -1;
					double val  = 0.0;
					if ( z[k] != nodata ) { dist = 0; val = z[k]; }
					else
					{
						const int px = x - dx;
						if ( px >= 0 && px < cols )
						{
							if ( dy == 0 ) { dist = curDist[static_cast<size_t>( px )]; val = curVal[static_cast<size_t>( px )]; }
							else if ( yi > 0 ) { dist = prevDist[static_cast<size_t>( px )]; val = prevVal[static_cast<size_t>( px )]; }
							if ( dist >= 0 ) ++dist;
							if ( maxReach > 0 && dist > maxReach ) dist = -1; // too far: no surveyed ground that way
						}
						if ( dist > 0 )
						{
							const double wgt = 1.0 / ( dist * step * dist * step );
							vsum[k] += wgt * val;
							wsum[k] += wgt;
							++dirs[k];
						}
					}
					curDist[static_cast<size_t>( x )] = dist;
					curVal[static_cast<size_t>( x )]  = val;
				}
				std::swap( prevDist, curDist );
				std::swap( prevVal, curVal );
			}
		}
		std::vector<unsigned char> filled( n, 0 );
		size_t count = 0;
		for ( size_t k = 0; k < n; ++k )
			if ( z[k] == nodata && dirs[k] >= minDirections && wsum[k] > 0.0 && ( !onlyThese || ( *onlyThese )[k] ) )
			{
				z[k]      = vsum[k] / wsum[k];
				filled[k] = 1;
				++count;
			}
		// relax the filled cells towards the smooth surface between their neighbours (no star patterns)
		for ( int pass = 0; pass < relaxPasses && count > 0; ++pass )
		{
			for ( int y = 0; y < rows; ++y )
				for ( int x = 0; x < cols; ++x )
				{
					const size_t k = static_cast<size_t>( y ) * cols + x;
					if ( !filled[k] ) continue;
					double s = 0.0;
					int    c = 0;
					for ( int oy = -1; oy <= 1; ++oy )
						for ( int ox = -1; ox <= 1; ++ox )
						{
							if ( !ox && !oy ) continue;
							const int nx = x + ox, ny = y + oy;
							if ( nx < 0 || ny < 0 || nx >= cols || ny >= rows ) continue;
							const double v = z[static_cast<size_t>( ny ) * cols + nx];
							if ( v == nodata ) continue;
							s += v;
							++c;
						}
					if ( c ) z[k] = s / c;
				}
		}
		return count;
	}

	bool FilterDsm( std::vector<double>& z, int cols, int rows, double cellSize, double unit, double nodata,
	                const DsmFilterSettings& st, DsmFilterResult& result )
	{
		const size_t n = static_cast<size_t>( cols ) * rows;
		result = DsmFilterResult();
		result.removed.assign( n, 0 );
		if ( n == 0 || cols < 3 || rows < 3 ) { result.error = "The grid is too small."; return false; }
		const double cellM = cellSize / unit; // the cell in metres
		// holes inside the data first (the filters need a height everywhere inside): up to 20 m across - a larger
		// one (water, an area not flown) stays empty, as does the outside of the survey
		// (reach: 10 m from each side - a hole up to 20 m across. A larger one, filled here from the roofs round it, stood
		// as a 6 m lump in the DTM - the IGN DSM's 40 m hole beside buildings; it is filled after the filter, from the ground)
		result.filled += FillGaps( z, cols, rows, nodata, 5, 20, nullptr, std::max( 2, static_cast<int>( std::ceil( 10.0 / cellM ) ) ) );
		// a larger hole inside the data gets a floor for the filter: the lowest height where it ends in the 8 directions (the
		// ground round it, not a roof). Without one, a building beside the hole had no ground on that side, was kept as
		// terrain and the hole filled from its roof (IGN: a 40 m hole, a 3 m lump beside it). The floor goes again after the
		// filter, and the hole is filled from the terrain made
		std::vector<unsigned char> floorCell( n, 0 );
		{
			const int reach = std::max( 2, static_cast<int>( std::ceil( 150.0 / cellM ) ) );
			static const int dx[8] = { 1, -1, 0, 0, 1, 1, -1, -1 }, dy[8] = { 0, 0, 1, -1, 1, -1, 1, -1 };
			std::vector<double> floorZ( n, nodata );
			for ( int y = 0; y < rows; ++y )
				for ( int x = 0; x < cols; ++x )
				{
					const size_t k = static_cast<size_t>( y ) * cols + x;
					if ( z[k] != nodata ) continue;
					int found = 0;
					double low = std::numeric_limits<double>::max();
					for ( int d = 0; d < 8; ++d )
					{
						for ( int step = 1; step <= reach; ++step )
						{
							const int nx = x + dx[d] * step, ny = y + dy[d] * step;
							if ( nx < 0 || ny < 0 || nx >= cols || ny >= rows ) break;
							const double v = z[static_cast<size_t>( ny ) * cols + nx];
							if ( v == nodata ) continue;
							++found;
							low = std::min( low, v );
							break;
						}
					}
					if ( found >= 5 ) floorZ[k] = low; // inside the data (the outside of the survey stays empty)
				}
			for ( size_t k = 0; k < n; ++k )
				if ( floorZ[k] != nodata ) { z[k] = floorZ[k]; floorCell[k] = 1; }
		}
		std::vector<unsigned char> valid( n, 0 );
		size_t have = 0;
		for ( size_t k = 0; k < n; ++k ) { valid[k] = z[k] != nodata ? 1 : 0; have += valid[k]; }
		if ( have < 9 ) { result.error = "Too few cells with a height."; return false; }

		auto takeOut = [&]( const std::vector<unsigned char>& flag, unsigned char code, size_t& counter )
		{
			std::vector<unsigned char> out( n, 0 );
			for ( size_t k = 0; k < n; ++k )
				if ( flag[k] && valid[k] )
				{
					z[k]   = nodata;
					out[k] = 1;
					if ( !result.removed[k] ) result.removed[k] = code;
					++counter;
				}
			pushPullFill( z, cols, rows, nodata, out, 30 ); // from the ground all round, however large: every cell taken out comes back
			for ( size_t k = 0; k < n; ++k ) valid[k] = z[k] != nodata ? 1 : 0;
		};
		// bump and pit filters: (size, gradient) - what stands above the opening (or lies below the closing) of that
		// size by more than the gradient allows across half the window
		auto bumpsAndPits = [&]( bool before )
		{
			const size_t rounds = std::max( st.bumps.size(), st.pits.size() );
			for ( size_t r = 0; r < rounds; ++r )
			{
				for ( int kind = 0; kind < 2; ++kind )
				{
					const auto& list = kind == 0 ? st.bumps : st.pits;
					if ( r >= list.size() ) continue;
					const int size = list[r].first;
					if ( ( size < 0 ) != before ) continue;
					int w = std::abs( size );
					if ( w < 3 ) continue;
					if ( w % 2 == 0 ) ++w;
					const double grad = std::fabs( list[r].second );
					const double tol  = std::max( 0.02 * unit, std::tan( grad * kPiF / 180.0 ) * cellSize * w / 2.0 );
					std::vector<float> f( n ), m;
					for ( size_t k = 0; k < n; ++k ) f[k] = valid[k] ? static_cast<float>( z[k] ) : 0.0f;
					if ( kind == 0 ) opening( f, m, valid, cols, rows, w ); else closing( f, m, valid, cols, rows, w );
					std::vector<unsigned char> flag( n, 0 );
					for ( size_t k = 0; k < n; ++k )
						if ( valid[k] ) flag[k] = kind == 0 ? ( f[k] - m[k] > tol ) : ( m[k] - f[k] > tol );
					takeOut( flag, static_cast<unsigned char>( kind == 0 ? 2 : 3 ), kind == 0 ? result.bumpCells : result.pitCells );
				}
			}
		};
		bumpsAndPits( true );

		// ---- 1. the terrain filter (SMRF-like): openings of growing windows up to the object size; a cell the opening
		// lowers by more than the terrain's slope allows over the window stands on the ground ----
		const double dh0    = std::max( 0.05, st.startStep ) * unit;
		double       s      = st.terrainSlope > 0.0 ? st.terrainSlope : ( st.terrain == 0 ? 0.15 : st.terrain == 2 ? 0.45 : 0.25 );
		// how steep the ground itself is: the lowest height in each block of about 10 m (a gap between trees or houses, the
		// street), and the median slope between neighbouring blocks. Where it is steeper than the terrain type allows, the
		// openings would take the hill tops for objects (a forested hillside sloping 24 %: the "hilly" filter cut its top
		// 25 m down), so the filter allows a third more than the ground's median slope
		if ( st.autoSlope )
		{
			const int block = std::max( 2, static_cast<int>( std::lround( 10.0 / cellM ) ) );
			const int bc = ( cols + block - 1 ) / block, br = ( rows + block - 1 ) / block;
			std::vector<double> low( static_cast<size_t>( bc ) * br, std::numeric_limits<double>::max() );
			for ( int y = 0; y < rows; ++y )
				for ( int x = 0; x < cols; ++x )
				{
					const size_t k = static_cast<size_t>( y ) * cols + x;
					if ( !valid[k] ) continue;
					double& b = low[static_cast<size_t>( y / block ) * bc + x / block];
					b = std::min( b, z[k] );
				}
			std::vector<double> slopes;
			const double run = block * cellSize;
			for ( int y = 0; y < br; ++y )
				for ( int x = 0; x < bc; ++x )
				{
					const double a = low[static_cast<size_t>( y ) * bc + x];
					if ( a == std::numeric_limits<double>::max() ) continue;
					if ( x + 1 < bc && low[static_cast<size_t>( y ) * bc + x + 1] != std::numeric_limits<double>::max() )
						slopes.push_back( std::fabs( low[static_cast<size_t>( y ) * bc + x + 1] - a ) / run );
					if ( y + 1 < br && low[static_cast<size_t>( y + 1 ) * bc + x] != std::numeric_limits<double>::max() )
						slopes.push_back( std::fabs( low[static_cast<size_t>( y + 1 ) * bc + x] - a ) / run );
				}
			if ( slopes.size() >= 8 )
			{
				std::nth_element( slopes.begin(), slopes.begin() + static_cast<long>( slopes.size() / 2 ), slopes.end() );
				result.measuredSlope = slopes[slopes.size() / 2];
				s = std::max( s, std::min( 1.5, 1.35 * result.measuredSlope ) );
			}
		}
		result.slopeUsed = s;
		const double edgeS  = std::tan( std::max( 1.0, std::min( 89.0, st.gradient ) ) * kPiF / 180.0 );
		int maxR = static_cast<int>( std::ceil( 0.5 * st.objectSize / cellM ) );
		maxR = std::max( 1, std::min( 2000, maxR ) );
		// radii 1, 2, 3 ... then growing by a third (each opening is a few operations per cell, whatever its size)
		for ( int r = 1; r <= maxR; r = std::max( r + 1, static_cast<int>( std::lround( r * 1.33 ) ) ) ) result.windows.push_back( 2 * r + 1 );
		if ( result.windows.empty() || result.windows.back() != 2 * maxR + 1 ) result.windows.push_back( 2 * maxR + 1 );
		std::vector<float> work( n ), opened;
		for ( size_t k = 0; k < n; ++k ) work[k] = valid[k] ? static_cast<float>( z[k] ) : 0.0f;
		const std::vector<float> surface = work; // the DSM as it is (for the sides of what is taken out)
		std::vector<unsigned char> flag( n, 0 );
		for ( int w : result.windows )
		{
			opening( work, opened, valid, cols, rows, w );
			const double dh = std::max( dh0, s * ( w / 2 ) * cellSize );
			for ( size_t k = 0; k < n; ++k )
				if ( valid[k] && work[k] - opened[k] > dh ) flag[k] = 1;
			work.swap( opened );
		}

		// ---- each part taken out: steep sides (a building, trees) or gentle ones all round (a hill: it stays) ----
		if ( st.terrain != 0 && st.keepHills )
		{
			const double steepShare = st.terrain == 2 ? 0.4 : 0.25;
			std::vector<int> label( n, -1 );
			std::vector<size_t> stack;
			int parts = 0;
			for ( size_t seed = 0; seed < n; ++seed )
			{
				if ( !flag[seed] || label[seed] >= 0 ) continue;
				std::vector<size_t> members;
				stack.push_back( seed );
				label[seed] = parts;
				while ( !stack.empty() )
				{
					const size_t k = stack.back();
					stack.pop_back();
					members.push_back( k );
					const int x = static_cast<int>( k % cols ), y = static_cast<int>( k / cols );
					for ( int oy = -1; oy <= 1; ++oy )
						for ( int ox = -1; ox <= 1; ++ox )
						{
							const int nx = x + ox, ny = y + oy;
							if ( nx < 0 || ny < 0 || nx >= cols || ny >= rows ) continue;
							const size_t q = static_cast<size_t>( ny ) * cols + nx;
							if ( flag[q] && label[q] < 0 ) { label[q] = parts; stack.push_back( q ); }
						}
				}
				// its edge: the steepest drop from each edge cell to the ground within 2 cells
				size_t edge = 0, steep = 0;
				for ( size_t k : members )
				{
					const int x = static_cast<int>( k % cols ), y = static_cast<int>( k / cols );
					bool   onEdge = false;
					double worst  = 0.0;
					for ( int oy = -2; oy <= 2; ++oy )
						for ( int ox = -2; ox <= 2; ++ox )
						{
							const int nx = x + ox, ny = y + oy;
							if ( nx < 0 || ny < 0 || nx >= cols || ny >= rows ) continue;
							const size_t q = static_cast<size_t>( ny ) * cols + nx;
							if ( flag[q] || !valid[q] ) continue;
							if ( std::abs( ox ) <= 1 && std::abs( oy ) <= 1 ) onEdge = true;
							worst = std::max( worst, ( surface[k] - surface[q] ) / ( std::sqrt( double( ox * ox + oy * oy ) ) * cellSize ) );
						}
					if ( !onEdge ) continue;
					++edge;
					if ( worst > edgeS ) ++steep;
				}
				if ( edge > 0 && steep < steepShare * edge )
				{
					for ( size_t k : members ) flag[k] = 0; // a hill
					++result.hillsKept;
					result.hillCells += members.size();
				}
				else
					++result.objects;
				++parts;
			}
		}
		{
			size_t left = 0;
			for ( size_t k = 0; k < n; ++k ) left += ( valid[k] && !flag[k] ) ? 1 : 0;
			if ( left < 9 ) { result.error = "The filter took out every cell: give a smaller object size or a steeper gradient."; return false; }
		}

		// ---- the provisional terrain, then every cell judged against it: within the elevation threshold (more on
		// steep ground) it is ground - kerbs, banks and hill tops the openings shaved come back, low things go ----
		{
			std::vector<double> dtm = z;
			std::vector<unsigned char> gap( n, 0 );
			for ( size_t k = 0; k < n; ++k ) if ( flag[k] && valid[k] ) { dtm[k] = nodata; gap[k] = 1; }
			pushPullFill( dtm, cols, rows, nodata, gap, 20 );
			const double et = std::max( 0.05, st.elevationThreshold ) * unit;
			for ( int y = 0; y < rows; ++y )
				for ( int x = 0; x < cols; ++x )
				{
					const size_t k = static_cast<size_t>( y ) * cols + x;
					if ( !valid[k] || dtm[k] == nodata ) continue;
					// the slope of the provisional terrain here (central differences)
					auto at = [&]( int xx, int yy ) { xx = std::max( 0, std::min( cols - 1, xx ) ); yy = std::max( 0, std::min( rows - 1, yy ) ); const double v = dtm[static_cast<size_t>( yy ) * cols + xx]; return v == nodata ? dtm[k] : v; };
					const double gx = ( at( x + 1, y ) - at( x - 1, y ) ) / ( 2.0 * cellSize ), gy = ( at( x, y + 1 ) - at( x, y - 1 ) ) / ( 2.0 * cellSize );
					const double tol = et + st.elevationScalar * std::sqrt( gx * gx + gy * gy ) * cellSize;
					const double d = z[k] - dtm[k];
					flag[k] = ( d > tol ) ? 1 : 0; // above it: standing on the ground; at or below: ground
				}
		}
		// a ring of cells round each thing taken out goes with it: on a DSM the cells along a wall mix the roof and the ground
		for ( int b = 0; b < st.buffer; ++b )
		{
			std::vector<unsigned char> grown = flag;
			for ( int y = 0; y < rows; ++y )
				for ( int x = 0; x < cols; ++x )
				{
					const size_t k = static_cast<size_t>( y ) * cols + x;
					if ( flag[k] || !valid[k] ) continue;
					for ( int oy = -1; oy <= 1 && !grown[k]; ++oy )
						for ( int ox = -1; ox <= 1; ++ox )
						{
							const int nx = x + ox, ny = y + oy;
							if ( nx < 0 || ny < 0 || nx >= cols || ny >= rows ) continue;
							if ( flag[static_cast<size_t>( ny ) * cols + nx] ) { grown[k] = 1; break; }
						}
				}
			flag.swap( grown );
		}
		// the things taken out: the parts of what is left flagged (also when no hill test ran - flat terrain, "hilly
		// aggressive" - where the count stayed 0 while thousands of m2 went)
		{
			std::vector<unsigned char> seen( n, 0 );
			std::vector<size_t> stack;
			size_t parts = 0;
			for ( size_t seed = 0; seed < n; ++seed )
			{
				if ( !flag[seed] || !valid[seed] || seen[seed] ) continue;
				++parts;
				seen[seed] = 1;
				stack.push_back( seed );
				while ( !stack.empty() )
				{
					const size_t k = stack.back();
					stack.pop_back();
					const int x = static_cast<int>( k % cols ), y = static_cast<int>( k / cols );
					for ( int oy = -1; oy <= 1; ++oy )
						for ( int ox = -1; ox <= 1; ++ox )
						{
							const int nx = x + ox, ny = y + oy;
							if ( nx < 0 || ny < 0 || nx >= cols || ny >= rows ) continue;
							const size_t q = static_cast<size_t>( ny ) * cols + nx;
							if ( flag[q] && valid[q] && !seen[q] ) { seen[q] = 1; stack.push_back( q ); }
						}
				}
			}
			result.objects = parts;
		}
		takeOut( flag, 1, result.objectCells );

		// ---- 2. bumps and pits left ----
		bumpsAndPits( false );

		// ---- 3. smoothing: hybrid median (or plain), then the clamp ----
		if ( st.median != 0 )
		{
			int m = std::abs( st.median );
			if ( m < 3 ) m = 3;
			if ( m % 2 == 0 ) ++m;
			const int r = m / 2;
			const bool hybrid = st.median > 0;
			std::vector<double> out = z, a, b, c;
			for ( int y = 0; y < rows; ++y )
				for ( int x = 0; x < cols; ++x )
				{
					const size_t k = static_cast<size_t>( y ) * cols + x;
					if ( !valid[k] ) continue;
					auto value = [&]( int nx, int ny, std::vector<double>& into )
					{
						if ( nx < 0 || ny < 0 || nx >= cols || ny >= rows ) return;
						const double v = z[static_cast<size_t>( ny ) * cols + nx];
						if ( v != nodata ) into.push_back( v );
					};
					if ( hybrid )
					{
						a.clear(); b.clear();
						for ( int t = -r; t <= r; ++t )
						{
							value( x + t, y, a );
							if ( t ) value( x, y + t, a );
							value( x + t, y + t, b );
							if ( t ) value( x + t, y - t, b );
						}
						c.clear();
						c.push_back( z[k] );
						if ( !a.empty() ) c.push_back( medianOf( a ) );
						if ( !b.empty() ) c.push_back( medianOf( b ) );
						out[k] = medianOf( c );
					}
					else
					{
						a.clear();
						for ( int oy = -r; oy <= r; ++oy )
							for ( int ox = -r; ox <= r; ++ox ) value( x + ox, y + oy, a );
						if ( !a.empty() ) out[k] = medianOf( a );
					}
				}
			z.swap( out );
		}
		if ( st.clampSize >= 3 && st.clampPercent > 0.0 )
		{
			const int r = st.clampSize / 2;
			const double lim = st.clampPercent / 100.0 * cellSize;
			// summed-area tables of the heights and of the cells with one
			std::vector<double> sum( static_cast<size_t>( cols + 1 ) * ( rows + 1 ), 0.0 ), cnt( sum.size(), 0.0 );
			for ( int y = 0; y < rows; ++y )
				for ( int x = 0; x < cols; ++x )
				{
					const size_t k = static_cast<size_t>( y ) * cols + x;
					const size_t i = static_cast<size_t>( y + 1 ) * ( cols + 1 ) + x + 1;
					sum[i] = ( valid[k] ? z[k] : 0.0 ) + sum[i - 1] + sum[i - cols - 1] - sum[i - cols - 2];
					cnt[i] = ( valid[k] ? 1.0 : 0.0 ) + cnt[i - 1] + cnt[i - cols - 1] - cnt[i - cols - 2];
				}
			std::vector<double> out = z;
			for ( int y = 0; y < rows; ++y )
				for ( int x = 0; x < cols; ++x )
				{
					const size_t k = static_cast<size_t>( y ) * cols + x;
					if ( !valid[k] ) continue;
					const int x0 = std::max( 0, x - r ), x1 = std::min( cols - 1, x + r ), y0 = std::max( 0, y - r ), y1 = std::min( rows - 1, y + r );
					auto at = [&]( const std::vector<double>& t, int xx, int yy ) { return t[static_cast<size_t>( yy ) * ( cols + 1 ) + xx]; };
					const double sm = at( sum, x1 + 1, y1 + 1 ) - at( sum, x0, y1 + 1 ) - at( sum, x1 + 1, y0 ) + at( sum, x0, y0 );
					const double ct = at( cnt, x1 + 1, y1 + 1 ) - at( cnt, x0, y1 + 1 ) - at( cnt, x1 + 1, y0 ) + at( cnt, x0, y0 );
					if ( ct <= 0.0 ) continue;
					out[k] = std::max( z[k] - lim, std::min( z[k] + lim, sm / ct ) );
				}
			z.swap( out );
		}
		// the larger holes inside the data (water, a gap in the flight - more than 20 m across), from the terrain round
		// them now that what stood on it is gone (their floor for the filter taken away first)
		for ( size_t k = 0; k < n; ++k ) if ( floorCell[k] ) z[k] = nodata;
		result.filled += FillGaps( z, cols, rows, nodata, 5, 20, nullptr, std::max( 2, static_cast<int>( std::ceil( 100.0 / cellM ) ) ) );
		return true;
	}
}
