//##########################################################################
//#                                                                        #
//#                 LEICA CLOUD MAPPER - qAniqAI plugin                    #
//#                                                                        #
//#  Survey tools: floor plans from indoor scans, changes between scans.   #
//#                                                                        #
//##########################################################################

#include "ccSurveyTools.h"

#include <algorithm>
#include <bitset>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <map>
#include <numeric>
#include <unordered_map>
#include <utility>

namespace SurveyTools
{
	namespace
	{
		const double PI  = 3.14159265358979323846;
		const float  NaN = std::numeric_limits<float>::quiet_NaN();

		double median( std::vector<double> v )
		{
			if ( v.empty() ) return 0.0;
			const size_t k = v.size() / 2;
			std::nth_element( v.begin(), v.begin() + static_cast<long>( k ), v.end() );
			return v[k];
		}

		//! The outer boundary of a set of grid cells (cell = 1 inside), as a closed staircase of cell
		//! corners with the straight runs joined; coordinates in cells
		std::vector<std::pair<int, int>> outerBoundary( const std::vector<unsigned char>& in, int cols, int rows )
		{
			// directed boundary edges, the inside on the left: keyed by start corner
			std::multimap<std::pair<int, int>, std::pair<int, int>> edges;
			auto inside = [&]( int x, int y ) { return x >= 0 && y >= 0 && x < cols && y < rows && in[static_cast<size_t>( y ) * cols + x]; };
			for ( int y = 0; y < rows; ++y )
			{
				for ( int x = 0; x < cols; ++x )
				{
					if ( !inside( x, y ) ) continue;
					if ( !inside( x, y - 1 ) ) edges.insert( { { x, y }, { x + 1, y } } );         // bottom, going +x
					if ( !inside( x + 1, y ) ) edges.insert( { { x + 1, y }, { x + 1, y + 1 } } ); // right, going +y
					if ( !inside( x, y + 1 ) ) edges.insert( { { x + 1, y + 1 }, { x, y + 1 } } ); // top, going -x
					if ( !inside( x - 1, y ) ) edges.insert( { { x, y + 1 }, { x, y } } );         // left, going -y
				}
			}
			std::vector<std::pair<int, int>> best;
			while ( !edges.empty() )
			{
				std::vector<std::pair<int, int>> loop;
				auto it = edges.begin();
				const std::pair<int, int> start = it->first;
				std::pair<int, int> at = start;
				std::pair<int, int> dir( 0, 0 );
				while ( true )
				{
					auto range = edges.equal_range( at );
					if ( range.first == range.second ) break;
					// at a corner touched twice, turn left first (keeps loops apart)
					auto pick = range.first;
					if ( std::distance( range.first, range.second ) > 1 )
					{
						for ( auto r = range.first; r != range.second; ++r )
						{
							const std::pair<int, int> d( r->second.first - at.first, r->second.second - at.second );
							if ( d.first == -dir.second && d.second == dir.first ) { pick = r; break; }
						}
					}
					const std::pair<int, int> next = pick->second;
					const std::pair<int, int> d( next.first - at.first, next.second - at.second );
					if ( d != dir ) loop.push_back( at ); // a corner
					dir = d;
					edges.erase( pick );
					at = next;
					if ( at == start ) break;
				}
				if ( loop.size() > best.size() ) best.swap( loop );
			}
			return best;
		}
	}

	// ==================================================================
	// Floor levels
	// ==================================================================

	LevelFinder::LevelFinder( double unit, double minX, double minY, double maxX, double maxY, double minZ, double maxZ, size_t expectedPoints )
		: m_unit( unit > 0.0 ? unit : 1.0 )
		, m_minX( minX )
		, m_minY( minY )
		, m_minZ( minZ )
	{
		m_bin    = 0.05 * m_unit;
		m_column = 0.5 * m_unit;
		m_cols   = std::max( 1, static_cast<int>( ( maxX - minX ) / m_column ) + 1 );
		const int rows = std::max( 1, static_cast<int>( ( maxY - minY ) / m_column ) + 1 );
		m_bins   = std::max( 1, static_cast<int>( ( maxZ - minZ ) / m_bin ) + 1 );
		m_keepEvery = std::max<size_t>( 1, expectedPoints / 4000000 );
		m_keys.reserve( expectedPoints / m_keepEvery + 16 );
		(void)rows;
	}

	void LevelFinder::add( double x, double y, double z )
	{
		if ( ( m_seen++ % m_keepEvery ) != 0 ) return;
		const long long cx = static_cast<long long>( ( x - m_minX ) / m_column );
		const long long cy = static_cast<long long>( ( y - m_minY ) / m_column );
		const long long b  = static_cast<long long>( ( z - m_minZ ) / m_bin );
		if ( cx < 0 || cy < 0 || b < 0 || b >= m_bins ) return;
		m_keys.push_back( ( static_cast<uint64_t>( cy ) * static_cast<uint64_t>( m_cols ) + static_cast<uint64_t>( cx ) ) * static_cast<uint64_t>( m_bins )
		                  + static_cast<uint64_t>( b ) );
	}

	std::vector<FloorLevel> LevelFinder::finish( double minArea )
	{
		if ( minArea < 0.0 ) minArea = 30.0 * m_unit * m_unit;
		const std::vector<FloorLevel> peaks = surfaces( minArea );
		// a slab: the ceiling under it and the floor on it lie less than a metre apart - the floor counts
		std::vector<FloorLevel> levels;
		for ( size_t k = 0; k < peaks.size(); ++k )
		{
			if ( k + 1 < peaks.size() && peaks[k + 1].z - peaks[k].z < 1.0 * m_unit ) continue;
			levels.push_back( peaks[k] );
		}
		return levels;
	}

	std::vector<FloorLevel> LevelFinder::surfaces( double minArea )
	{
		std::vector<FloorLevel> levels;
		if ( m_keys.empty() ) return levels;
		std::sort( m_keys.begin(), m_keys.end() );
		// columns with a thin horizontal surface at each height
		std::vector<double> horizontal( static_cast<size_t>( m_bins ), 0.0 );
		std::vector<int> profile;
		size_t i = 0;
		const uint64_t bins = static_cast<uint64_t>( m_bins );
		while ( i < m_keys.size() )
		{
			const uint64_t column = m_keys[i] / bins;
			size_t j = i;
			while ( j < m_keys.size() && m_keys[j] / bins == column ) ++j;
			const int lo = static_cast<int>( m_keys[i] % bins ), hi = static_cast<int>( m_keys[j - 1] % bins );
			profile.assign( static_cast<size_t>( hi - lo + 1 + 14 ), 0 );
			for ( size_t k = i; k < j; ++k ) ++profile[static_cast<size_t>( static_cast<int>( m_keys[k] % bins ) - lo + 7 )];
			for ( int b = lo; b <= hi; ++b )
			{
				const size_t p = static_cast<size_t>( b - lo + 7 );
				const int near = profile[p - 1] + profile[p] + profile[p + 1];
				if ( near < 2 ) continue;
				int wide = 0;
				for ( int k = -6; k <= 6; ++k ) wide += profile[static_cast<size_t>( static_cast<int>( p ) + k )];
				wide -= near;
				// most of what is within 30 cm lies within 5 cm: a surface, not a wall or a crown
				if ( near * 10 >= 6 * wide ) horizontal[static_cast<size_t>( b )] += 1.0;
			}
			i = j;
		}
		std::vector<uint64_t>().swap( m_keys );
		// smoothed, then the peaks well above the walls' level around them (1.5 m either way)
		std::vector<double> s( horizontal.size(), 0.0 );
		for ( size_t b = 0; b < s.size(); ++b )
		{
			double sum = 0.0;
			for ( int k = -1; k <= 1; ++k )
			{
				const long long q = static_cast<long long>( b ) + k;
				if ( q >= 0 && q < static_cast<long long>( s.size() ) ) sum += horizontal[static_cast<size_t>( q )];
			}
			s[b] = sum / 3.0;
		}
		const double columnArea = m_column * m_column;
		std::vector<std::pair<double, double>> peaks; // z, area
		for ( size_t b = 0; b < s.size(); ++b )
		{
			bool top = s[b] > 0.0;
			for ( int k = -4; k <= 4 && top; ++k )
			{
				const long long q = static_cast<long long>( b ) + k;
				if ( k == 0 || q < 0 || q >= static_cast<long long>( s.size() ) ) continue;
				if ( s[static_cast<size_t>( q )] > s[b] || ( s[static_cast<size_t>( q )] == s[b] && k < 0 ) ) top = false;
			}
			if ( !top ) continue;
			std::vector<double> around;
			for ( int k = -30; k <= 30; ++k )
			{
				const long long q = static_cast<long long>( b ) + k;
				if ( q >= 0 && q < static_cast<long long>( s.size() ) && std::abs( k ) > 4 ) around.push_back( s[static_cast<size_t>( q )] );
			}
			const double base = around.empty() ? 0.0 : median( around );
			const double area = s[b] * columnArea;
			if ( area < minArea || s[b] < 1.8 * base ) continue;
			peaks.push_back( { m_minZ + ( b + 0.5 ) * m_bin, area } );
		}
		for ( const auto& peak : peaks )
		{
			FloorLevel level;
			level.z    = peak.first;
			level.area = peak.second;
			levels.push_back( level );
		}
		return levels;
	}

	// ==================================================================
	// Floor plans
	// ==================================================================

	PlanBuilder::PlanBuilder( const PlanParams& params ) : m_params( params ) {}

	void PlanBuilder::addCut( double x, double y )
	{
		if ( !m_haveOrigin ) { m_ox = x; m_oy = y; m_haveOrigin = true; }
		m_cut.push_back( static_cast<float>( x - m_ox ) );
		m_cut.push_back( static_cast<float>( y - m_oy ) );
	}

	void PlanBuilder::addLow( double x, double y )
	{
		if ( !m_haveOrigin ) { m_ox = x; m_oy = y; m_haveOrigin = true; }
		m_low.push_back( static_cast<float>( x - m_ox ) );
		m_low.push_back( static_cast<float>( y - m_oy ) );
	}

	void PlanBuilder::addHigh( double x, double y, double z )
	{
		if ( !m_haveOrigin ) { m_ox = x; m_oy = y; m_haveOrigin = true; }
		if ( m_highZ.empty() ) m_hz0 = z;
		m_high.push_back( static_cast<float>( x - m_ox ) );
		m_high.push_back( static_cast<float>( y - m_oy ) );
		m_highZ.push_back( static_cast<float>( z - m_hz0 ) );
	}

	std::vector<float> PlanBuilder::standingHigh() const
	{
		const size_t n = m_high.size() / 2;
		if ( m_highZ.size() != n || n == 0 ) return m_high;
		// the cut's own height (its 1% to its 99%)
		std::vector<float> zs( m_highZ );
		std::nth_element( zs.begin(), zs.begin() + n / 100, zs.end() );
		const float zlo = zs[n / 100];
		std::nth_element( zs.begin(), zs.begin() + ( n * 99 ) / 100, zs.end() );
		const float zhi = zs[( n * 99 ) / 100];
		const float need = 0.5f * ( zhi - zlo );
		if ( need <= 0.0f ) return m_high;
		const double cell = 0.05 * ( m_params.unit > 0.0 ? m_params.unit : 1.0 );
		auto keyOf = [&]( size_t i )
		{
			const auto ix = static_cast<int32_t>( std::floor( m_high[2 * i] / cell ) ), iy = static_cast<int32_t>( std::floor( m_high[2 * i + 1] / cell ) );
			return ( static_cast<uint64_t>( static_cast<uint32_t>( ix ) ) << 32 ) | static_cast<uint32_t>( iy );
		};
		std::unordered_map<uint64_t, std::pair<float, float>> span;
		span.reserve( n / 4 );
		for ( size_t i = 0; i < n; ++i )
		{
			auto it = span.find( keyOf( i ) );
			if ( it == span.end() ) span.emplace( keyOf( i ), std::make_pair( m_highZ[i], m_highZ[i] ) );
			else
			{
				it->second.first  = std::min( it->second.first, m_highZ[i] );
				it->second.second = std::max( it->second.second, m_highZ[i] );
			}
		}
		std::vector<float> out;
		out.reserve( m_high.size() );
		for ( size_t i = 0; i < n; ++i )
		{
			const auto& s = span[keyOf( i )];
			if ( s.second - s.first < need ) continue;
			out.push_back( m_high[2 * i] );
			out.push_back( m_high[2 * i + 1] );
		}
		return out;
	}

	void PlanBuilder::addFloor( double x, double y )
	{
		if ( !m_haveOrigin ) { m_ox = x; m_oy = y; m_haveOrigin = true; }
		const double c  = 0.025 * ( m_params.unit > 0.0 ? m_params.unit : 1.0 );
		const auto   ix = static_cast<int32_t>( std::floor( ( x - m_ox ) / c ) ), iy = static_cast<int32_t>( std::floor( ( y - m_oy ) / c ) );
		m_floor.push_back( ( static_cast<uint64_t>( static_cast<uint32_t>( ix ) ) << 32 ) | static_cast<uint32_t>( iy ) );
		// (a floor has millions of points, a few in each cell: kept once a cell)
		if ( m_floor.size() >= ( size_t( 1 ) << 22 ) && m_floor.size() >= 2 * m_floorKept ) compactFloor();
	}

	void PlanBuilder::compactFloor()
	{
		std::sort( m_floor.begin(), m_floor.end() );
		m_floor.erase( std::unique( m_floor.begin(), m_floor.end() ), m_floor.end() );
		m_floorKept = m_floor.size();
	}

	std::vector<PlanLine> WallFaces( const std::vector<PlanLine>& lines, double unit )
	{
		std::vector<PlanLine> faces;
		for ( const PlanLine& l : lines )
		{
			const double len = std::hypot( l.x1 - l.x0, l.y1 - l.y0 );
			if ( l.kind != 0 || l.thick <= 0.0 || len <= 0.0 )
			{
				faces.push_back( l );
				continue;
			}
			const double h = 0.5 * l.thick * unit;
			const double nx = -( l.y1 - l.y0 ) / len * h, ny = ( l.x1 - l.x0 ) / len * h;
			for ( double s : { 1.0, -1.0 } )
			{
				PlanLine f = l;
				f.x0 += s * nx; f.y0 += s * ny; f.x1 += s * nx; f.y1 += s * ny;
				f.thick = 0.0;
				faces.push_back( f );
			}
		}
		return faces;
	}

	void PlanBuilder::measure( std::vector<PlanLine>& lines, double angle ) const
	{
		const size_t n = m_cut.size() / 2;
		if ( n < 50 || lines.empty() || !m_haveOrigin ) return;
		const double unit = m_params.unit > 0.0 ? m_params.unit : 1.0;
		const double cell = m_params.cell * unit;
		const double ca = std::cos( angle ), sa = std::sin( angle );
		// the plan's frame: u along its main direction, v across (from the origin of the points)
		auto uvOf = [&]( double xr, double yr, double& u, double& v ) { u = xr * ca + yr * sa; v = -xr * sa + yr * ca; };
		auto xyOf = [&]( double u, double v, double& x, double& y ) { x = u * ca - v * sa + m_ox; y = u * sa + v * ca + m_oy; };

		// ---- the faces: the plan's wall lines, each along u (its v fixed) or along v ----
		struct Face
		{
			bool   alongU = true;
			double fixed = 0.0, a = 0.0, b = 0.0; // (grid units, in the frame)
			double pos = 0.0, lo = 0.0, hi = 0.0; // where its points are: their densest place, and their 10% and 90%
			int    ia = 0, ib = -1;               // its cells along
		};
		std::vector<Face> faces;
		std::vector<PlanLine> others;
		double u0 = std::numeric_limits<double>::max(), v0 = u0, u1 = -u0, v1 = -u0;
		for ( const PlanLine& l : lines )
		{
			double ua, va, ub, vb;
			uvOf( l.x0 - m_ox, l.y0 - m_oy, ua, va );
			uvOf( l.x1 - m_ox, l.y1 - m_oy, ub, vb );
			u0 = std::min( { u0, ua, ub } ); u1 = std::max( { u1, ua, ub } );
			v0 = std::min( { v0, va, vb } ); v1 = std::max( { v1, va, vb } );
			if ( l.kind != 0 ) { others.push_back( l ); continue; }
			Face f;
			f.alongU = std::fabs( ub - ua ) >= std::fabs( vb - va );
			f.fixed  = f.alongU ? 0.5 * ( va + vb ) : 0.5 * ( ua + ub );
			f.a      = f.alongU ? std::min( ua, ub ) : std::min( va, vb );
			f.b      = f.alongU ? std::max( ua, ub ) : std::max( va, vb );
			f.pos = f.lo = f.hi = f.fixed;
			faces.push_back( f );
		}
		if ( faces.empty() ) return;
		const double extentU0 = u0, extentU1 = u1, extentV0 = v0, extentV1 = v1; // (the walls' own extent)
		u0 -= 1.0 * unit; v0 -= 1.0 * unit; u1 += 1.0 * unit; v1 += 1.0 * unit;
		const int cols = static_cast<int>( ( u1 - u0 ) / cell ) + 1, rows = static_cast<int>( ( v1 - v0 ) / cell ) + 1;
		if ( static_cast<double>( cols ) * rows > 100.0e6 ) return;
		const size_t N = static_cast<size_t>( cols ) * rows;
		auto cellOf = [&]( double u, double v, int& c, int& r )
		{
			c = static_cast<int>( std::floor( ( u - u0 ) / cell ) );
			r = static_cast<int>( std::floor( ( v - v0 ) / cell ) );
			return c >= 0 && r >= 0 && c < cols && r < rows;
		};
		// a face's cells along it, and the raster's cell at 'along' / 'across' for a face along u or v
		auto alongCell = [&]( bool alongU, double value ) { return static_cast<int>( std::floor( ( value - ( alongU ? u0 : v0 ) ) / cell ) ); };
		auto acrossCell = [&]( bool alongU, double value ) { return static_cast<int>( std::floor( ( value - ( alongU ? v0 : u0 ) ) / cell ) ); };
		auto index = [&]( bool alongU, int along, int across ) -> long long
		{
			const int c = alongU ? along : across, r = alongU ? across : along;
			return c >= 0 && r >= 0 && c < cols && r < rows ? static_cast<long long>( r ) * cols + c : -1;
		};
		for ( Face& f : faces )
		{
			f.ia = alongCell( f.alongU, f.a + 0.25 * cell );
			f.ib = alongCell( f.alongU, f.b - 0.25 * cell );
		}

		// ---- the cuts (1.2 m and under the ceiling), and the floor, on that raster ----
		const std::vector<float> standing = useHigh() ? standingHigh() : std::vector<float>();
		const std::vector<float>& wall = useHigh() ? standing : m_cut; // (the cut the walls were found in: its points put the faces)
		std::vector<uint16_t> count( N, 0 );
		for ( const std::vector<float>* pts : { &m_cut, &wall } )
			for ( size_t i = 0; i < pts->size() / 2; ++i )
			{
				double u, v;
				int    c, r;
				uvOf( ( *pts )[2 * i], ( *pts )[2 * i + 1], u, v );
				if ( cellOf( u, v, c, r ) && count[static_cast<size_t>( r ) * cols + c] < 65535 ) ++count[static_cast<size_t>( r ) * cols + c];
			}
		std::vector<unsigned char> floor( N, 0 );
		const bool haveFloor = !m_floor.empty();
		if ( haveFloor )
		{
			std::vector<uint64_t> keys( m_floor );
			std::sort( keys.begin(), keys.end() );
			keys.erase( std::unique( keys.begin(), keys.end() ), keys.end() );
			const double fc = 0.025 * unit;
			for ( uint64_t k : keys )
			{
				double u, v;
				int    c, r;
				uvOf( ( static_cast<int32_t>( static_cast<uint32_t>( k >> 32 ) ) + 0.5 ) * fc, ( static_cast<int32_t>( static_cast<uint32_t>( k ) ) + 0.5 ) * fc, u, v );
				if ( cellOf( u, v, c, r ) ) floor[static_cast<size_t>( r ) * cols + c] = 1;
			}
		}
		auto full = [&]( long long i ) { return i >= 0 && count[static_cast<size_t>( i )] >= m_params.minPoints; };
		auto open = [&]( long long i ) { return i >= 0 && floor[static_cast<size_t>( i )] != 0; };

		// ---- each face where its points are: the cut's points within 2 cells of it, each to its nearest face ----
		const int    win  = 2;
		const int    bins = ( 2 * win + 1 ) * 10; // (half-centimetre bins at 5 cm cells)
		const double binW = cell / 10.0;
		{
			std::vector<int>   nearest[2] = { std::vector<int>( N, -1 ), std::vector<int>( N, -1 ) }; // (faces along u, along v)
			std::vector<float> nearD[2]   = { std::vector<float>( N, 1e30f ), std::vector<float>( N, 1e30f ) };
			for ( size_t fi = 0; fi < faces.size(); ++fi )
			{
				const Face& f = faces[fi];
				const int   k = f.alongU ? 0 : 1, mid = acrossCell( f.alongU, f.fixed );
				for ( int along = f.ia; along <= f.ib; ++along )
					for ( int across = mid - win - 1; across <= mid + win + 1; ++across )
					{
						const long long i = index( f.alongU, along, across );
						if ( i < 0 ) continue;
						const double centre = ( f.alongU ? v0 : u0 ) + ( across + 0.5 ) * cell;
						const float  d      = static_cast<float>( std::fabs( centre - f.fixed ) );
						if ( d <= ( win + 0.5 ) * cell && d < nearD[k][static_cast<size_t>( i )] )
						{
							nearD[k][static_cast<size_t>( i )]   = d;
							nearest[k][static_cast<size_t>( i )] = static_cast<int>( fi );
						}
					}
			}
			std::vector<int> hist( faces.size() * bins, 0 );
			for ( size_t i = 0; i < wall.size() / 2; ++i )
			{
				double u, v;
				int    c, r;
				uvOf( wall[2 * i], wall[2 * i + 1], u, v );
				if ( !cellOf( u, v, c, r ) ) continue;
				const size_t at = static_cast<size_t>( r ) * cols + c;
				for ( int k = 0; k < 2; ++k )
				{
					const int fi = nearest[k][at];
					if ( fi < 0 ) continue;
					const double across = k == 0 ? v : u;
					const int    bin    = static_cast<int>( std::floor( ( across - ( faces[fi].fixed - ( win + 0.5 ) * cell ) ) / binW ) );
					if ( bin >= 0 && bin < bins ) ++hist[static_cast<size_t>( fi ) * bins + bin];
				}
			}
			for ( size_t fi = 0; fi < faces.size(); ++fi )
			{
				Face&      f = faces[fi];
				const int* h = &hist[fi * bins];
				int total = 0;
				for ( int b = 0; b < bins; ++b ) total += h[b];
				if ( total < 10 ) continue;
				const double start = f.fixed - ( win + 0.5 ) * cell;
				// the face: the densest 1.5 cm, and the middle of the points within 2 cm of it
				int peak = 0, peakCount = -1;
				for ( int b = 1; b + 1 < bins; ++b )
				{
					const int c3 = h[b - 1] + h[b] + h[b + 1];
					if ( c3 > peakCount ) { peakCount = c3; peak = b; }
				}
				double sum = 0.0, weight = 0.0;
				for ( int b = std::max( 0, peak - 4 ); b <= std::min( bins - 1, peak + 4 ); ++b )
				{
					sum += ( b + 0.5 ) * h[b];
					weight += h[b];
				}
				f.pos = start + ( weight > 0.0 ? sum / weight : peak + 0.5 ) * binW;
				int seen = 0;
				bool haveLo = false;
				for ( int b = 0; b < bins; ++b )
				{
					seen += h[b];
					if ( !haveLo && seen * 10 >= total ) { f.lo = start + ( b + 0.5 ) * binW; haveLo = true; }
					if ( seen * 10 >= total * 9 ) { f.hi = start + ( b + 0.5 ) * binW; break; }
				}
			}
		}

		// ---- the two faces of one wall ----
		struct Pair { size_t i, j; double d; };
		std::vector<Pair> pairs;
		const double minT = 0.09 * unit, maxT = ( haveFloor ? 0.65 : 0.4 ) * unit; // (without the floor to tell a wall's inside from a gap: thinner only)
		for ( size_t i = 0; i < faces.size(); ++i )
			for ( size_t j = i + 1; j < faces.size(); ++j )
			{
				const Face& p = faces[i];
				const Face& q = faces[j];
				if ( p.alongU != q.alongU ) continue;
				const double d = std::fabs( p.pos - q.pos );
				if ( d < minT || d > maxT ) continue;
				const int oa = std::max( p.ia, q.ia ), ob = std::min( p.ib, q.ib );
				const double overlap = ( ob - oa + 1 ) * cell;
				if ( overlap < std::max( 0.3 * unit, 0.5 * std::min( p.b - p.a, q.b - q.a ) ) ) continue;
				// between them, a cell clear of each: nothing in the cut and no floor - the inside of the wall (a corridor or a gap
				// between two walls has its floor)
				const double lo = std::min( p.pos, q.pos ) + cell, hi = std::max( p.pos, q.pos ) - cell;
				int cells = 0, filled = 0, floored = 0;
				for ( int along = oa; along <= ob; ++along )
					for ( int across = acrossCell( p.alongU, lo ); across <= acrossCell( p.alongU, hi ); ++across )
					{
						const double centre = ( p.alongU ? v0 : u0 ) + ( across + 0.5 ) * cell;
						if ( centre < lo || centre > hi ) continue;
						const long long at = index( p.alongU, along, across );
						++cells;
						filled  += full( at ) ? 1 : 0;
						floored += open( at ) ? 1 : 0;
					}
				if ( cells > 0 && ( filled * 100 > cells * 15 || floored * 100 > cells * 20 ) ) continue;
				pairs.push_back( { i, j, d } );
			}
		std::sort( pairs.begin(), pairs.end(), []( const Pair& a, const Pair& b ) { return a.d < b.d; } );
		std::vector<std::vector<int>> partner( faces.size() );
		for ( size_t i = 0; i < faces.size(); ++i ) partner[i].assign( static_cast<size_t>( std::max( 0, faces[i].ib - faces[i].ia + 1 ) ), -1 );
		for ( const Pair& pr : pairs )
		{
			const Face& p = faces[pr.i];
			const Face& q = faces[pr.j];
			for ( int along = std::max( p.ia, q.ia ); along <= std::min( p.ib, q.ib ); ++along )
			{
				int& a = partner[pr.i][static_cast<size_t>( along - p.ia )];
				int& b = partner[pr.j][static_cast<size_t>( along - q.ia )];
				if ( a < 0 && b < 0 ) { a = static_cast<int>( pr.j ); b = static_cast<int>( pr.i ); }
			}
		}

		// ---- the walls: each piece of a face with one partner along it, or none ----
		struct Piece
		{
			bool   alongU = true;
			double a = 0.0, b = 0.0, centre = 0.0, thick = 0.0;
			size_t face = 0;
			int    other = -1; // the partner face (-1: a face alone)
		};
		std::vector<Piece> pieces;
		for ( size_t i = 0; i < faces.size(); ++i )
		{
			const Face& f = faces[i];
			const std::vector<int>& pt = partner[i];
			if ( pt.empty() )
			{
				pieces.push_back( { f.alongU, f.a, f.b, f.pos, 0.0, i, -1 } );
				continue;
			}
			size_t s = 0;
			while ( s < pt.size() )
			{
				size_t e = s;
				while ( e + 1 < pt.size() && pt[e + 1] == pt[s] ) ++e;
				const double origin = f.alongU ? u0 : v0;
				const double a = s == 0 ? f.a : origin + ( f.ia + static_cast<int>( s ) ) * cell;
				const double b = e + 1 == pt.size() ? f.b : origin + ( f.ia + static_cast<int>( e ) + 1 ) * cell;
				const int    o = pt[s];
				if ( o < 0 ) pieces.push_back( { f.alongU, a, b, f.pos, 0.0, i, -1 } );
				else if ( static_cast<int>( i ) < o )
				{
					const Face& g = faces[static_cast<size_t>( o )];
					// (where the partner's face goes on further than this one's, its own piece left over is taken in below)
					pieces.push_back( { f.alongU, a, b, 0.5 * ( f.pos + g.pos ), std::fabs( f.pos - g.pos ), i, o } );
				}
				s = e + 1;
			}
		}
		// a face's short piece left over at the end of a wall (the outer face of a corner goes on to the corner past the inner
		// one): part of the wall
		std::vector<char> gone( pieces.size(), 0 );
		for ( size_t k = 0; k < pieces.size(); ++k )
		{
			Piece& lone = pieces[k];
			if ( lone.other >= 0 || lone.b - lone.a >= 0.4 * unit ) continue;
			for ( Piece& w : pieces )
			{
				if ( w.other < 0 || w.alongU != lone.alongU || ( w.face != lone.face && static_cast<size_t>( w.other ) != lone.face ) ) continue;
				if ( std::fabs( lone.b - w.a ) <= 1.01 * cell ) { w.a = std::min( w.a, lone.a ); gone[k] = 1; break; }
				if ( std::fabs( lone.a - w.b ) <= 1.01 * cell ) { w.b = std::max( w.b, lone.b ); gone[k] = 1; break; }
			}
		}
		// a face seen alone: its wall on the side with no floor, as thick as the plan's measured walls of its kind (outside or in)
		std::vector<double> outerT, innerT;
		auto outer = [&]( bool alongU, double at )
		{
			return alongU ? std::min( at - extentV0, extentV1 - at ) < 1.0 * unit : std::min( at - extentU0, extentU1 - at ) < 1.0 * unit;
		};
		for ( size_t k = 0; k < pieces.size(); ++k )
			if ( !gone[k] && pieces[k].other >= 0 && pieces[k].b - pieces[k].a >= 0.5 * unit ) ( outer( pieces[k].alongU, pieces[k].centre ) ? outerT : innerT ).push_back( pieces[k].thick );
		auto median = []( std::vector<double> v, double otherwise )
		{
			if ( v.size() < 2 ) return otherwise;
			std::nth_element( v.begin(), v.begin() + v.size() / 2, v.end() );
			return v[v.size() / 2];
		};
		const double outerDefault = median( outerT, 0.25 * unit ), innerDefault = median( innerT, 0.15 * unit );
		// the outside of the building: what the edge of the raster reaches round the walls' cut grown 60 cm (its doors, windows
		// and gaps closed) - a face alone with the outside on one side and the inside on the other has its wall outwards (a facade
		// with furniture along it inside and pavement outside fooled the floor's test: TSS)
		std::vector<unsigned char> outside( N, 0 );
		{
			const std::vector<float>& src = wall;
			std::vector<unsigned char> block( N, 0 );
			{
				std::vector<uint16_t> cnt( N, 0 );
				for ( size_t i = 0; i < src.size() / 2; ++i )
				{
					double u, v;
					int    c, r;
					uvOf( src[2 * i], src[2 * i + 1], u, v );
					if ( cellOf( u, v, c, r ) && cnt[static_cast<size_t>( r ) * cols + c] < 65535 ) ++cnt[static_cast<size_t>( r ) * cols + c];
				}
				for ( size_t i = 0; i < N; ++i ) block[i] = cnt[i] >= m_params.minPoints ? 1 : 0;
			}
			// (grown: a square 60 cm either side, a row then a column at a time)
			const int g = std::max( 1, static_cast<int>( std::round( 0.6 * unit / cell ) ) );
			std::vector<unsigned char> rowsGrown( N, 0 );
			for ( int r = 0; r < rows; ++r )
			{
				int last = -1000000;
				for ( int c = 0; c < cols; ++c ) if ( block[static_cast<size_t>( r ) * cols + c] ) last = c; else if ( c - last <= g ) rowsGrown[static_cast<size_t>( r ) * cols + c] = 1;
				last = 1000000;
				for ( int c = cols - 1; c >= 0; --c ) if ( block[static_cast<size_t>( r ) * cols + c] ) last = c; else if ( last - c <= g ) rowsGrown[static_cast<size_t>( r ) * cols + c] = 1;
				for ( int c = 0; c < cols; ++c ) if ( block[static_cast<size_t>( r ) * cols + c] ) rowsGrown[static_cast<size_t>( r ) * cols + c] = 1;
			}
			std::vector<unsigned char> grown( N, 0 );
			for ( int c = 0; c < cols; ++c )
			{
				int last = -1000000;
				for ( int r = 0; r < rows; ++r ) if ( rowsGrown[static_cast<size_t>( r ) * cols + c] ) last = r; else if ( r - last <= g ) grown[static_cast<size_t>( r ) * cols + c] = 1;
				last = 1000000;
				for ( int r = rows - 1; r >= 0; --r ) if ( rowsGrown[static_cast<size_t>( r ) * cols + c] ) last = r; else if ( last - r <= g ) grown[static_cast<size_t>( r ) * cols + c] = 1;
				for ( int r = 0; r < rows; ++r ) if ( rowsGrown[static_cast<size_t>( r ) * cols + c] ) grown[static_cast<size_t>( r ) * cols + c] = 1;
			}
			std::vector<size_t> queue;
			for ( int r = 0; r < rows; ++r )
				for ( int c = 0; c < cols; ++c )
				{
					const size_t i = static_cast<size_t>( r ) * cols + c;
					if ( ( r == 0 || c == 0 || r + 1 == rows || c + 1 == cols ) && !grown[i] ) { outside[i] = 1; queue.push_back( i ); }
				}
			for ( size_t q = 0; q < queue.size(); ++q )
			{
				const size_t i = queue[q];
				const int    c = static_cast<int>( i % cols ), r = static_cast<int>( i / cols );
				const long long next[4] = { c > 0 ? static_cast<long long>( i ) - 1 : -1, c + 1 < cols ? static_cast<long long>( i ) + 1 : -1,
				                            r > 0 ? static_cast<long long>( i ) - cols : -1, r + 1 < rows ? static_cast<long long>( i ) + cols : -1 };
				for ( long long j : next )
					if ( j >= 0 && !grown[static_cast<size_t>( j )] && !outside[static_cast<size_t>( j )] ) { outside[static_cast<size_t>( j )] = 1; queue.push_back( static_cast<size_t>( j ) ); }
			}
		}
		// (along a face from (ua, va) to (ub, vb), its + side the normal (nu, nv): +1 the outside on its + side and the inside on
		// its -, -1 the other way round, 0 not that)
		auto outwards = [&]( double ua, double va, double ub, double vb, double nu, double nv )
		{
			const double len = std::hypot( ub - ua, vb - va ), off = 0.8 * unit;
			int plusOut = 0, minusOut = 0, n2 = 0;
			for ( double t = 0.0; t <= len; t += 0.25 * unit )
			{
				const double u = ua + ( ub - ua ) * ( len > 0.0 ? t / len : 0.0 ), v = va + ( vb - va ) * ( len > 0.0 ? t / len : 0.0 );
				int c1, r1, c2, r2;
				if ( !cellOf( u + nu * off, v + nv * off, c1, r1 ) || !cellOf( u - nu * off, v - nv * off, c2, r2 ) ) continue;
				const bool po = outside[static_cast<size_t>( r1 ) * cols + c1] != 0, mo = outside[static_cast<size_t>( r2 ) * cols + c2] != 0;
				++n2;
				if ( po && !mo ) ++plusOut;
				if ( mo && !po ) ++minusOut;
			}
			if ( n2 && plusOut * 2 > n2 ) return 1;
			if ( n2 && minusOut * 2 > n2 ) return -1;
			return 0;
		};
		for ( size_t k = 0; k < pieces.size(); ++k )
		{
			Piece& w = pieces[k];
			if ( gone[k] || w.other >= 0 ) continue;
			const Face& f = faces[w.face];
			const bool  isOuter = outer( w.alongU, f.pos );
			const double t = isOuter ? outerDefault : innerDefault;
			// the floor on each side, 5 to 30 cm off the face
			int cells = 0, plus = 0, minus = 0;
			const int mid = acrossCell( w.alongU, f.pos );
			for ( int along = alongCell( w.alongU, w.a + 0.25 * cell ); along <= alongCell( w.alongU, w.b - 0.25 * cell ); ++along )
			{
				++cells;
				bool p = false, m = false;
				for ( int d = 1; d <= 6; ++d )
				{
					p = p || open( index( w.alongU, along, mid + d ) );
					m = m || open( index( w.alongU, along, mid - d ) );
				}
				plus += p ? 1 : 0;
				minus += m ? 1 : 0;
			}
			const double fp = cells ? static_cast<double>( plus ) / cells : 0.0, fm = cells ? static_cast<double>( minus ) / cells : 0.0;
			const double spread = f.hi - f.lo;
			const int    out = w.alongU ? outwards( w.a, f.pos, w.b, f.pos, 0.0, 1.0 ) : outwards( f.pos, w.a, f.pos, w.b, 1.0, 0.0 );
			if ( out != 0 ) { w.centre = f.pos + 0.5 * out * outerDefault; w.thick = outerDefault; } // (a facade: its wall outwards)
			else if ( fp >= 0.2 && fm >= 0.2 && spread >= 0.06 * unit && spread <= 0.2 * unit )
			{
				w.centre = 0.5 * ( f.lo + f.hi ); // (a thin partition, both its faces in one line of the cut)
				w.thick  = spread;
			}
			else if ( fp >= 0.25 && fm <= 0.08 ) { w.centre = f.pos - 0.5 * t; w.thick = t; } // (the room on the + side: the wall goes to the -)
			else if ( fm >= 0.25 && fp <= 0.08 ) { w.centre = f.pos + 0.5 * t; w.thick = t; }
			else if ( fp >= 0.2 && fm >= 0.2 ) { w.thick = std::max( 0.05 * unit, spread ); } // (floor both sides, one face: glass, a board)
			else if ( isOuter )
			{
				// (no floor either side to tell: a facade's wall goes outwards)
				const double mid2 = w.alongU ? 0.5 * ( extentV0 + extentV1 ) : 0.5 * ( extentU0 + extentU1 );
				w.centre = f.pos + ( f.pos > mid2 ? 0.5 : -0.5 ) * t;
				w.thick  = t;
			}
			else w.thick = t;
		}

		// ---- walls at an angle to the plan's two directions (TSS: its east facade 10 degrees off; a corner cut across): found
		// in what of the high cut the walls so far leave unexplained, each fitted to its points - a straight wall along the two
		// directions only drew such a facade as a run drifting 30 cm off it ----
		struct Free
		{
			double th = 0.0, rho = 0.0;  // its line: u cos th + v sin th = rho (grid units)
			double t0 = 0.0, t1 = 0.0;   // along it: t = -u sin th + v cos th
			double thick = 0.0;          // (grid units; 0 a face not yet given its wall)
		};
		std::vector<Free> frees;
		std::vector<PlanLine> freeOpenings;
		if ( useHigh() )
		{
			auto occOf = [&]( const std::vector<float>& pts, int need )
			{
				std::vector<uint16_t> cnt( N, 0 );
				for ( size_t i = 0; i < pts.size() / 2; ++i )
				{
					double u, v;
					int    c, r;
					uvOf( pts[2 * i], pts[2 * i + 1], u, v );
					if ( cellOf( u, v, c, r ) && cnt[static_cast<size_t>( r ) * cols + c] < 65535 ) ++cnt[static_cast<size_t>( r ) * cols + c];
				}
				std::vector<unsigned char> o( N, 0 );
				for ( size_t i = 0; i < N; ++i ) o[i] = cnt[i] >= need ? 1 : 0;
				return o;
			};
			const std::vector<unsigned char> hOcc = occOf( wall, m_params.minPoints ), cOcc = occOf( m_cut, m_params.minPoints ), lOcc = occOf( m_low, 1 );
			auto cellAt = [&]( double u, double v ) -> long long
			{
				int c, r;
				return cellOf( u, v, c, r ) ? static_cast<long long>( r ) * cols + c : -1;
			};
			auto near3 = [&]( const std::vector<unsigned char>& o, double u, double v )
			{
				int c, r;
				if ( !cellOf( u, v, c, r ) ) return false;
				for ( int dr = -1; dr <= 1; ++dr )
					for ( int dc = -1; dc <= 1; ++dc )
					{
						const int cc = c + dc, rr = r + dr;
						if ( cc >= 0 && rr >= 0 && cc < cols && rr < rows && o[static_cast<size_t>( rr ) * cols + cc] ) return true;
					}
				return false;
			};
			// how much of each wall so far has its faces on the high cut (a run standing in for a wall at an angle drifts off it)
			std::vector<double> onHigh( pieces.size(), 0.0 );
			for ( size_t k = 0; k < pieces.size(); ++k )
			{
				if ( gone[k] ) continue;
				const Piece& w = pieces[k];
				int steps = 0, onFace = 0;
				for ( double t = w.a; t <= w.b; t += cell )
				{
					++steps;
					bool face = false;
					for ( double off : { -0.5 * w.thick, 0.5 * w.thick } )
						face = face || near3( hOcc, w.alongU ? t : w.centre + off, w.alongU ? w.centre + off : t );
					onFace += face ? 1 : 0;
				}
				onHigh[k] = steps ? static_cast<double>( onFace ) / steps : 0.0;
			}
			// what the walls so far explain: 12 cm round the band of each one on the high cut
			std::vector<unsigned char> explained( N, 0 );
			for ( size_t k = 0; k < pieces.size(); ++k )
			{
				if ( gone[k] || onHigh[k] < 0.6 ) continue;
				const Piece& w = pieces[k];
				const double h = 0.5 * w.thick + 0.12 * unit;
				for ( int along = alongCell( w.alongU, w.a - 0.12 * unit ); along <= alongCell( w.alongU, w.b + 0.12 * unit ); ++along )
					for ( int across = acrossCell( w.alongU, w.centre - h ); across <= acrossCell( w.alongU, w.centre + h ); ++across )
					{
						const long long i = index( w.alongU, along, across );
						if ( i >= 0 ) explained[static_cast<size_t>( i )] = 1;
					}
			}
			std::vector<std::pair<double, double>> res; // (the unexplained cells' middles)
			for ( int r = 0; r < rows; ++r )
				for ( int c = 0; c < cols; ++c )
				{
					const size_t i = static_cast<size_t>( r ) * cols + c;
					if ( hOcc[i] && !explained[i] ) res.emplace_back( u0 + ( c + 0.5 ) * cell, v0 + ( r + 0.5 ) * cell );
				}
			// the high cut's points by cell, to fit a wall to its own points
			std::vector<unsigned> start( N + 1, 0 ), order;
			{
				std::vector<long long> at( wall.size() / 2, -1 );
				for ( size_t i = 0; i < at.size(); ++i )
				{
					double u, v;
					uvOf( wall[2 * i], wall[2 * i + 1], u, v );
					at[i] = cellAt( u, v );
					if ( at[i] >= 0 ) ++start[static_cast<size_t>( at[i] ) + 1];
				}
				for ( size_t i = 0; i < N; ++i ) start[i + 1] += start[i];
				order.assign( start[N], 0 );
				std::vector<unsigned> fill( start.begin(), start.end() - 1 );
				for ( size_t i = 0; i < at.size(); ++i )
					if ( at[i] >= 0 ) order[fill[static_cast<size_t>( at[i] )]++] = static_cast<unsigned>( i );
			}
			auto pointOn0 = []( const Free& w, double t, double& u, double& v )
			{
				u = w.rho * std::cos( w.th ) - t * std::sin( w.th );
				v = w.rho * std::sin( w.th ) + t * std::cos( w.th );
			};
			if ( res.size() >= 20 && res.size() < 400000 )
			{
				// a Hough transform of the cells, at angles 2 degrees or more off the plan's directions (along them: build()'s)
				const int nTheta = 720;
				std::vector<double> cs( nTheta ), sn( nTheta );
				std::vector<int>    angles;
				for ( int k = 0; k < nTheta; ++k )
				{
					const double th = k * PI / nTheta, m = std::fmod( th, PI / 2.0 );
					cs[k] = std::cos( th ); sn[k] = std::sin( th );
					if ( std::min( m, PI / 2.0 - m ) >= 2.0 * PI / 180.0 ) angles.push_back( k );
				}
				const double rhoBin = 0.025 * unit;
				const double R = std::hypot( std::max( std::fabs( u0 ), std::fabs( u1 ) ), std::max( std::fabs( v0 ), std::fabs( v1 ) ) ) + 1.0 * unit;
				const int nRho = static_cast<int>( 2.0 * R / rhoBin ) + 2;
				std::vector<int> acc( static_cast<size_t>( nTheta ) * nRho, 0 );
				std::vector<char> alive( res.size(), 1 );
				auto vote = [&]( size_t i, int d )
				{
					for ( int k : angles )
					{
						const int b = static_cast<int>( ( res[i].first * cs[k] + res[i].second * sn[k] + R ) / rhoBin );
						if ( b >= 0 && b < nRho ) acc[static_cast<size_t>( k ) * nRho + b] += d;
					}
				};
				for ( size_t i = 0; i < res.size(); ++i ) vote( i, 1 );
				const int minVotes = std::max( 10, static_cast<int>( 1.0 * unit / cell ) ); // (a metre of wall)
				for ( int iter = 0; iter < 40; ++iter )
				{
					size_t bestAt = 0;
					int    votes  = 0;
					for ( int k : angles )
						for ( int b = 1; b + 1 < nRho; ++b )
						{
							const size_t i = static_cast<size_t>( k ) * nRho + b;
							const int    v = acc[i - 1] + acc[i] + acc[i + 1]; // (7.5 cm wide: a face and its noise)
							if ( v > votes ) { votes = v; bestAt = i; }
						}
					if ( votes < minVotes ) break;
					double th = static_cast<double>( bestAt / nRho ) * PI / nTheta;
					double rho = ( static_cast<double>( bestAt % nRho ) + 0.5 ) * rhoBin - R;
					// its cells, along it, in pieces broken where 35 cm have none
					auto cellsOn = [&]( double t, double r, double width )
					{
						std::vector<std::pair<double, size_t>> on;
						for ( size_t i = 0; i < res.size(); ++i )
							if ( alive[i] && std::fabs( res[i].first * std::cos( t ) + res[i].second * std::sin( t ) - r ) <= width )
								on.emplace_back( -res[i].first * std::sin( t ) + res[i].second * std::cos( t ), i );
						std::sort( on.begin(), on.end() );
						return on;
					};
					const std::vector<std::pair<double, size_t>> on = cellsOn( th, rho, 0.05 * unit );
					size_t s = 0;
					while ( s < on.size() )
					{
						size_t e = s;
						while ( e + 1 < on.size() && on[e + 1].first - on[e].first <= 0.35 * unit ) ++e;
						const double len = on[e].first - on[s].first + cell;
						const size_t n2 = e - s + 1;
						if ( len >= 1.0 * unit && n2 * cell >= 0.5 * len )
						{
							// fitted to its points (their middle and main direction): the face where the scan has it
							double mu = 0, mv = 0, suu = 0, svv = 0, suv = 0;
							size_t np = 0;
							const double c0 = std::cos( th ), s0 = std::sin( th );
							for ( size_t q = s; q <= e; ++q )
							{
								const long long ci = cellAt( res[on[q].second].first, res[on[q].second].second );
								if ( ci < 0 ) continue;
								for ( unsigned k = start[static_cast<size_t>( ci )]; k < start[static_cast<size_t>( ci ) + 1]; ++k )
								{
									double u, v;
									uvOf( wall[2 * order[k]], wall[2 * order[k] + 1], u, v );
									if ( std::fabs( u * c0 + v * s0 - rho ) > 0.04 * unit ) continue;
									mu += u; mv += v; ++np;
								}
							}
							if ( np >= 30 )
							{
								mu /= static_cast<double>( np ); mv /= static_cast<double>( np );
								std::vector<double> ts;
								for ( size_t q = s; q <= e; ++q )
								{
									const long long ci = cellAt( res[on[q].second].first, res[on[q].second].second );
									if ( ci < 0 ) continue;
									for ( unsigned k = start[static_cast<size_t>( ci )]; k < start[static_cast<size_t>( ci ) + 1]; ++k )
									{
										double u, v;
										uvOf( wall[2 * order[k]], wall[2 * order[k] + 1], u, v );
										if ( std::fabs( u * c0 + v * s0 - rho ) > 0.04 * unit ) continue;
										suu += ( u - mu ) * ( u - mu ); svv += ( v - mv ) * ( v - mv ); suv += ( u - mu ) * ( v - mv );
									}
								}
								// (the direction of most spread; the normal across it) - a wall's face is thin: its points within
								// 1.6 cm of the line fitted (a tree's crown, a bush fills the 4 cm band)
								const double dir = 0.5 * std::atan2( 2.0 * suv, suu - svv );
								const double lmin = 0.5 * ( suu + svv ) - std::sqrt( 0.25 * ( suu - svv ) * ( suu - svv ) + suv * suv );
								const bool   thin = std::sqrt( std::max( 0.0, lmin ) / static_cast<double>( np ) ) <= 0.016 * unit;
								Free fw;
								fw.th  = dir + PI / 2.0;
								fw.rho = mu * std::cos( fw.th ) + mv * std::sin( fw.th );
								if ( fw.rho < 0.0 ) { fw.th -= PI; fw.rho = -fw.rho; }
								for ( size_t q = s; q <= e; ++q )
								{
									const double u = res[on[q].second].first, v = res[on[q].second].second;
									ts.push_back( -u * std::sin( fw.th ) + v * std::cos( fw.th ) );
								}
								std::sort( ts.begin(), ts.end() );
								fw.t0 = ts.front() - 0.5 * cell;
								fw.t1 = ts.back() + 0.5 * cell;
								// a wall goes from the floor up: the 1.2 m cut has it too, on a quarter of it or more (a duct or a
								// light fitting under the ceiling has nothing under it)
								int steps = 0, seen = 0;
								for ( double t = fw.t0; t <= fw.t1; t += cell )
								{
									const double u = fw.rho * std::cos( fw.th ) - t * std::sin( fw.th ), v = fw.rho * std::sin( fw.th ) + t * std::cos( fw.th );
									++steps;
									seen += near3( cOcc, u, v ) ? 1 : 0;
								}
								// ... and inside the building's walls' extent (not a tree beside it)
								double ua, va, ub, vb;
								pointOn0( fw, fw.t0, ua, va );
								pointOn0( fw, fw.t1, ub, vb );
								const double m3 = 0.3 * unit;
								const bool   within = std::min( { ua, ub } ) >= extentU0 - m3 && std::max( { ua, ub } ) <= extentU1 + m3 &&
								                      std::min( { va, vb } ) >= extentV0 - m3 && std::max( { va, vb } ) <= extentV1 + m3;
								if ( std::getenv( "LCM_PLAN_DEBUG" ) )
								{
									double xa, ya, xb, yb;
									xyOf( ua, va, xa, ya );
									xyOf( ub, vb, xb, yb );
									std::fprintf( stderr, "FREE %.2f,%.2f -> %.2f,%.2f  th %.1f  rms %.3f  seen %d/%d  within %d  thin %d\n", xa, ya, xb, yb,
									              fw.th * 180.0 / PI, std::sqrt( std::max( 0.0, lmin ) / static_cast<double>( np ) ), seen, steps, within ? 1 : 0, thin ? 1 : 0 );
								}
								if ( thin && within && steps && seen * 4 >= steps ) frees.push_back( fw );
							}
						}
						s = e + 1;
					}
					// its cells taken out of the votes (8 cm either side: the face's noise)
					for ( const auto& c : cellsOn( th, rho, 0.08 * unit ) )
						if ( alive[c.second] ) { vote( c.second, -1 ); alive[c.second] = 0; }
				}
			}

			// the two faces of a wall at an angle: parallel, 9 to 65 cm apart, nothing in the cuts between and no floor
			auto pointOn = [&]( const Free& w, double t, double off, double& u, double& v )
			{
				u = ( w.rho + off ) * std::cos( w.th ) - t * std::sin( w.th );
				v = ( w.rho + off ) * std::sin( w.th ) + t * std::cos( w.th );
			};
			std::vector<int> mate( frees.size(), -1 );
			{
				struct FP { size_t i, j; double d; };
				std::vector<FP> fps;
				for ( size_t i = 0; i < frees.size(); ++i )
					for ( size_t j = i + 1; j < frees.size(); ++j )
					{
						const Free& p = frees[i];
						const Free& q = frees[j];
						double dth = std::fmod( std::fabs( p.th - q.th ), PI );
						dth = std::min( dth, PI - dth );
						if ( dth > 1.5 * PI / 180.0 ) continue;
						const bool   same = std::cos( p.th - q.th ) > 0.0;
						const double d    = std::fabs( p.rho - ( same ? q.rho : -q.rho ) );
						if ( d < minT || d > maxT ) continue;
						// (q's along range on p's line)
						const double qa = same ? q.t0 : -q.t1, qb = same ? q.t1 : -q.t0;
						const double oa = std::max( p.t0, qa ), ob = std::min( p.t1, qb );
						if ( ob - oa < std::max( 0.3 * unit, 0.5 * std::min( p.t1 - p.t0, q.t1 - q.t0 ) ) ) continue;
						const double side = ( same ? q.rho : -q.rho ) > p.rho ? 1.0 : -1.0;
						int cells2 = 0, filled2 = 0, floored2 = 0;
						for ( double t = oa; t <= ob; t += cell )
							for ( double off = cell; off <= d - cell; off += cell )
							{
								double u, v;
								pointOn( p, t, side * off, u, v );
								const long long at2 = cellAt( u, v );
								++cells2;
								filled2  += full( at2 ) ? 1 : 0;
								floored2 += open( at2 ) ? 1 : 0;
							}
						if ( std::getenv( "LCM_PLAN_DEBUG" ) )
							std::fprintf( stderr, "PAIR? %zu %zu d %.3f cells %d filled %d floored %d\n", i, j, d, cells2, filled2, floored2 );
						if ( cells2 > 0 && ( filled2 * 100 > cells2 * 15 || floored2 * 100 > cells2 * 20 ) ) continue;
						fps.push_back( { i, j, d } );
					}
				std::sort( fps.begin(), fps.end(), []( const FP& a, const FP& b ) { return a.d < b.d; } );
				for ( const FP& fp : fps )
					if ( mate[fp.i] < 0 && mate[fp.j] < 0 ) { mate[fp.i] = static_cast<int>( fp.j ); mate[fp.j] = static_cast<int>( fp.i ); }
			}
			std::vector<Free> wallsAt; // (each wall at an angle: its middle line, its thickness)
			for ( size_t i = 0; i < frees.size(); ++i )
			{
				Free w = frees[i];
				if ( mate[i] >= 0 )
				{
					if ( mate[i] < static_cast<int>( i ) ) continue;
					const Free&  q    = frees[static_cast<size_t>( mate[i] )];
					const bool   same = std::cos( w.th - q.th ) > 0.0;
					const double qr   = same ? q.rho : -q.rho;
					w.t0    = std::min( w.t0, same ? q.t0 : -q.t1 );
					w.t1    = std::max( w.t1, same ? q.t1 : -q.t0 );
					w.thick = std::fabs( qr - w.rho );
					w.rho   = 0.5 * ( w.rho + qr );
					wallsAt.push_back( w );
					continue;
				}
				// a face alone: its wall on the side with no floor
				int cells2 = 0, plus = 0, minus = 0;
				for ( double t = w.t0; t <= w.t1; t += cell )
				{
					++cells2;
					bool p = false, m = false;
					for ( int d = 1; d <= 6; ++d )
					{
						double u, v;
						pointOn( w, t, d * cell, u, v );
						p = p || open( cellAt( u, v ) );
						pointOn( w, t, -d * cell, u, v );
						m = m || open( cellAt( u, v ) );
					}
					plus += p ? 1 : 0;
					minus += m ? 1 : 0;
				}
				double um, vm;
				pointOn( w, 0.5 * ( w.t0 + w.t1 ), 0.0, um, vm );
				const bool   isOuter = std::min( { um - extentU0, extentU1 - um, vm - extentV0, extentV1 - vm } ) < 1.0 * unit;
				const double t       = isOuter ? outerDefault : innerDefault;
				const double fp = cells2 ? static_cast<double>( plus ) / cells2 : 0.0, fm = cells2 ? static_cast<double>( minus ) / cells2 : 0.0;
				if ( std::getenv( "LCM_PLAN_DEBUG" ) ) std::fprintf( stderr, "ALONE %zu floor + %.2f - %.2f outer %d t %.3f\n", i, fp, fm, isOuter ? 1 : 0, t );
				w.thick = t;
				double ua2, va2, ub2, vb2;
				pointOn( w, w.t0, 0.0, ua2, va2 );
				pointOn( w, w.t1, 0.0, ub2, vb2 );
				const int out = outwards( ua2, va2, ub2, vb2, std::cos( w.th ), std::sin( w.th ) );
				if ( out != 0 ) { w.thick = outerDefault; w.rho += 0.5 * out * outerDefault; } // (a facade: its wall outwards)
				else if ( fp >= 0.25 && fm <= 0.08 ) w.rho -= 0.5 * t;
				else if ( fm >= 0.25 && fp <= 0.08 ) w.rho += 0.5 * t;
				else if ( isOuter )
				{
					// (a facade's wall outwards: away from the plan's middle)
					const double cu = 0.5 * ( extentU0 + extentU1 ), cv = 0.5 * ( extentV0 + extentV1 );
					const double toMiddle = cu * std::cos( w.th ) + cv * std::sin( w.th ) - w.rho;
					w.rho += ( toMiddle > 0.0 ? -0.5 : 0.5 ) * t;
				}
				wallsAt.push_back( w );
			}
			// the walls along the plan's directions that only stood in for one at an angle: their faces not on the high cut,
			// alongside one within 60 cm over half their length
			for ( size_t k = 0; k < pieces.size() && !wallsAt.empty(); ++k )
			{
				if ( gone[k] ) continue;
				const Piece& w = pieces[k];
				int steps = 0, beside = 0;
				for ( double t = w.a; t <= w.b; t += cell )
				{
					++steps;
					const double u = w.alongU ? t : w.centre, v = w.alongU ? w.centre : t;
					for ( const Free& f : wallsAt )
					{
						const double along = -u * std::sin( f.th ) + v * std::cos( f.th );
						if ( std::fabs( u * std::cos( f.th ) + v * std::sin( f.th ) - f.rho ) <= 0.6 * unit && along >= f.t0 - 0.3 * unit && along <= f.t1 + 0.3 * unit )
						{
							++beside;
							break;
						}
					}
				}
				if ( steps && onHigh[k] < 0.5 && beside * 2 >= steps ) gone[k] = 1;
			}
			// the doors and windows in a wall at an angle: gaps in it at 1.2 m (its lintel in the high cut), the wall cut there
			const int jambCells = std::max( 1, static_cast<int>( std::round( 0.3 * unit / cell ) ) );
			const double minOpen = m_params.minOpening * unit, maxOpen = m_params.maxOpening * unit;
			std::vector<Free> cutWalls;
			for ( const Free& w : wallsAt )
			{
				std::vector<double> ts;
				for ( double t = w.t0; t <= w.t1; t += cell ) ts.push_back( t );
				auto cutThere = [&]( double t, bool lowCut )
				{
					for ( double off = -0.5 * w.thick - cell; off <= 0.5 * w.thick + cell; off += cell )
					{
						double u, v;
						pointOn( w, t, off, u, v );
						const long long i = cellAt( u, v );
						if ( i >= 0 && ( lowCut ? lOcc[static_cast<size_t>( i )] : cOcc[static_cast<size_t>( i )] ) ) return true;
					}
					return false;
				};
				double from = w.t0;
				size_t q = 0;
				while ( q < ts.size() )
				{
					if ( cutThere( ts[q], false ) ) { ++q; continue; }
					size_t e = q;
					while ( e + 1 < ts.size() && !cutThere( ts[e + 1], false ) ) ++e;
					const double gap = ( e - q + 1 ) * cell;
					if ( gap >= minOpen && gap <= maxOpen && q >= static_cast<size_t>( jambCells ) && ts.size() - 1 - e >= static_cast<size_t>( jambCells ) )
					{
						int lowSeen = 0;
						for ( size_t z = q; z <= e; ++z ) lowSeen += cutThere( ts[z], true ) ? 1 : 0;
						Free piece = w;
						piece.t0 = from;
						piece.t1 = ts[q];
						cutWalls.push_back( piece );
						PlanLine o;
						double u, v;
						pointOn( w, ts[q], 0.0, u, v );
						xyOf( u, v, o.x0, o.y0 );
						pointOn( w, ts[e] + cell, 0.0, u, v );
						xyOf( u, v, o.x1, o.y1 );
						o.kind  = lowSeen * 5 >= static_cast<int>( e - q + 1 ) * 2 ? 2 : 1;
						o.thick = w.thick / unit;
						freeOpenings.push_back( o );
						from = ts[e] + cell;
					}
					q = e + 1;
				}
				Free last = w;
				last.t0 = from;
				if ( last.t1 - last.t0 >= 0.05 * unit ) cutWalls.push_back( last );
			}
			frees.swap( cutWalls );
		}

		// ---- the plan again: the walls, and the doors and windows on their wall's middle ----
		std::vector<PlanLine> out;
		std::vector<Piece>    walls;
		for ( size_t k = 0; k < pieces.size(); ++k )
		{
			if ( gone[k] || pieces[k].b - pieces[k].a < 0.05 * unit ) continue;
			const Piece& w = pieces[k];
			walls.push_back( w );
			PlanLine l;
			if ( w.alongU ) { xyOf( w.a, w.centre, l.x0, l.y0 ); xyOf( w.b, w.centre, l.x1, l.y1 ); }
			else            { xyOf( w.centre, w.a, l.x0, l.y0 ); xyOf( w.centre, w.b, l.x1, l.y1 ); }
			l.kind  = 0;
			l.thick = w.thick / unit;
			out.push_back( l );
		}
		for ( const Free& w : frees )
		{
			PlanLine l;
			const double c = std::cos( w.th ), sn = std::sin( w.th );
			xyOf( w.rho * c - w.t0 * sn, w.rho * sn + w.t0 * c, l.x0, l.y0 );
			xyOf( w.rho * c - w.t1 * sn, w.rho * sn + w.t1 * c, l.x1, l.y1 );
			l.kind  = 0;
			l.thick = w.thick / unit;
			out.push_back( l );
		}
		for ( PlanLine l : others )
		{
			double ua, va, ub, vb;
			uvOf( l.x0 - m_ox, l.y0 - m_oy, ua, va );
			uvOf( l.x1 - m_ox, l.y1 - m_oy, ub, vb );
			// (one the 1.2 m cut found in a wall at an angle drawn along the plan's directions: that wall's own are below)
			{
				const double um = 0.5 * ( ua + ub ), vm = 0.5 * ( va + vb );
				bool onFree = false;
				for ( const Free& w : frees )
				{
					const double along = -um * std::sin( w.th ) + vm * std::cos( w.th );
					if ( std::fabs( um * std::cos( w.th ) + vm * std::sin( w.th ) - w.rho ) <= 0.35 * unit && along >= w.t0 - 1.5 * unit && along <= w.t1 + 1.5 * unit ) onFree = true;
				}
				if ( onFree ) continue;
			}
			const bool   alongU = std::fabs( ub - ua ) >= std::fabs( vb - va );
			const double fixed = alongU ? 0.5 * ( va + vb ) : 0.5 * ( ua + ub );
			const double a = alongU ? std::min( ua, ub ) : std::min( va, vb ), b = alongU ? std::max( ua, ub ) : std::max( va, vb );
			const Piece* best = nullptr;
			for ( const Piece& w : walls )
			{
				if ( w.alongU != alongU || std::fabs( w.centre - fixed ) > 0.45 * unit ) continue;
				if ( std::fabs( w.b - a ) > 0.3 * unit && std::fabs( w.a - b ) > 0.3 * unit ) continue; // (a wall each side of it)
				if ( !best || std::fabs( w.centre - fixed ) < std::fabs( best->centre - fixed ) ) best = &w;
			}
			if ( best )
			{
				if ( alongU ) { xyOf( a, best->centre, l.x0, l.y0 ); xyOf( b, best->centre, l.x1, l.y1 ); }
				else          { xyOf( best->centre, a, l.x0, l.y0 ); xyOf( best->centre, b, l.x1, l.y1 ); }
				l.thick = best->thick / unit;
			}
			out.push_back( l );
		}
		// ---- the walls tidied on the scan (the user, 5 Nov 2026, on a handheld scan of a shophouse: "fix the walls"): what
		// stands with no floor either side goes (a wall seen through a window, a neighbour's); the two faces of one wall drawn
		// as two walls (their pairing missed) are one; pieces of one wall broken where the high cut has it whole are joined ----
		{
			std::vector<unsigned char> hOcc2( N, 0 );
			for ( size_t i = 0; i < wall.size() / 2; ++i )
			{
				double u, v;
				int    c, r;
				uvOf( wall[2 * i], wall[2 * i + 1], u, v );
				if ( cellOf( u, v, c, r ) ) hOcc2[static_cast<size_t>( r ) * cols + c] = 1;
			}
			auto cellIs = [&]( const std::vector<unsigned char>& o, double u, double v )
			{
				int c, r;
				return cellOf( u, v, c, r ) && o[static_cast<size_t>( r ) * cols + c] != 0;
			};
			struct W { bool axis = false, alongU = true; double ua = 0, va = 0, ub = 0, vb = 0, fixed = 0, a = 0, b = 0, t = 0; };
			auto toW = [&]( const PlanLine& l )
			{
				W w;
				uvOf( l.x0 - m_ox, l.y0 - m_oy, w.ua, w.va );
				uvOf( l.x1 - m_ox, l.y1 - m_oy, w.ub, w.vb );
				const double du = std::fabs( w.ub - w.ua ), dv = std::fabs( w.vb - w.va );
				w.alongU = du >= dv;
				w.axis   = std::min( du, dv ) <= 0.02 * std::max( du, dv );
				w.fixed  = w.alongU ? 0.5 * ( w.va + w.vb ) : 0.5 * ( w.ua + w.ub );
				w.a      = w.alongU ? std::min( w.ua, w.ub ) : std::min( w.va, w.vb );
				w.b      = w.alongU ? std::max( w.ua, w.ub ) : std::max( w.va, w.vb );
				w.t      = l.thick * unit;
				return w;
			};
			std::vector<char> drop( out.size(), 0 );
			// (no floor within 50 cm either side, along nineteen twentieths of it: nothing of a room there)
			if ( haveFloor )
				for ( size_t k = 0; k < out.size(); ++k )
				{
					if ( out[k].kind != 0 ) continue;
					const W      w   = toW( out[k] );
					const double len = std::hypot( w.ub - w.ua, w.vb - w.va );
					if ( len <= 0.0 ) continue;
					const double nu = -( w.vb - w.va ) / len, nv = ( w.ub - w.ua ) / len;
					int steps = 0, plus = 0, minus = 0;
					for ( double s = 0.0; s <= len; s += cell )
					{
						const double u = w.ua + ( w.ub - w.ua ) * s / len, v = w.va + ( w.vb - w.va ) * s / len;
						bool p = false, m = false;
						for ( double off = 0.5 * w.t + cell; off <= 0.5 * w.t + 0.5 * unit; off += cell )
						{
							p = p || cellIs( floor, u + nu * off, v + nv * off );
							m = m || cellIs( floor, u - nu * off, v - nv * off );
						}
						++steps;
						plus += p ? 1 : 0;
						minus += m ? 1 : 0;
					}
					if ( steps && plus * 20 < steps && minus * 20 < steps ) drop[k] = 1;
				}
			// (... unless that would take a quarter of the walls or more: the floor is not in the scan then - its floor cut
			// away, or not seen - and the test tells nothing: "ground floor.las" lost 63 of its 65 m of wall to it)
			{
				double all = 0.0, gone2 = 0.0;
				for ( size_t k = 0; k < out.size(); ++k )
				{
					if ( out[k].kind != 0 ) continue;
					const double len = std::hypot( out[k].x1 - out[k].x0, out[k].y1 - out[k].y0 );
					all += len;
					gone2 += drop[k] ? len : 0.0;
				}
				if ( gone2 > 0.25 * all ) std::fill( drop.begin(), drop.end(), 0 );
			}
			// (two walls along the same way, their bands within 12 cm of each other over half the shorter one: one wall, as
			// thick as the two)
			for ( size_t i = 0; i < out.size(); ++i )
			{
				if ( out[i].kind != 0 || drop[i] ) continue;
				for ( size_t j = i + 1; j < out.size(); ++j )
				{
					if ( out[j].kind != 0 || drop[j] || drop[i] ) continue;
					W p = toW( out[i] ), q = toW( out[j] );
					if ( !p.axis || !q.axis || p.alongU != q.alongU ) continue;
					const double gap = std::fabs( p.fixed - q.fixed ) - 0.5 * ( p.t + q.t );
					const double overlap = std::min( p.b, q.b ) - std::max( p.a, q.a );
					if ( gap > 0.12 * unit || overlap < 0.5 * std::min( p.b - p.a, q.b - q.a ) ) continue;
					const double lo = std::min( p.fixed - 0.5 * p.t, q.fixed - 0.5 * q.t ), hi = std::max( p.fixed + 0.5 * p.t, q.fixed + 0.5 * q.t );
					if ( hi - lo > 0.7 * unit ) continue;
					const double a = std::min( p.a, q.a ), b = std::max( p.b, q.b ), c = 0.5 * ( lo + hi );
					PlanLine l = out[i];
					if ( p.alongU ) { xyOf( a, c, l.x0, l.y0 ); xyOf( b, c, l.x1, l.y1 ); }
					else            { xyOf( c, a, l.x0, l.y0 ); xyOf( c, b, l.x1, l.y1 ); }
					l.thick = ( hi - lo ) / unit;
					out[i]  = l;
					drop[j] = 1;
				}
			}
			// (pieces of one wall - in line within 5 cm, as thick - with up to 1.2 m between them that the high cut has on
			// six tenths of it, and no door or window in it: one)
			for ( bool joined = true; joined; )
			{
				joined = false;
				for ( size_t i = 0; i < out.size() && !joined; ++i )
				{
					if ( out[i].kind != 0 || drop[i] ) continue;
					for ( size_t j = 0; j < out.size() && !joined; ++j )
					{
						if ( j == i || out[j].kind != 0 || drop[j] ) continue;
						W p = toW( out[i] ), q = toW( out[j] );
						if ( !p.axis || !q.axis || p.alongU != q.alongU || std::fabs( p.fixed - q.fixed ) > 0.05 * unit || q.a < p.b ) continue;
						const double gap = q.a - p.b;
						if ( gap > 1.2 * unit ) continue;
						int steps = 0, seen = 0;
						for ( double t = p.b; t <= q.a; t += cell )
						{
							++steps;
							bool any = false;
							for ( double off = -0.5 * p.t - cell; off <= 0.5 * p.t + cell; off += cell )
								any = any || cellIs( hOcc2, p.alongU ? t : p.fixed + off, p.alongU ? p.fixed + off : t );
							seen += any ? 1 : 0;
						}
						if ( steps && seen * 10 < steps * 6 ) continue;
						bool opening = false;
						for ( const PlanLine& o : out )
						{
							if ( o.kind == 0 ) continue;
							const W ow = toW( o );
							const double mid = 0.5 * ( ow.a + ow.b );
							if ( ow.alongU == p.alongU && std::fabs( ow.fixed - p.fixed ) <= 0.3 * unit && mid >= p.b - 0.1 * unit && mid <= q.a + 0.1 * unit ) opening = true;
						}
						if ( opening ) continue;
						PlanLine l = out[i];
						const double c = 0.5 * ( p.fixed + q.fixed );
						if ( p.alongU ) { xyOf( p.a, c, l.x0, l.y0 ); xyOf( q.b, c, l.x1, l.y1 ); }
						else            { xyOf( c, p.a, l.x0, l.y0 ); xyOf( c, q.b, l.x1, l.y1 ); }
						l.thick = 0.5 * ( p.t + q.t ) / unit;
						out[i]  = l;
						drop[j] = 1;
						joined  = true;
					}
				}
			}
			std::vector<PlanLine> kept;
			for ( size_t k = 0; k < out.size(); ++k )
				if ( !drop[k] ) kept.push_back( out[k] );
			out.swap( kept );
		}
		out.insert( out.end(), freeOpenings.begin(), freeOpenings.end() );
		// the walls' ends taken to the middle of the wall across them (they met its face)
		TidyPlan( out, angle, m_params );
		lines.swap( out );
	}

	std::vector<PlanLine> PlanBuilder::build( double& angle ) const
	{
		std::vector<PlanLine> plan;
		angle = 0.0;
		const size_t n = m_cut.size() / 2;
		if ( n < 50 ) return plan;
		const double unit = m_params.unit > 0.0 ? m_params.unit : 1.0;
		const double cell = m_params.cell * unit;

		// the walls: in the high cut when there is one (under the ceiling only the walls go on up - the user, 5 Nov 2026: "the
		// floor plant isnt accurate": the 1.2 m cut's desks, shelves and partitions were drawn as walls), else in the 1.2 m cut
		const bool               high  = useHigh();
		const std::vector<float> standing = high ? standingHigh() : std::vector<float>();
		const std::vector<float>& wall = high ? standing : m_cut;
		const size_t             nw    = wall.size() / 2;

		// ---- the occupied cells of the walls' cut, for finding the main direction ----
		float x0 = std::numeric_limits<float>::max(), y0 = x0, x1 = -x0, y1 = -x0;
		for ( size_t i = 0; i < nw; ++i )
		{
			x0 = std::min( x0, wall[2 * i] ); x1 = std::max( x1, wall[2 * i] );
			y0 = std::min( y0, wall[2 * i + 1] ); y1 = std::max( y1, wall[2 * i + 1] );
		}
		std::vector<std::pair<double, double>> centres;
		{
			std::map<std::pair<int, int>, int> count;
			for ( size_t i = 0; i < nw; ++i )
				++count[{ static_cast<int>( ( wall[2 * i] - x0 ) / cell ), static_cast<int>( ( wall[2 * i + 1] - y0 ) / cell ) }];
			for ( const auto& c : count )
				if ( c.second >= m_params.minPoints ) centres.push_back( { x0 + ( c.first.first + 0.5 ) * cell, y0 + ( c.first.second + 0.5 ) * cell } );
		}
		if ( centres.size() < 20 ) return plan;
		// walls line up: the direction where the cells pile up in the fewest, fullest lines
		auto score = [&]( double a )
		{
			const double ca = std::cos( a ), sa = std::sin( a );
			std::map<long long, int> hu, hv;
			for ( const auto& c : centres )
			{
				++hu[static_cast<long long>( std::floor( ( c.first * ca + c.second * sa ) / cell ) )];
				++hv[static_cast<long long>( std::floor( ( -c.first * sa + c.second * ca ) / cell ) )];
			}
			double sum = 0.0;
			for ( const auto& h : hu ) sum += static_cast<double>( h.second ) * h.second;
			for ( const auto& h : hv ) sum += static_cast<double>( h.second ) * h.second;
			return sum;
		};
		double best = 0.0, bestScore = -1.0;
		for ( int k = 0; k < 180; ++k )
		{
			const double a = k * 0.5 * PI / 180.0;
			const double sc = score( a );
			if ( sc > bestScore ) { bestScore = sc; best = a; }
		}
		for ( int k = -10; k <= 10; ++k )
		{
			const double a = best + k * 0.05 * PI / 180.0;
			const double sc = score( a );
			if ( sc > bestScore ) { bestScore = sc; best = a; }
		}
		while ( best < 0.0 ) best += PI / 2.0;
		while ( best >= PI / 2.0 ) best -= PI / 2.0;
		angle = best;

		// ---- the cut and the low cut on a grid turned to that direction ----
		const double ca = std::cos( best ), sa = std::sin( best );
		double u0 = std::numeric_limits<double>::max(), v0 = u0, u1 = -u0, v1 = -u0;
		for ( const std::vector<float>* pts : { &m_cut, &wall } )
			for ( size_t i = 0; i < pts->size() / 2; ++i )
			{
				const double u = ( *pts )[2 * i] * ca + ( *pts )[2 * i + 1] * sa, v = -( *pts )[2 * i] * sa + ( *pts )[2 * i + 1] * ca;
				u0 = std::min( u0, u ); u1 = std::max( u1, u ); v0 = std::min( v0, v ); v1 = std::max( v1, v );
			}
		const int cols = static_cast<int>( ( u1 - u0 ) / cell ) + 3, rows = static_cast<int>( ( v1 - v0 ) / cell ) + 3;
		if ( static_cast<double>( cols ) * rows > 150.0e6 ) return plan; // over 600 m square at 5 cm: not one building (and 600 MB)
		u0 -= cell; v0 -= cell;
		std::vector<uint16_t> count( static_cast<size_t>( cols ) * rows, 0 );
		std::vector<unsigned char> low( count.size(), 0 );
		auto at = [&]( double x, double y, int& c, int& r ) -> bool
		{
			const double u = x * ca + y * sa, v = -x * sa + y * ca;
			c = static_cast<int>( ( u - u0 ) / cell ); r = static_cast<int>( ( v - v0 ) / cell );
			return c >= 0 && r >= 0 && c < cols && r < rows;
		};
		for ( size_t i = 0; i < n; ++i )
		{
			int c, r;
			if ( at( m_cut[2 * i], m_cut[2 * i + 1], c, r ) )
			{
				uint16_t& v = count[static_cast<size_t>( r ) * cols + c];
				if ( v < 65535 ) ++v;
			}
		}
		for ( size_t i = 0; i < m_low.size() / 2; ++i )
		{
			int c, r;
			if ( at( m_low[2 * i], m_low[2 * i + 1], c, r ) ) low[static_cast<size_t>( r ) * cols + c] = 1;
		}
		// (the 1.2 m cut, for the doors and windows: a gap in a wall there)
		std::vector<unsigned char> cutOcc( count.size(), 0 );
		for ( size_t i = 0; i < count.size(); ++i ) cutOcc[i] = count[i] >= m_params.minPoints ? 1 : 0;
		// the walls' cut
		std::vector<unsigned char> occ;
		if ( !high ) occ = cutOcc;
		else
		{
			std::vector<uint16_t> highCount( count.size(), 0 );
			for ( size_t i = 0; i < nw; ++i )
			{
				int c, r;
				if ( at( wall[2 * i], wall[2 * i + 1], c, r ) && highCount[static_cast<size_t>( r ) * cols + c] < 65535 ) ++highCount[static_cast<size_t>( r ) * cols + c];
			}
			occ.assign( count.size(), 0 );
			for ( size_t i = 0; i < count.size(); ++i ) occ[i] = highCount[i] >= m_params.minPoints ? 1 : 0;
		}

		const int minRun = std::max( 2, static_cast<int>( std::ceil( m_params.minWall * unit / cell ) ) );
		const int join   = std::max( 1, static_cast<int>( std::round( m_params.joinGap * unit / cell ) ) );
		const int minGap = static_cast<int>( std::round( m_params.minOpening * unit / cell ) );
		const int maxGap = static_cast<int>( std::round( m_params.maxOpening * unit / cell ) );

		// ---- runs of wall along each line of the grid, both ways ----
		struct Run { int line, a, b, support; bool across; };
		for ( int across = 0; across < 2; ++across )
		{
			// across = 0: lines of constant column (walls along v); 1: constant row (walls along u)
			const int lines = across ? rows : cols, length = across ? cols : rows;
			auto occAt = [&]( int line, int pos ) -> bool
			{
				if ( line < 0 || line >= lines ) return false;
				const int c = across ? pos : line, r = across ? line : pos;
				return occ[static_cast<size_t>( r ) * cols + c] != 0;
			};
			std::vector<Run> runs;
			for ( int line = 0; line < lines; ++line )
			{
				int start = -1, last = -1, support = 0, gap = 0;
				for ( int pos = 0; pos <= length; ++pos )
				{
					const bool on = pos < length && ( occAt( line - 1, pos ) || occAt( line, pos ) || occAt( line + 1, pos ) );
					if ( on )
					{
						if ( start < 0 ) { start = pos; support = 0; }
						last = pos; gap = 0;
						support += occAt( line, pos ) ? 1 : 0;
					}
					else if ( start >= 0 && ( ++gap > join || pos == length ) )
					{
						if ( last - start + 1 >= minRun ) runs.push_back( { line, start, last, support, across != 0 } );
						start = -1;
					}
				}
			}
			// one face of a wall shows in two or three neighbouring lines: the fullest one stays
			std::sort( runs.begin(), runs.end(), []( const Run& a, const Run& b ) { return a.support > b.support; } );
			std::vector<Run> kept;
			for ( const Run& r : runs )
			{
				// a wall is straight: most of its run lies on one line. A hedge, a tree or a parked car's
				// rounded side spreads over the lines beside it
				if ( r.support * 10 < ( r.b - r.a + 1 ) * 6 ) continue;
				// ... and it is the face of something: open on at least one side (20-40 cm out). In a
				// bush, a stack of goods or a tree both sides are full
				{
					const int near = std::max( 1, static_cast<int>( std::round( 0.2 * unit / cell ) ) );
					const int far  = std::max( near + 1, static_cast<int>( std::round( 0.4 * unit / cell ) ) );
					int sideA = 0, sideB = 0;
					for ( int pos = r.a; pos <= r.b; ++pos )
					{
						bool a = false, b = false;
						for ( int d = near; d <= far; ++d ) { a = a || occAt( r.line + d, pos ); b = b || occAt( r.line - d, pos ); }
						sideA += a ? 1 : 0; sideB += b ? 1 : 0;
					}
					if ( std::min( sideA, sideB ) * 100 > ( r.b - r.a + 1 ) * 35 ) continue;
				}
				bool taken = false;
				for ( const Run& k : kept )
				{
					if ( std::abs( k.line - r.line ) > 2 ) continue;
					const int overlap = std::min( k.b, r.b ) - std::max( k.a, r.a ) + 1;
					if ( overlap > 0 && overlap * 2 >= std::min( k.b - k.a, r.b - r.a ) + 1 ) { taken = true; break; }
				}
				if ( !taken ) kept.push_back( r );
			}
			// pieces of one wall with a short break between them (narrower than any door: a pipe, a
			// column, a scanning shadow) are one wall
			{
				std::sort( kept.begin(), kept.end(), []( const Run& a, const Run& b ) { return a.line != b.line ? a.line < b.line : a.a < b.a; } );
				std::vector<Run> joined;
				for ( const Run& r : kept )
				{
					bool merged = false;
					for ( Run& j : joined )
					{
						if ( std::abs( j.line - r.line ) > 1 ) continue;
						const int gap = std::max( r.a, j.a ) - std::min( r.b, j.b ) - 1;
						if ( gap < minGap )
						{
							if ( r.b - r.a > j.b - j.a ) j.line = r.line;
							j.a = std::min( j.a, r.a ); j.b = std::max( j.b, r.b ); j.support += r.support;
							merged = true;
							break;
						}
					}
					if ( !merged ) joined.push_back( r );
				}
				kept.swap( joined );
			}
			// a wall found in the high cut runs on over its doors and windows (their lintels): each gap in it at 1.2 m - nothing
			// there either side of its line, a jamb of 30 cm or more of wall each side - is one, and the wall is cut there
			std::vector<Run> inWall; // (the openings, as runs: line, first and last cell)
			std::vector<int> inWallKind;
			if ( high )
			{
				const int jamb = std::max( 1, static_cast<int>( std::round( 0.3 * unit / cell ) ) );
				auto cutAt = [&]( int line, int pos, bool lowCut )
				{
					for ( int d = -2; d <= 2; ++d )
					{
						const int l = line + d;
						if ( l < 0 || l >= lines || pos < 0 || pos >= length ) continue;
						const int    c = across ? pos : l, rr = across ? l : pos;
						const size_t i = static_cast<size_t>( rr ) * cols + c;
						if ( lowCut ? low[i] != 0 : cutOcc[i] != 0 ) return true;
					}
					return false;
				};
				std::vector<Run> pieces;
				for ( const Run& r : kept )
				{
					int start = r.a; // (the piece of wall going on)
					int pos   = r.a;
					while ( pos <= r.b )
					{
						if ( cutAt( r.line, pos, false ) ) { ++pos; continue; }
						int end = pos;
						while ( end + 1 <= r.b && !cutAt( r.line, end + 1, false ) ) ++end;
						const int gap = end - pos + 1;
						if ( gap >= minGap && gap <= maxGap && pos - r.a >= jamb && r.b - end >= jamb )
						{
							int lowSeen = 0;
							for ( int q = pos; q <= end; ++q ) lowSeen += cutAt( r.line, q, true ) ? 1 : 0;
							pieces.push_back( { r.line, start, pos - 1, r.support, r.across } );
							inWall.push_back( { r.line, pos, end, 0, r.across } );
							inWallKind.push_back( lowSeen * 5 >= gap * 2 ? 2 : 1 ); // (wall under it on 40%: a window)
							start = end + 1;
						}
						pos = end + 1;
					}
					pieces.push_back( { r.line, start, r.b, r.support, r.across } );
				}
				kept.swap( pieces );
			}
			// walls, and the openings between two runs of the same wall
			auto toWorld = [&]( double linePos, double along, double& x, double& y )
			{
				const double u = across ? u0 + along * cell : u0 + ( linePos + 0.5 ) * cell;
				const double v = across ? v0 + ( linePos + 0.5 ) * cell : v0 + along * cell;
				x = u * ca - v * sa + m_ox;
				y = u * sa + v * ca + m_oy;
			};
			for ( const Run& r : kept )
			{
				PlanLine w;
				toWorld( r.line, r.a, w.x0, w.y0 );
				toWorld( r.line, r.b + 1, w.x1, w.y1 );
				w.kind = 0;
				plan.push_back( w );
			}
			std::sort( kept.begin(), kept.end(), []( const Run& a, const Run& b ) { return a.line != b.line ? a.line < b.line : a.a < b.a; } );
			std::vector<Run> openings;
			for ( size_t k = 0; k < inWall.size(); ++k )
			{
				openings.push_back( inWall[k] );
				PlanLine o;
				toWorld( inWall[k].line, inWall[k].a, o.x0, o.y0 );
				toWorld( inWall[k].line, inWall[k].b + 1, o.x1, o.y1 );
				o.kind = inWallKind[k];
				plan.push_back( o );
			}
			for ( size_t i = 0; i < kept.size(); ++i )
			{
				// the next run along the same wall (its line within two cells)
				const Run* next = nullptr;
				for ( size_t j = 0; j < kept.size(); ++j )
				{
					if ( j == i || std::abs( kept[j].line - kept[i].line ) > 2 || kept[j].a <= kept[i].b ) continue;
					if ( !next || kept[j].a < next->a ) next = &kept[j];
				}
				if ( !next ) continue;
				// a door or a window stands in a wall: a metre of it on both sides
				const int jamb = static_cast<int>( std::round( 1.0 * unit / cell ) );
				if ( kept[i].b - kept[i].a + 1 < jamb || next->b - next->a + 1 < jamb ) continue;
				const int gap = next->a - kept[i].b - 1;
				if ( gap < minGap || gap > maxGap ) continue;
				// nothing at the cut height in the gap, a little either side of the wall line
				const int line = ( kept[i].line + next->line ) / 2;
				int blocked = 0, lowSeen = 0;
				for ( int pos = kept[i].b + 1; pos < next->a; ++pos )
				{
					bool any = false, anyLow = false;
					for ( int d = -2; d <= 2; ++d )
					{
						const int l = line + d;
						if ( l < 0 || l >= lines ) continue;
						const int c = across ? pos : l, rr = across ? l : pos;
						any    = any || occ[static_cast<size_t>( rr ) * cols + c] || cutOcc[static_cast<size_t>( rr ) * cols + c];
						anyLow = anyLow || low[static_cast<size_t>( rr ) * cols + c];
					}
					blocked += any ? 1 : 0;
					lowSeen += anyLow ? 1 : 0;
				}
				if ( blocked * 3 > gap ) continue; // half full: clutter, not an opening
				// the same opening seen in both faces of the wall (or in two lines of one face): once
				bool twice = false;
				for ( const auto& done : openings )
				{
					if ( std::abs( done.line - line ) > static_cast<int>( std::round( 0.5 * unit / cell ) ) ) continue;
					const int overlap = std::min( done.b, next->a - 1 ) - std::max( done.a, kept[i].b + 1 ) + 1;
					if ( overlap * 2 >= gap ) { twice = true; break; }
				}
				if ( twice ) continue;
				openings.push_back( { line, kept[i].b + 1, next->a - 1, 0, across != 0 } );
				PlanLine o;
				toWorld( line, kept[i].b + 1, o.x0, o.y0 );
				toWorld( line, next->a, o.x1, o.y1 );
				o.kind = ( lowSeen * 5 >= gap * 2 ) ? 2 : 1; // wall under it on 40%: a window
				plan.push_back( o );
			}
		}
		// short walls on their own (bits of trees, shelves, a parked car) go: a wall under 1.5 m stays
		// when it touches a longer one - the corner of a room, a door's jamb
		{
			const double longWall = 1.5 * unit, touch = 0.5 * unit;
			auto length = []( const PlanLine& l ) { return std::hypot( l.x1 - l.x0, l.y1 - l.y0 ); };
			auto distToSegment = []( double px, double py, const PlanLine& l )
			{
				const double dx = l.x1 - l.x0, dy = l.y1 - l.y0, len2 = dx * dx + dy * dy;
				const double t = len2 > 0.0 ? std::max( 0.0, std::min( 1.0, ( ( px - l.x0 ) * dx + ( py - l.y0 ) * dy ) / len2 ) ) : 0.0;
				return std::hypot( px - ( l.x0 + t * dx ), py - ( l.y0 + t * dy ) );
			};
			std::vector<PlanLine> keptLines;
			for ( size_t i = 0; i < plan.size(); ++i )
			{
				const PlanLine& l = plan[i];
				if ( l.kind != 0 || length( l ) >= longWall ) { keptLines.push_back( l ); continue; }
				bool touches = false;
				for ( size_t j = 0; j < plan.size() && !touches; ++j )
				{
					const PlanLine& m = plan[j];
					if ( j == i || m.kind != 0 || length( m ) < longWall ) continue;
					touches = distToSegment( l.x0, l.y0, m ) <= touch || distToSegment( l.x1, l.y1, m ) <= touch;
				}
				if ( touches ) keptLines.push_back( l );
			}
			plan.swap( keptLines );
		}
		TidyPlan( plan, best, m_params );
		return plan;
	}

	// ==================================================================
	// Tidy plans and rooms
	// ==================================================================

	namespace
	{
		//! A plan line in the plan's own frame: along u (horizontal) or along v, at 'fixed', from a to b
		struct Seg
		{
			bool   horiz = true;
			double fixed = 0.0, a = 0.0, b = 0.0;
			int    kind = 0;
			double thick = 0.0; //!< m (PlanLine::thick)
		};

		struct Frame
		{
			double ca = 1.0, sa = 0.0, ox = 0.0, oy = 0.0;
			void toUV( double x, double y, double& u, double& v ) const
			{
				x -= ox; y -= oy;
				u = x * ca + y * sa;
				v = -x * sa + y * ca;
			}
			void toXY( double u, double v, double& x, double& y ) const
			{
				x = u * ca - v * sa + ox;
				y = u * sa + v * ca + oy;
			}
		};

		Frame frameOf( const std::vector<PlanLine>& lines, double angle )
		{
			Frame f;
			f.ca = std::cos( angle ); f.sa = std::sin( angle );
			if ( !lines.empty() ) { f.ox = lines.front().x0; f.oy = lines.front().y0; }
			return f;
		}

		Seg toSeg( const PlanLine& l, const Frame& f )
		{
			double u0, v0, u1, v1;
			f.toUV( l.x0, l.y0, u0, v0 );
			f.toUV( l.x1, l.y1, u1, v1 );
			Seg s;
			s.kind  = l.kind;
			s.thick = l.thick;
			s.horiz = std::fabs( u1 - u0 ) >= std::fabs( v1 - v0 );
			s.fixed = s.horiz ? 0.5 * ( v0 + v1 ) : 0.5 * ( u0 + u1 );
			s.a     = s.horiz ? std::min( u0, u1 ) : std::min( v0, v1 );
			s.b     = s.horiz ? std::max( u0, u1 ) : std::max( v0, v1 );
			return s;
		}

		//! A line at an angle to the plan's two directions (more than about a degree off them): a wall at an angle, as
		//! PlanBuilder::measure finds them - not a Seg
		bool atAngle( const PlanLine& l, const Frame& f )
		{
			double u0, v0, u1, v1;
			f.toUV( l.x0, l.y0, u0, v0 );
			f.toUV( l.x1, l.y1, u1, v1 );
			const double du = std::fabs( u1 - u0 ), dv = std::fabs( v1 - v0 );
			return std::min( du, dv ) > 0.02 * std::max( du, dv );
		}

		PlanLine toLine( const Seg& s, const Frame& f )
		{
			PlanLine l;
			l.kind  = s.kind;
			l.thick = s.thick;
			if ( s.horiz ) { f.toXY( s.a, s.fixed, l.x0, l.y0 ); f.toXY( s.b, s.fixed, l.x1, l.y1 ); }
			else           { f.toXY( s.fixed, s.a, l.x0, l.y0 ); f.toXY( s.fixed, s.b, l.x1, l.y1 ); }
			return l;
		}
	}

	void TidyPlan( std::vector<PlanLine>& lines, double angle, const PlanParams& params )
	{
		if ( lines.size() < 2 ) return;
		const double unit = params.unit > 0.0 ? params.unit : 1.0;
		const double snap = 0.45 * unit, same = 0.03 * unit, touch = 0.05 * unit, shortest = 0.1 * unit;
		const Frame  f    = frameOf( lines, angle );
		std::vector<Seg> segs;
		std::vector<PlanLine> angled; // (walls at an angle, and their doors: kept as they are)
		segs.reserve( lines.size() );
		for ( const PlanLine& l : lines )
		{
			if ( atAngle( l, f ) ) angled.push_back( l );
			else segs.push_back( toSeg( l, f ) );
		}

		// wall ends taken to the wall across them (twice: a corner made by one end can serve the next)
		for ( int pass = 0; pass < 2; ++pass )
		{
			for ( size_t i = 0; i < segs.size(); ++i )
			{
				if ( segs[i].kind != 0 ) continue;
				for ( int end = 0; end < 2; ++end )
				{
					Seg&         s     = segs[i];
					const double value = end == 0 ? s.a : s.b;
					size_t best = segs.size();
					double bestD = snap, bestOut = 0.0;
					for ( size_t j = 0; j < segs.size(); ++j )
					{
						const Seg& p = segs[j];
						if ( j == i || p.kind != 0 || p.horiz == s.horiz ) continue;
						const double d   = std::fabs( p.fixed - value );
						const double out = std::max( 0.0, std::max( p.a - s.fixed, s.fixed - p.b ) ); // how far s's line misses p
						if ( d > snap || out > snap ) continue;
						// the nearest; a wall it meets inside beats one it would have to reach past the end of
						if ( best == segs.size() || out < bestOut - 1.0e-9 || ( std::fabs( out - bestOut ) < 1.0e-9 && d < bestD ) )
						{
							best = j; bestD = d; bestOut = out;
						}
					}
					if ( best == segs.size() ) continue;
					const double target = segs[best].fixed;
					const double na = end == 0 ? target : s.a, nb = end == 0 ? s.b : target;
					if ( nb - na < shortest ) continue; // would flip or vanish
					s.a = na; s.b = nb;
					Seg& p = segs[best];
					if ( s.fixed < p.a ) p.a = s.fixed; // an L corner: the other wall is taken to it too
					if ( s.fixed > p.b ) p.b = s.fixed;
				}
			}
		}

		// pieces of one wall that now meet are one wall
		std::vector<Seg> walls, others;
		for ( const Seg& s : segs ) ( s.kind == 0 ? walls : others ).push_back( s );
		std::sort( walls.begin(), walls.end(), []( const Seg& x, const Seg& y )
		           { return x.horiz != y.horiz ? x.horiz < y.horiz : ( x.fixed != y.fixed ? x.fixed < y.fixed : x.a < y.a ); } );
		std::vector<Seg> merged;
		for ( const Seg& w : walls )
		{
			bool joined = false;
			for ( Seg& m : merged )
			{
				if ( m.horiz != w.horiz || std::fabs( m.fixed - w.fixed ) > same ) continue;
				if ( w.a > m.b + touch || w.b < m.a - touch ) continue;
				const double lm = m.b - m.a, lw = w.b - w.a;
				m.fixed = ( m.fixed * lm + w.fixed * lw ) / std::max( 1.0e-9, lm + lw );
				m.thick = ( m.thick > 0.0 && w.thick > 0.0 ) ? ( m.thick * lm + w.thick * lw ) / std::max( 1.0e-9, lm + lw ) : std::max( m.thick, w.thick );
				m.a = std::min( m.a, w.a ); m.b = std::max( m.b, w.b );
				joined = true;
				break;
			}
			if ( !joined ) merged.push_back( w );
		}
		// a wall's end within 45 cm of a wall at an angle taken to it (where its line meets that wall's)
		for ( Seg& w : merged )
			for ( int end = 0; end < 2; ++end )
			{
				double& value = end == 0 ? w.a : w.b;
				double  best = snap, to = value;
				for ( const PlanLine& g : angled )
				{
					if ( g.kind != 0 ) continue;
					double pu, pv, qu, qv;
					f.toUV( g.x0, g.y0, pu, pv );
					f.toUV( g.x1, g.y1, qu, qv );
					const double dFixed = w.horiz ? qv - pv : qu - pu; // (how the angled wall goes across the line of w)
					if ( std::fabs( dFixed ) < 1e-9 ) continue;
					const double lambda = ( w.fixed - ( w.horiz ? pv : pu ) ) / dFixed;
					const double len = std::hypot( qu - pu, qv - pv ), slack = len > 0.0 ? 0.3 * unit / len : 0.0;
					if ( lambda < -slack || lambda > 1.0 + slack ) continue;
					const double at = w.horiz ? pu + lambda * ( qu - pu ) : pv + lambda * ( qv - pv );
					if ( std::fabs( at - value ) < best ) { best = std::fabs( at - value ); to = at; }
				}
				if ( ( end == 0 ? w.b - to : to - w.a ) >= shortest ) value = to;
			}
		lines.clear();
		for ( const Seg& s : merged ) lines.push_back( toLine( s, f ) );
		for ( const Seg& s : others ) lines.push_back( toLine( s, f ) );
		lines.insert( lines.end(), angled.begin(), angled.end() );
	}

	std::vector<PlanRoom> FindRooms( const std::vector<PlanLine>& lines, double angle, const PlanParams& params, double minArea, double maxArea )
	{
		std::vector<PlanRoom> rooms;
		if ( lines.size() < 3 ) return rooms;
		const double unit  = params.unit > 0.0 ? params.unit : 1.0;
		const double cell  = 0.1 * unit;
		const int    half  = 2; // walls drawn 2 cells (20 cm) to each side: closes gaps up to about 30 cm, and the room is
		                        // grown back by the same afterwards, to the wall faces
		const Frame  f     = frameOf( lines, angle );
		std::vector<Seg> segs;
		struct Angled { double pu, pv, qu, qv, thick; }; // (a wall at an angle, in the frame)
		std::vector<Angled> angled;
		double u0 = std::numeric_limits<double>::max(), v0 = u0, u1 = -u0, v1 = -u0;
		for ( const PlanLine& l : lines )
		{
			if ( atAngle( l, f ) )
			{
				Angled g;
				f.toUV( l.x0, l.y0, g.pu, g.pv );
				f.toUV( l.x1, l.y1, g.qu, g.qv );
				g.thick = l.thick;
				angled.push_back( g );
				u0 = std::min( { u0, g.pu, g.qu } ); u1 = std::max( { u1, g.pu, g.qu } );
				v0 = std::min( { v0, g.pv, g.qv } ); v1 = std::max( { v1, g.pv, g.qv } );
				continue;
			}
			const Seg s = toSeg( l, f );
			segs.push_back( s );
			const double su0 = s.horiz ? s.a : s.fixed, su1 = s.horiz ? s.b : s.fixed;
			const double sv0 = s.horiz ? s.fixed : s.a, sv1 = s.horiz ? s.fixed : s.b;
			u0 = std::min( u0, su0 ); u1 = std::max( u1, su1 ); v0 = std::min( v0, sv0 ); v1 = std::max( v1, sv1 );
		}
		// for the rooms only (not drawn): pieces of one wall up to 1.5 m apart are taken as joined (furniture or
		// a cupboard hid the wall), and a wall end up to 1.2 m short of a wall across it as reaching it
		{
			const double sameLine = 0.15 * unit, bridge = 1.5 * unit, reach = 1.2 * unit;
			const size_t original = segs.size();
			for ( size_t i = 0; i < original; ++i )
			{
				const Seg si = segs[i];
				if ( si.kind != 0 ) continue;
				// the nearest piece further along the same line
				size_t next = original;
				for ( size_t j = 0; j < original; ++j )
				{
					const Seg& sj = segs[j];
					if ( j == i || sj.kind != 0 || sj.horiz != si.horiz || std::fabs( sj.fixed - si.fixed ) > sameLine || sj.a <= si.b ) continue;
					if ( next == original || sj.a < segs[next].a ) next = j;
				}
				if ( next != original && segs[next].a - si.b <= bridge )
				{
					Seg g = si;
					g.a = si.b; g.b = segs[next].a; g.fixed = 0.5 * ( si.fixed + segs[next].fixed ); g.kind = 3;
					segs.push_back( g );
				}
				for ( int end = 0; end < 2; ++end )
				{
					const double value = end == 0 ? si.a : si.b;
					double bestD = reach + 1.0;
					for ( size_t j = 0; j < original; ++j )
					{
						const Seg& p = segs[j];
						if ( p.kind != 0 || p.horiz == si.horiz || si.fixed < p.a - 0.05 * unit || si.fixed > p.b + 0.05 * unit ) continue;
						const double d = end == 0 ? value - p.fixed : p.fixed - value; // ahead of the end
						if ( d > 0.0 && d <= reach && d < bestD ) bestD = d;
					}
					if ( bestD <= reach )
					{
						Seg g = si;
						g.kind = 3;
						if ( end == 0 ) { g.b = si.a; g.a = si.a - bestD; } else { g.a = si.b; g.b = si.b + bestD; }
						segs.push_back( g );
					}
				}
			}
		}
		const int margin = 10;
		u0 -= margin * cell; v0 -= margin * cell;
		const int cols = static_cast<int>( ( u1 - u0 ) / cell ) + 2 * margin + 1, rows = static_cast<int>( ( v1 - v0 ) / cell ) + 2 * margin + 1;
		if ( static_cast<double>( cols ) * rows > 60.0e6 ) return rooms; // over 750 m square at 10 cm
		std::vector<unsigned char> grid( static_cast<size_t>( cols ) * rows, 0 ); // 1 wall, 2 outside, 3+ visited
		auto cellOf = [&]( double value, double origin ) { return static_cast<int>( std::floor( ( value - origin ) / cell ) ); };
		for ( const Seg& s : segs )
		{
			// (a measured wall: from its faces - its line is its middle - so that the room grown back ends at them)
			const double faceOff = 0.5 * s.thick * unit;
			const int c0 = cellOf( ( s.horiz ? s.a : s.fixed - faceOff ), u0 ) - half;
			const int c1 = cellOf( ( s.horiz ? s.b : s.fixed + faceOff ), u0 ) + half;
			const int r0 = cellOf( ( s.horiz ? s.fixed - faceOff : s.a ), v0 ) - half;
			const int r1 = cellOf( ( s.horiz ? s.fixed + faceOff : s.b ), v0 ) + half;
			for ( int r = std::max( 0, r0 ); r <= std::min( rows - 1, r1 ); ++r )
				for ( int c = std::max( 0, c0 ); c <= std::min( cols - 1, c1 ); ++c ) grid[static_cast<size_t>( r ) * cols + c] = 1;
		}
		// the walls at an angle: along their line, as wide as they are and the 2 cells either side
		for ( const Angled& g : angled )
		{
			const double len   = std::hypot( g.qu - g.pu, g.qv - g.pv );
			const int    steps = std::max( 1, static_cast<int>( len / ( 0.5 * cell ) ) );
			const int    rad   = half + static_cast<int>( std::ceil( 0.5 * g.thick * unit / cell ) );
			for ( int k = 0; k <= steps; ++k )
			{
				const int c = cellOf( g.pu + ( g.qu - g.pu ) * k / steps, u0 ), r = cellOf( g.pv + ( g.qv - g.pv ) * k / steps, v0 );
				for ( int dr = -rad; dr <= rad; ++dr )
					for ( int dc = -rad; dc <= rad; ++dc )
					{
						if ( dr * dr + dc * dc > rad * rad ) continue;
						const int rr = r + dr, cc = c + dc;
						if ( rr >= 0 && cc >= 0 && rr < rows && cc < cols ) grid[static_cast<size_t>( rr ) * cols + cc] = 1;
					}
			}
		}
		// the outside: everything reached from the border
		std::vector<size_t> stack;
		auto flood = [&]( size_t start, unsigned char mark, std::vector<size_t>* members )
		{
			stack.assign( 1, start );
			grid[start] = mark;
			while ( !stack.empty() )
			{
				const size_t i = stack.back(); stack.pop_back();
				if ( members ) members->push_back( i );
				const int c = static_cast<int>( i % cols ), r = static_cast<int>( i / cols );
				const int dc[4] = { 1, -1, 0, 0 }, dr[4] = { 0, 0, 1, -1 };
				for ( int k = 0; k < 4; ++k )
				{
					const int cc = c + dc[k], rr = r + dr[k];
					if ( cc < 0 || rr < 0 || cc >= cols || rr >= rows ) continue;
					const size_t j = static_cast<size_t>( rr ) * cols + cc;
					if ( grid[j] == 0 ) { grid[j] = mark; stack.push_back( j ); }
				}
			}
		};
		for ( int c = 0; c < cols; ++c ) { if ( !grid[c] ) flood( static_cast<size_t>( c ), 2, nullptr ); if ( !grid[static_cast<size_t>( rows - 1 ) * cols + c] ) flood( static_cast<size_t>( rows - 1 ) * cols + c, 2, nullptr ); }
		for ( int r = 0; r < rows; ++r ) { if ( !grid[static_cast<size_t>( r ) * cols] ) flood( static_cast<size_t>( r ) * cols, 2, nullptr ); if ( !grid[static_cast<size_t>( r ) * cols + cols - 1] ) flood( static_cast<size_t>( r ) * cols + cols - 1, 2, nullptr ); }

		// the spaces left: rooms
		const double cellArea = cell * cell;
		for ( size_t s = 0; s < grid.size(); ++s )
		{
			if ( grid[s] != 0 ) continue;
			std::vector<size_t> members;
			flood( s, 3, &members );
			int c0 = cols, r0 = rows, c1 = -1, r1 = -1;
			for ( size_t i : members )
			{
				const int c = static_cast<int>( i % cols ), r = static_cast<int>( i / cols );
				c0 = std::min( c0, c ); c1 = std::max( c1, c ); r0 = std::min( r0, r ); r1 = std::max( r1, r );
			}
			// grown back to the wall faces
			c0 -= half; r0 -= half; c1 += half; r1 += half;
			const int w = c1 - c0 + 1, h = r1 - r0 + 1;
			std::vector<unsigned char> mask( static_cast<size_t>( w ) * h, 0 ), grown( mask.size(), 0 );
			for ( size_t i : members ) mask[static_cast<size_t>( static_cast<int>( i / cols ) - r0 ) * w + ( static_cast<int>( i % cols ) - c0 )] = 1;
			for ( int r = 0; r < h; ++r )
				for ( int c = 0; c < w; ++c )
				{
					if ( !mask[static_cast<size_t>( r ) * w + c] ) continue;
					for ( int dr = -half; dr <= half; ++dr )
						for ( int dc = -half; dc <= half; ++dc )
						{
							const int rr = r + dr, cc = c + dc;
							if ( rr >= 0 && cc >= 0 && rr < h && cc < w ) grown[static_cast<size_t>( rr ) * w + cc] = 1;
						}
				}
			size_t count = 0;
			for ( unsigned char g : grown ) count += g;
			const double area = count * cellArea;
			if ( area < minArea * unit * unit || area > maxArea * unit * unit ) continue;
			PlanRoom room;
			room.area = area;
			// its outline, each side put on the face of the wall it runs along (the user, 5 Nov 2026: "make sure the accuracy of
			// floor plan and the calculation for floorplan is ACCURACY ASF" - on the 10 cm raster a side was up to 10 cm off the
			// wall's face, a room's area a few per cent): the room's size and area wall face to wall face
			{
				std::vector<std::pair<double, double>> corner; // (u, v)
				for ( const auto& p : outerBoundary( grown, w, h ) ) corner.emplace_back( u0 + ( c0 + p.first ) * cell, v0 + ( r0 + p.second ) * cell );
				const size_t nc = corner.size();
				bool snapped = nc >= 4 && nc % 2 == 0;
				std::vector<double> side( nc, 0.0 ); // each side's v (along u) or u (along v)
				std::vector<char>   alongU( nc, 0 );
				for ( size_t k = 0; k < nc && snapped; ++k )
				{
					const auto& a = corner[k];
					const auto& b = corner[( k + 1 ) % nc];
					alongU[k] = std::fabs( b.second - a.second ) < 1e-9 ? 1 : 0;
					if ( !alongU[k] && std::fabs( b.first - a.first ) > 1e-9 ) { snapped = false; break; }
					const double fixed = alongU[k] ? a.second : a.first;
					const double lo = alongU[k] ? std::min( a.first, b.first ) : std::min( a.second, b.second );
					const double hi = alongU[k] ? std::max( a.first, b.first ) : std::max( a.second, b.second );
					side[k] = fixed;
					double bestD = 0.15 * unit;
					for ( const Seg& s : segs )
					{
						if ( s.horiz != ( alongU[k] != 0 ) ) continue;
						const double half = 0.5 * s.thick * unit;
						const double overlap = std::min( hi, s.b + half ) - std::max( lo, s.a - half );
						if ( overlap < std::min( 0.3 * unit, 0.5 * ( hi - lo ) ) ) continue;
						for ( double face : { s.fixed - half, s.fixed + half } )
						{
							const double d = std::fabs( face - fixed );
							if ( d < bestD ) { bestD = d; side[k] = face; }
							if ( half <= 0.0 ) break;
						}
					}
				}
				for ( size_t k = 0; k + 1 < nc && snapped; ++k )
					if ( alongU[k] == alongU[k + 1] ) snapped = false; // (not a side and a side across in turn)
				std::vector<std::pair<double, double>> moved( nc );
				if ( snapped )
				{
					// each corner where its two sides meet, and no side turned round or gone
					for ( size_t k = 0; k < nc; ++k )
					{
						const size_t prev = ( k + nc - 1 ) % nc;
						moved[k] = alongU[k] ? std::make_pair( side[prev], side[k] ) : std::make_pair( side[k], side[prev] );
					}
					for ( size_t k = 0; k < nc && snapped; ++k )
					{
						const auto& a0 = corner[k];
						const auto& b0 = corner[( k + 1 ) % nc];
						const auto& a1 = moved[k];
						const auto& b1 = moved[( k + 1 ) % nc];
						const double before = alongU[k] ? b0.first - a0.first : b0.second - a0.second;
						const double after  = alongU[k] ? b1.first - a1.first : b1.second - a1.second;
						if ( before * after <= 0.0 || std::fabs( after ) < 0.02 * unit ) snapped = false;
					}
				}
				const std::vector<std::pair<double, double>>& ring = snapped ? moved : corner;
				double twice = 0.0;
				for ( size_t k = 0; k < ring.size(); ++k )
					twice += ring[k].first * ring[( k + 1 ) % ring.size()].second - ring[( k + 1 ) % ring.size()].first * ring[k].second;
				const double exact = 0.5 * std::fabs( twice );
				if ( snapped && exact > 0.75 * area && exact < 1.25 * area ) room.area = exact;
				else if ( snapped ) snapped = false;
				for ( const auto& c : ( snapped ? moved : corner ) )
				{
					double x, y;
					f.toXY( c.first, c.second, x, y );
					room.outline.push_back( x );
					room.outline.push_back( y );
				}
			}
			// the label: the room's cell furthest from its edge
			std::vector<int> dist( mask.size(), 0 );
			for ( int r = 0; r < h; ++r )
				for ( int c = 0; c < w; ++c )
				{
					const size_t i = static_cast<size_t>( r ) * w + c;
					if ( !mask[i] ) continue;
					const int up = r > 0 ? dist[i - w] : 0, left = c > 0 ? dist[i - 1] : 0;
					dist[i] = std::min( up, left ) + 1;
				}
			int best = -1; size_t bestI = 0;
			for ( int r = h - 1; r >= 0; --r )
				for ( int c = w - 1; c >= 0; --c )
				{
					const size_t i = static_cast<size_t>( r ) * w + c;
					if ( !mask[i] ) continue;
					const int down = r + 1 < h ? dist[i + w] : 0, right = c + 1 < w ? dist[i + 1] : 0;
					dist[i] = std::min( dist[i], std::min( down, right ) + 1 );
					if ( dist[i] > best ) { best = dist[i]; bestI = i; }
				}
			f.toXY( u0 + ( c0 + static_cast<double>( bestI % w ) + 0.5 ) * cell, v0 + ( r0 + static_cast<double>( bestI / w ) + 0.5 ) * cell, room.cx, room.cy );
			rooms.push_back( std::move( room ) );
		}
		std::sort( rooms.begin(), rooms.end(), []( const PlanRoom& a, const PlanRoom& b ) { return a.area > b.area; } );
		return rooms;
	}

	// ==================================================================
	// Furniture: what stands on a floor inside the building
	// ==================================================================

	const char* PlanObjectName( int kind )
	{
		switch ( kind )
		{
			case 1: return "chair";
			case 2: return "table";
			case 3: return "cabinet";
			case 4: return "sofa";
			case 5: return "stool";
			default: return "object";
		}
	}

	FurnitureFinder::FurnitureFinder( const FurnitureParams& params, double minX, double minY, double maxX, double maxY, double floorZ, double topZ )
		: m_params( params )
	{
		const double u = m_params.unit > 0.0 ? m_params.unit : 1.0;
		m_params.unit  = u;
		const double w = std::max( 0.0, maxX - minX ) / u, h = std::max( 0.0, maxY - minY ) / u; // m
		const double cell = std::max( m_params.cell, std::sqrt( w * h / 8.0e6 ) );           // (at most about 8 million cells)
		m_cs     = cell * u;
		m_coarse = std::max( 1.0 * u, 4.0 * m_cs ); // (the ceiling is judged on squares of a metre)
		m_ox     = minX;
		m_oy     = minY;
		m_floor  = floorZ;
		m_storey = std::max( 0.0, ( topZ - floorZ ) / u );
		m_cols   = std::max( 1, static_cast<int>( ( maxX - minX ) / m_cs ) + 1 );
		m_rows   = std::max( 1, static_cast<int>( ( maxY - minY ) / m_cs ) + 1 );
		m_ccols  = std::max( 1, static_cast<int>( ( maxX - minX ) / m_coarse ) + 1 );
		m_crows  = std::max( 1, static_cast<int>( ( maxY - minY ) / m_coarse ) + 1 );
		m_low.assign( static_cast<size_t>( m_cols ) * m_rows, NaN );
		m_bins.assign( m_low.size(), 0 );
	}

	// heights in 10 cm bins from 1 m under the floor to 5.4 m over it, one bit each
	static const double kBinFrom = -1.0, kBin = 0.1;

	void FurnitureFinder::add( double x, double y, double z )
	{
		const double hm = ( z - m_floor ) / m_params.unit; // metres above the floor found for the level
		if ( hm < kBinFrom || hm >= kBinFrom + 64 * kBin || hm > m_storey + 0.5 ) return;
		const int cx = static_cast<int>( ( x - m_ox ) / m_cs ), cy = static_cast<int>( ( y - m_oy ) / m_cs );
		if ( cx < 0 || cy < 0 || cx >= m_cols || cy >= m_rows ) return;
		const size_t c = static_cast<size_t>( cy ) * m_cols + cx;
		float& low = m_low[c];
		if ( std::isnan( low ) || hm < low ) low = static_cast<float>( hm );
		m_bins[c] |= uint64_t( 1 ) << static_cast<int>( ( hm - kBinFrom ) / kBin );
	}

	size_t FurnitureFinder::squareOf( size_t c ) const
	{
		const int x = static_cast<int>( c % m_cols ), y = static_cast<int>( c / m_cols );
		const int gx = std::min( m_ccols - 1, static_cast<int>( ( x + 0.5 ) * m_cs / m_coarse ) );
		const int gy = std::min( m_crows - 1, static_cast<int>( ( y + 0.5 ) * m_cs / m_coarse ) );
		return static_cast<size_t>( gy ) * m_ccols + gx;
	}

	void FurnitureFinder::prepare()
	{
		if ( m_prepared ) return;
		m_prepared = true;
		const size_t n = m_low.size();
		const double u = m_params.unit;
		auto at = [&]( int x, int y ) { return static_cast<size_t>( y ) * m_cols + x; };
		// ---- the floor under every spot: one storey's floor is not one height (the TSS ground floor: its corridor 15 cm up,
		// a raised part 1.25 m up - measured from one height, both came out as "furniture" the size of the room). On squares
		// of 25 cm (a thinly scanned floor leaves the 5 cm cells half empty), each square's lowest point; floor patches are
		// the smooth surfaces of 3 m2 or more (squares changing by under 5 cm from one to the next: a floor seen between
		// chair legs belongs to it, a table top or a step does not); every other square takes the height of the nearest
		// patch (a cabinet stands on the floor beside it)
		const double fc = std::max( 0.25 * u, m_cs );
		const int fcols = std::max( 1, static_cast<int>( m_cols * m_cs / fc ) + 1 ), frows = std::max( 1, static_cast<int>( m_rows * m_cs / fc ) + 1 );
		auto squareFloorOf = [&]( size_t c )
		{
			const int x = static_cast<int>( c % m_cols ), y = static_cast<int>( c / m_cols );
			const int gx = std::min( fcols - 1, static_cast<int>( ( x + 0.5 ) * m_cs / fc ) );
			const int gy = std::min( frows - 1, static_cast<int>( ( y + 0.5 ) * m_cs / fc ) );
			return static_cast<size_t>( gy ) * fcols + gx;
		};
		const size_t fn = static_cast<size_t>( fcols ) * frows;
		std::vector<float> squareLow( fn, NaN );
		for ( size_t c = 0; c < n; ++c )
		{
			if ( std::isnan( m_low[c] ) ) continue;
			float& v = squareLow[squareFloorOf( c )];
			if ( std::isnan( v ) || m_low[c] < v ) v = m_low[c];
		}
		std::vector<float> squareFloor( fn, 0.0f ); // metres from the level's floor
		{
			std::vector<int> patch( fn, 0 );
			std::vector<size_t> queue, sizes( 1, 0 );
			int count = 0;
			for ( size_t s = 0; s < fn; ++s )
			{
				if ( std::isnan( squareLow[s] ) || patch[s] ) continue;
				++count;
				patch[s] = count;
				queue.assign( 1, s );
				for ( size_t head = 0; head < queue.size(); ++head )
				{
					const size_t c = queue[head];
					const int x = static_cast<int>( c % fcols ), y = static_cast<int>( c / fcols );
					for ( int dy = -1; dy <= 1; ++dy )
						for ( int dx = -1; dx <= 1; ++dx )
						{
							const int xx = x + dx, yy = y + dy;
							if ( xx < 0 || yy < 0 || xx >= fcols || yy >= frows ) continue;
							const size_t q = static_cast<size_t>( yy ) * fcols + xx;
							if ( patch[q] || std::isnan( squareLow[q] ) || std::fabs( squareLow[q] - squareLow[c] ) > 0.05f ) continue;
							patch[q] = count;
							queue.push_back( q );
						}
				}
				sizes.push_back( queue.size() );
			}
			const double floorSquares = 3.0 * u * u / ( fc * fc );
			std::vector<unsigned char> reached( fn, 0 );
			queue.clear();
			for ( size_t s = 0; s < fn; ++s )
			{
				if ( patch[s] && static_cast<double>( sizes[static_cast<size_t>( patch[s] )] ) >= floorSquares )
				{
					squareFloor[s] = squareLow[s];
					reached[s] = 1;
					queue.push_back( s );
				}
			}
			for ( size_t head = 0; head < queue.size(); ++head )
			{
				const size_t c = queue[head];
				const int x = static_cast<int>( c % fcols ), y = static_cast<int>( c / fcols );
				for ( int dy = -1; dy <= 1; ++dy )
					for ( int dx = -1; dx <= 1; ++dx )
					{
						const int xx = x + dx, yy = y + dy;
						if ( xx < 0 || yy < 0 || xx >= fcols || yy >= frows ) continue;
						const size_t q = static_cast<size_t>( yy ) * fcols + xx;
						if ( reached[q] ) continue;
						reached[q] = 1;
						squareFloor[q] = squareFloor[c];
						queue.push_back( q );
					}
			}
		}
		std::vector<float> floorAt( n, 0.0f );
		for ( size_t c = 0; c < n; ++c ) floorAt[c] = squareFloor[squareFloorOf( c )];

		// ---- each spot, from the floor under it: the top of what stands there (up to the tallest furniture), something just
		// above that (a wall or a column going on up), and a ceiling over it: the lowest thing 2 m or more up is a thin
		// surface - at most 3 of the ten 10 cm bins from it a metre up have points (a tree's crown has leaves all through
		// it, a wall goes on up; the TSS yard's plants under its trees came out as furniture "under a ceiling")
		m_top.assign( n, NaN );
		m_tall.assign( n, 0 );
		m_upper.assign( n, 0 );
		std::vector<float>& top = m_top;
		std::vector<unsigned char>& tall = m_tall;
		std::vector<unsigned char> high( n, 0 );
		for ( size_t c = 0; c < n; ++c )
		{
			const uint64_t bins = m_bins[c];
			if ( !bins ) continue;
			const double f = floorAt[c];
			int lowestHigh = -1;
			for ( int b = 63; b >= 0; --b )
			{
				if ( !( bins & ( uint64_t( 1 ) << b ) ) ) continue;
				const double from = kBinFrom + b * kBin - f; // the bin's bottom, above the floor here
				if ( from >= 2.0 ) lowestHigh = b;
				if ( from >= m_params.maxHeight ) m_upper[c] = 1; // (something past the tallest furniture: a wall going on up)
				if ( from >= m_params.maxHeight && from < m_params.maxHeight + 0.3 ) tall[c] = 1;
				if ( from >= 0.1 && from < m_params.maxHeight && std::isnan( top[c] ) ) top[c] = static_cast<float>( from + 0.5 * kBin );
			}
			if ( lowestHigh >= 0 )
			{
				int filled = 0;
				for ( int b = lowestHigh; b < std::min( 64, lowestHigh + 10 ); ++b ) filled += ( bins >> b ) & 1u;
				high[c] = filled <= 3 ? 1 : 0;
			}
		}

		// the ceiling, on squares of a metre: covered when half of the square has a ceiling over it (a ceiling covers all of
		// it; outside the building's walls nothing is under its ceiling)
		m_covered.assign( static_cast<size_t>( m_ccols ) * m_crows, 0 );
		{
			std::vector<unsigned> highCells( m_covered.size(), 0 ), allCells( m_covered.size(), 0 );
			for ( size_t c = 0; c < n; ++c )
			{
				const size_t g = squareOf( c );
				++allCells[g];
				if ( high[c] ) ++highCells[g];
			}
			for ( size_t g = 0; g < m_covered.size(); ++g ) m_covered[g] = ( allCells[g] > 0 && 2 * highCells[g] >= allCells[g] ) ? 1 : 0;
		}
	}

	std::vector<unsigned char> FurnitureFinder::standAlone( const std::vector<PlanLine>& lines )
	{
		prepare();
		std::vector<unsigned char> result( lines.size(), 0 );
		const double u = m_params.unit;
		auto cellAt = [&]( double x, double y ) -> long long
		{
			const int cx = static_cast<int>( std::floor( ( x - m_ox ) / m_cs ) ), cy = static_cast<int>( std::floor( ( y - m_oy ) / m_cs ) );
			if ( cx < 0 || cy < 0 || cx >= m_cols || cy >= m_rows ) return -1;
			return static_cast<long long>( cy ) * m_cols + cx;
		};
		for ( size_t i = 0; i < lines.size(); ++i )
		{
			const PlanLine& l = lines[i];
			if ( l.kind != 0 ) continue;
			const double dx = l.x1 - l.x0, dy = l.y1 - l.y0, len = std::hypot( dx, dy );
			if ( len <= 0.0 ) continue;
			const double nx = -dy / len, ny = dx / len;
			const int steps = std::max( 2, static_cast<int>( len / m_cs ) );
			int samples = 0, up = 0, open = 0;
			for ( int s = 0; s <= steps; ++s )
			{
				const double t = static_cast<double>( s ) / steps;
				const double px = l.x0 + t * dx, py = l.y0 + t * dy;
				// the wall itself (within 15 cm across it): does it go on up past the tallest furniture?
				bool any = false, goesUp = false;
				for ( double off : { -0.15, -0.075, 0.0, 0.075, 0.15 } )
				{
					const long long c = cellAt( px + off * u * nx, py + off * u * ny );
					if ( c < 0 ) continue;
					if ( m_bins[static_cast<size_t>( c )] ) any = true;
					if ( m_upper[static_cast<size_t>( c )] ) goesUp = true;
				}
				if ( !any ) continue;
				++samples;
				if ( goesUp ) ++up;
				// a ceiling a metre off on either side?
				bool roofed = false;
				for ( double off : { -1.0, 1.0 } )
				{
					const long long c = cellAt( px + off * u * nx, py + off * u * ny );
					if ( c >= 0 && m_covered[squareOf( static_cast<size_t>( c ) )] ) roofed = true;
				}
				if ( !roofed ) ++open;
			}
			// low (under a third of it goes on up) and under the open sky on both sides (four places in five)
			if ( samples >= 3 && 3 * up < samples && 5 * open >= 4 * samples ) result[i] = 1;
		}
		return result;
	}

	std::vector<PlanObject> FurnitureFinder::finish( const std::vector<PlanLine>& walls )
	{
		prepare();
		std::vector<PlanObject> result;
		const size_t n     = m_low.size();
		const double u     = m_params.unit;
		const double cellM = m_cs / u;
		const std::vector<float>&         top     = m_top;
		const std::vector<unsigned char>& tall    = m_tall;
		const std::vector<unsigned char>& covered = m_covered;
		auto at = [&]( int x, int y ) { return static_cast<size_t>( y ) * m_cols + x; };
		auto morph = [&]( const std::vector<unsigned char>& mask, bool grow )
		{
			std::vector<unsigned char> out( mask.size(), 0 );
			for ( int y = 0; y < m_rows; ++y )
			{
				for ( int x = 0; x < m_cols; ++x )
				{
					bool any = false, all = true;
					for ( int dy = -1; dy <= 1; ++dy )
					{
						for ( int dx = -1; dx <= 1; ++dx )
						{
							const int  xx = x + dx, yy = y + dy;
							const bool v  = xx >= 0 && yy >= 0 && xx < m_cols && yy < m_rows && mask[at( xx, yy )];
							any = any || v;
							all = all && v;
						}
					}
					out[at( x, y )] = ( grow ? any : all ) ? 1 : 0;
				}
			}
			return out;
		};

		// the walls: what goes on up (and a cell round it), and what stands within 'wallGap' of the plan's wall lines
		std::vector<unsigned char> blocked = morph( tall, true );
		const double reach = m_params.wallGap * u + 0.5 * m_cs;
		for ( const PlanLine& line : walls )
		{
			if ( line.kind != 0 ) continue;
			const int x0 = std::max( 0, static_cast<int>( std::floor( ( std::min( line.x0, line.x1 ) - reach - m_ox ) / m_cs ) ) );
			const int x1 = std::min( m_cols - 1, static_cast<int>( std::floor( ( std::max( line.x0, line.x1 ) + reach - m_ox ) / m_cs ) ) );
			const int y0 = std::max( 0, static_cast<int>( std::floor( ( std::min( line.y0, line.y1 ) - reach - m_oy ) / m_cs ) ) );
			const int y1 = std::min( m_rows - 1, static_cast<int>( std::floor( ( std::max( line.y0, line.y1 ) + reach - m_oy ) / m_cs ) ) );
			const double dx = line.x1 - line.x0, dy = line.y1 - line.y0, l2 = dx * dx + dy * dy;
			for ( int y = y0; y <= y1; ++y )
			{
				for ( int x = x0; x <= x1; ++x )
				{
					const double px = m_ox + ( x + 0.5 ) * m_cs, py = m_oy + ( y + 0.5 ) * m_cs;
					const double t  = l2 > 0.0 ? std::max( 0.0, std::min( 1.0, ( ( px - line.x0 ) * dx + ( py - line.y0 ) * dy ) / l2 ) ) : 0.0;
					if ( std::hypot( line.x0 + t * dx - px, line.y0 + t * dy - py ) <= reach ) blocked[at( x, y )] = 1;
				}
			}
		}

		// what stands on the floor (10 cm up or more) and is not wall, joined across a gap of a cell (a chair's legs, its seat)
		std::vector<unsigned char> in( n, 0 );
		for ( size_t c = 0; c < n; ++c ) in[c] = ( !std::isnan( top[c] ) && !blocked[c] ) ? 1 : 0;
		std::vector<unsigned char> joined = morph( morph( in, true ), false );
		for ( size_t c = 0; c < n; ++c ) if ( blocked[c] ) joined[c] = 0; // (never across a wall)

		// one piece: its height, a ceiling over it, its rectangle, what it probably is
		auto measure = [&]( const std::vector<size_t>& cells )
		{
			const double area = static_cast<double>( cells.size() ) * cellM * cellM;
			if ( area < m_params.minArea || area > m_params.maxArea ) return;
			std::vector<float> tops;
			size_t coveredCells = 0;
			std::map<int, std::pair<int, int>> rowSpan; // row -> first and last cell
			for ( size_t c : cells )
			{
				const int x = static_cast<int>( c % m_cols ), y = static_cast<int>( c / m_cols );
				if ( in[c] ) tops.push_back( top[c] );
				auto span = rowSpan.find( y );
				if ( span == rowSpan.end() ) rowSpan[y] = { x, x };
				else { span->second.first = std::min( span->second.first, x ); span->second.second = std::max( span->second.second, x ); }
				if ( covered[squareOf( c )] ) ++coveredCells;
			}
			if ( tops.size() < 3 ) return;
			std::sort( tops.begin(), tops.end() );
			// (the top of nine cells in ten: a stray point does not count)
			const double height = tops[static_cast<size_t>( 0.9 * static_cast<double>( tops.size() - 1 ) )];
			if ( height < m_params.minHeight ) return;
			if ( 2 * coveredCells < cells.size() ) return; // under the open sky: a car, a bin in the yard, the facade from outside
			size_t flat = 0; // its top: how much of it lies within 8 cm of its height (a table top, a cabinet's)
			for ( float t : tops ) if ( std::fabs( t - height ) <= 0.08 ) ++flat;
			const double flatShare = static_cast<double>( flat ) / static_cast<double>( tops.size() );

			// round it: the convex hull of its cells (the outer corners of each row) and the smallest rectangle on it
			std::vector<std::pair<double, double>> pts;
			for ( const auto& row : rowSpan )
			{
				const double ya = m_oy + row.first * m_cs, yb = ya + m_cs;
				const double xa = m_ox + row.second.first * m_cs, xb = m_ox + ( row.second.second + 1 ) * m_cs;
				pts.push_back( { xa, ya } ); pts.push_back( { xa, yb } ); pts.push_back( { xb, ya } ); pts.push_back( { xb, yb } );
			}
			std::sort( pts.begin(), pts.end() );
			pts.erase( std::unique( pts.begin(), pts.end() ), pts.end() );
			auto cross = []( const std::pair<double, double>& o, const std::pair<double, double>& a, const std::pair<double, double>& b )
			{ return ( a.first - o.first ) * ( b.second - o.second ) - ( a.second - o.second ) * ( b.first - o.first ); };
			std::vector<std::pair<double, double>> hull( 2 * pts.size() );
			size_t k = 0;
			for ( size_t i = 0; i < pts.size(); ++i )
			{
				while ( k >= 2 && cross( hull[k - 2], hull[k - 1], pts[i] ) <= 0.0 ) --k;
				hull[k++] = pts[i];
			}
			for ( size_t i = pts.size() - 1, t = k + 1; i > 0; --i )
			{
				while ( k >= t && cross( hull[k - 2], hull[k - 1], pts[i - 1] ) <= 0.0 ) --k;
				hull[k++] = pts[i - 1];
			}
			hull.resize( k > 1 ? k - 1 : k );
			if ( hull.size() < 3 ) return;
			double bestArea = std::numeric_limits<double>::max(), bw = 0.0, bd = 0.0;
			std::vector<double> rect;
			for ( size_t i = 0; i < hull.size(); ++i )
			{
				const auto& a = hull[i];
				const auto& b = hull[( i + 1 ) % hull.size()];
				const double len = std::hypot( b.first - a.first, b.second - a.second );
				if ( len <= 0.0 ) continue;
				const double ux = ( b.first - a.first ) / len, uy = ( b.second - a.second ) / len;
				double u0 = std::numeric_limits<double>::max(), u1 = -u0, v0 = u0, v1 = -u0;
				for ( const auto& p : hull )
				{
					const double pu = p.first * ux + p.second * uy, pv = -p.first * uy + p.second * ux;
					u0 = std::min( u0, pu ); u1 = std::max( u1, pu ); v0 = std::min( v0, pv ); v1 = std::max( v1, pv );
				}
				const double ra = ( u1 - u0 ) * ( v1 - v0 );
				if ( ra < bestArea )
				{
					bestArea = ra;
					bw = u1 - u0;
					bd = v1 - v0;
					rect.clear();
					for ( const auto& uv : { std::make_pair( u0, v0 ), std::make_pair( u1, v0 ), std::make_pair( u1, v1 ), std::make_pair( u0, v1 ) } )
					{
						rect.push_back( uv.first * ux - uv.second * uy );
						rect.push_back( uv.first * uy + uv.second * ux );
					}
				}
			}
			if ( rect.empty() || bestArea <= 0.0 ) return;
			const double fill = area * u * u / bestArea;

			PlanObject o;
			o.width  = std::max( bw, bd ) / u;
			o.depth  = std::min( bw, bd ) / u;
			o.height = height;
			o.area   = area;
			o.cx     = 0.25 * ( rect[0] + rect[2] + rect[4] + rect[6] );
			o.cy     = 0.25 * ( rect[1] + rect[3] + rect[5] + rect[7] );
			// a strip along a wall (a window sill, a railing, the foot of a facade) or a scatter of points is not furniture
			if ( o.depth < 0.2 && o.width >= 0.5 ) return;
			if ( fill < 0.35 ) return;
			// nor is what reaches the tallest furniture's height (a plant, a tree in a covered yard, a partition: they go on
			// up - a wardrobe stops at about 2 m), nor a lump of 3 m2 standing taller than a table (the TSS ground floor:
			// 3 x 3 m "cabinets" 2.2 m tall were the plants of its covered yard)
			if ( height > m_params.maxHeight - 0.15 ) return;
			if ( area > 3.0 && height > 1.3 ) return;
			// its rectangle, as furniture is drawn on a plan (the outline round it came out as blobs: what the scanner saw of
			// a chair or a desk from one side is a ragged part of it)
			o.outline = rect;
			// what it probably is, from its size and height
			if ( height >= 1.3 )                                            o.kind = 3; // a cabinet, a shelf, a wardrobe
			else if ( o.width <= 0.9 && height >= 0.6 )                     o.kind = flatShare >= 0.6 ? 2 : 1; // a small table (flat on top) or a chair
			else if ( o.width <= 0.6 )                                      o.kind = 5; // a stool, a low box
			else if ( height >= 0.6 && height <= 0.95 && flatShare >= 0.5 ) o.kind = 2; // a table, a desk
			else if ( o.width >= 1.0 && height >= 0.35 && height < 1.1 )    o.kind = 4; // a sofa, a bench
			else                                                            o.kind = 0;
			result.push_back( std::move( o ) );
		};

		// a lump of 'fromArea' m2 or more (things standing against each other) is pulled apart where its parts touch
		// narrowly: shrunk by 'shrink' m, what falls apart is grown back into it, each part a piece of its own (chairs at a
		// table, boxes in a row)
		auto split = [&]( const std::vector<size_t>& cells, std::vector<std::vector<size_t>>& parts, double shrink, double fromArea )
		{
			parts.clear();
			if ( static_cast<double>( cells.size() ) * cellM * cellM < fromArea )
			{
				parts.push_back( cells );
				return;
			}
			int bx0 = std::numeric_limits<int>::max(), by0 = bx0, bx1 = -1, by1 = -1;
			for ( size_t c : cells )
			{
				const int x = static_cast<int>( c % m_cols ), y = static_cast<int>( c / m_cols );
				bx0 = std::min( bx0, x ); bx1 = std::max( bx1, x ); by0 = std::min( by0, y ); by1 = std::max( by1, y );
			}
			const int w = bx1 - bx0 + 1, h = by1 - by0 + 1;
			auto local = [&]( size_t c ) { return static_cast<size_t>( static_cast<int>( c / m_cols ) - by0 ) * w + ( static_cast<int>( c % m_cols ) - bx0 ); };
			std::vector<unsigned char> mask( static_cast<size_t>( w ) * h, 0 );
			for ( size_t c : cells ) mask[local( c )] = 1;
			std::vector<unsigned char> core( mask );
			const int r = std::max( 1, static_cast<int>( std::lround( shrink / cellM ) ) );
			for ( int pass = 0; pass < r; ++pass )
			{
				std::vector<unsigned char> shrunk( core.size(), 0 );
				for ( int y = 0; y < h; ++y )
				{
					for ( int x = 0; x < w; ++x )
					{
						bool all = true;
						for ( int dy = -1; dy <= 1 && all; ++dy )
							for ( int dx = -1; dx <= 1 && all; ++dx )
							{
								const int xx = x + dx, yy = y + dy;
								all = xx >= 0 && yy >= 0 && xx < w && yy < h && core[static_cast<size_t>( yy ) * w + xx];
							}
						shrunk[static_cast<size_t>( y ) * w + x] = all ? 1 : 0;
					}
				}
				core.swap( shrunk );
			}
			std::vector<int> part( core.size(), 0 );
			std::vector<size_t> queue;
			int count = 0;
			for ( size_t s = 0; s < core.size(); ++s )
			{
				if ( !core[s] || part[s] ) continue;
				++count;
				part[s] = count;
				queue.assign( 1, s );
				for ( size_t head = 0; head < queue.size(); ++head )
				{
					const int x = static_cast<int>( queue[head] % w ), y = static_cast<int>( queue[head] / w );
					for ( int dy = -1; dy <= 1; ++dy )
						for ( int dx = -1; dx <= 1; ++dx )
						{
							const int xx = x + dx, yy = y + dy;
							if ( xx < 0 || yy < 0 || xx >= w || yy >= h ) continue;
							const size_t q = static_cast<size_t>( yy ) * w + xx;
							if ( core[q] && !part[q] ) { part[q] = count; queue.push_back( q ); }
						}
				}
			}
			if ( count < 2 )
			{
				parts.push_back( cells );
				return;
			}
			// grown back from every part at once, within the lump
			queue.clear();
			for ( size_t s = 0; s < part.size(); ++s ) if ( part[s] ) queue.push_back( s );
			for ( size_t head = 0; head < queue.size(); ++head )
			{
				const int x = static_cast<int>( queue[head] % w ), y = static_cast<int>( queue[head] / w );
				for ( int dy = -1; dy <= 1; ++dy )
					for ( int dx = -1; dx <= 1; ++dx )
					{
						const int xx = x + dx, yy = y + dy;
						if ( xx < 0 || yy < 0 || xx >= w || yy >= h ) continue;
						const size_t q = static_cast<size_t>( yy ) * w + xx;
						if ( mask[q] && !part[q] ) { part[q] = part[queue[head]]; queue.push_back( q ); }
					}
			}
			parts.assign( static_cast<size_t>( count ), {} );
			for ( size_t c : cells )
			{
				const int p = part[local( c )];
				if ( p > 0 ) parts[static_cast<size_t>( p ) - 1].push_back( c );
			}
		};

		// each lump of what stands on the floor, pulled apart into its pieces
		std::vector<int>    label( n, 0 );
		std::vector<size_t> stack, members;
		std::vector<std::vector<size_t>> parts;
		int next = 0;
		for ( size_t start = 0; start < n; ++start )
		{
			if ( !joined[start] || label[start] ) continue;
			++next;
			members.clear();
			stack.assign( 1, start );
			label[start] = next;
			while ( !stack.empty() )
			{
				const size_t c = stack.back();
				stack.pop_back();
				members.push_back( c );
				const int x = static_cast<int>( c % m_cols ), y = static_cast<int>( c / m_cols );
				for ( int dy = -1; dy <= 1; ++dy )
				{
					for ( int dx = -1; dx <= 1; ++dx )
					{
						const int xx = x + dx, yy = y + dy;
						if ( xx < 0 || yy < 0 || xx >= m_cols || yy >= m_rows ) continue;
						const size_t q = at( xx, yy );
						if ( joined[q] && !label[q] )
						{
							label[q] = next;
							stack.push_back( q );
						}
					}
				}
			}
			if ( static_cast<double>( members.size() ) * cellM * cellM < m_params.minArea ) continue;
			split( members, parts, 0.1, 1.5 );
			for ( const std::vector<size_t>& piece : parts )
			{
				// (still a lump of 3 m2 or more: pulled apart again, harder)
				std::vector<std::vector<size_t>> pieces;
				split( piece, pieces, 0.2, 3.0 );
				for ( const std::vector<size_t>& p : pieces ) measure( p );
			}
		}
		std::sort( result.begin(), result.end(), []( const PlanObject& a, const PlanObject& b ) { return a.area > b.area; } );
		return result;
	}

	// ==================================================================
	// Changes between two scans
	// ==================================================================

	const char* ChangeKindName( int kind )
	{
		switch ( kind )
		{
			case 1: return "new building or structure";
			case 2: return "building or structure removed";
			case 3: return "vegetation grown or planted";
			case 4: return "vegetation cut or removed";
			case 5: return "ground raised (fill, stockpile)";
			case 6: return "ground lowered (cut, excavation)";
			case 7: return "vehicle or small object";
			default: return "other change";
		}
	}

	ChangeFinder::ChangeFinder( const ChangeParams& params, double minX, double minY, double maxX, double maxY )
		: m_params( params )
		, m_ox( minX )
		, m_oy( minY )
	{
		const double unit = params.unit > 0.0 ? params.unit : 1.0;
		m_cell = std::max( 0.05, params.cell ) * unit;
		m_cols = std::max( 1, static_cast<int>( ( maxX - minX ) / m_cell ) + 1 );
		m_rows = std::max( 1, static_cast<int>( ( maxY - minY ) / m_cell ) + 1 );
		const size_t cells = static_cast<size_t>( m_cols ) * m_rows;
		m_before.assign( cells, NaN );
		m_after.assign( cells, NaN );
		m_beforeLow.assign( cells, NaN );
		m_afterLow.assign( cells, NaN );
	}

	void ChangeFinder::addBefore( double x, double y, double z )
	{
		const int c = static_cast<int>( ( x - m_ox ) / m_cell ), r = static_cast<int>( ( y - m_oy ) / m_cell );
		if ( c < 0 || r < 0 || c >= m_cols || r >= m_rows ) return;
		const size_t i = static_cast<size_t>( r ) * m_cols + c;
		if ( std::isnan( m_before[i] ) || z > m_before[i] ) m_before[i] = static_cast<float>( z );
		if ( std::isnan( m_beforeLow[i] ) || z < m_beforeLow[i] ) m_beforeLow[i] = static_cast<float>( z );
	}

	void ChangeFinder::addAfter( double x, double y, double z )
	{
		const int c = static_cast<int>( ( x - m_ox ) / m_cell ), r = static_cast<int>( ( y - m_oy ) / m_cell );
		if ( c < 0 || r < 0 || c >= m_cols || r >= m_rows ) return;
		const size_t i = static_cast<size_t>( r ) * m_cols + c;
		if ( std::isnan( m_after[i] ) || z > m_after[i] ) m_after[i] = static_cast<float>( z );
		if ( std::isnan( m_afterLow[i] ) || z < m_afterLow[i] ) m_afterLow[i] = static_cast<float>( z );
	}

	std::vector<ChangeArea> ChangeFinder::finish( bool removeShift, double& shift, double& noise, double& threshold )
	{
		std::vector<ChangeArea> areas;
		const double unit = m_params.unit > 0.0 ? m_params.unit : 1.0;
		const size_t cells = m_before.size();
		m_diff.assign( cells, NaN );
		// most of a site does not change, so the middle of all the differences is the offset between the
		// scans (0, or a few metres when one is on another height datum); unchanged = within 1 m of it
		std::vector<double> all;
		for ( size_t i = 0; i < cells; ++i )
		{
			if ( std::isnan( m_before[i] ) || std::isnan( m_after[i] ) ) continue;
			m_diff[i] = m_after[i] - m_before[i];
			all.push_back( m_diff[i] );
		}
		const double middle = median( all );
		std::vector<double>().swap( all );
		std::vector<double> stable;
		for ( size_t i = 0; i < cells; ++i )
		{
			if ( !std::isnan( m_diff[i] ) && std::fabs( m_diff[i] - middle ) < 1.0 * unit ) stable.push_back( m_diff[i] );
		}
		shift = 0.0; noise = 0.0;
		if ( stable.size() < 50 ) { threshold = std::max( m_params.threshold, 0.3 ) * unit; return areas; }
		shift = median( stable );
		if ( removeShift )
		{
			for ( float& d : m_diff ) if ( !std::isnan( d ) ) d = static_cast<float>( d - shift );
			for ( double& d : stable ) d -= shift;
		}
		else
		{
			for ( double& d : stable ) d -= shift;
		}
		for ( double& d : stable ) d = std::fabs( d );
		m_spread = 1.4826 * median( stable );
		// the noise: how much a cell differs from the cells around it. A surface that moved as a whole (a
		// landslide, a rock glacier, a slow settlement) changes smoothly from cell to cell and is not noise
		{
			const double middleNow = removeShift ? middle - shift : middle;
			std::vector<double> local, residual;
			for ( int r = 0; r < m_rows; ++r )
			{
				for ( int c = 0; c < m_cols; ++c )
				{
					const float d = m_diff[static_cast<size_t>( r ) * m_cols + c];
					if ( std::isnan( d ) || std::fabs( d - middleNow ) >= 1.0 * unit ) continue;
					local.clear();
					for ( int dy = -1; dy <= 1; ++dy )
						for ( int dx = -1; dx <= 1; ++dx )
						{
							const int cc = c + dx, rr = r + dy;
							if ( cc < 0 || rr < 0 || cc >= m_cols || rr >= m_rows ) continue;
							const float v = m_diff[static_cast<size_t>( rr ) * m_cols + cc];
							if ( !std::isnan( v ) ) local.push_back( v );
						}
					if ( local.size() < 5 ) continue;
					residual.push_back( std::fabs( d - median( local ) ) );
				}
			}
			noise = residual.size() >= 50 ? 1.4826 * median( residual ) : m_spread;
		}
		threshold = m_params.threshold > 0.0 ? m_params.threshold * unit : std::max( 0.3 * unit, 4.0 * noise );

		// changed cells, a lone cell or a one-cell sliver left out (opening)
		std::vector<signed char> sign( cells, 0 );
		for ( size_t i = 0; i < cells; ++i )
		{
			if ( std::isnan( m_diff[i] ) ) continue;
			if ( m_diff[i] >= threshold ) sign[i] = 1;
			else if ( m_diff[i] <= -threshold ) sign[i] = -1;
		}
		std::vector<signed char> opened( cells, 0 );
		for ( int r = 0; r < m_rows; ++r )
		{
			for ( int c = 0; c < m_cols; ++c )
			{
				const signed char s = sign[static_cast<size_t>( r ) * m_cols + c];
				if ( !s ) continue;
				// kept when a 2 x 2 block of the same sign holds it
				bool keep = false;
				for ( int dy = -1; dy <= 0 && !keep; ++dy )
					for ( int dx = -1; dx <= 0 && !keep; ++dx )
					{
						bool all = true;
						for ( int k = 0; k < 4 && all; ++k )
						{
							const int cc = c + dx + ( k & 1 ), rr = r + dy + ( k >> 1 );
							all = cc >= 0 && rr >= 0 && cc < m_cols && rr < m_rows && sign[static_cast<size_t>( rr ) * m_cols + cc] == s;
						}
						keep = all;
					}
				if ( keep ) opened[static_cast<size_t>( r ) * m_cols + c] = s;
			}
		}
		// the changed areas: cells of one sign joined (8 neighbours)
		m_label.assign( cells, 0 );
		const double cellArea = m_cell * m_cell;
		const double minCells = m_params.minArea * unit * unit / cellArea;
		// how rough the top of a changed area is (median of each cell against its neighbours), inside it
		// only: at its edge the step down to the ground would make anything look rough
		auto roughness = [&]( const std::vector<float>& top, const std::vector<size_t>& members, int id ) -> double
		{
			std::vector<double> inner, all;
			for ( size_t i : members )
			{
				const int c = static_cast<int>( i % m_cols ), r = static_cast<int>( i / m_cols );
				double sum = 0.0; int k = 0; bool interior = true;
				for ( int dy = -1; dy <= 1; ++dy )
					for ( int dx = -1; dx <= 1; ++dx )
					{
						const int cc = c + dx, rr = r + dy;
						if ( !dx && !dy ) continue;
						if ( cc < 0 || rr < 0 || cc >= m_cols || rr >= m_rows ) { interior = false; continue; }
						const size_t j = static_cast<size_t>( rr ) * m_cols + cc;
						if ( m_label[j] != id ) interior = false;
						const float v = top[j];
						if ( !std::isnan( v ) ) { sum += v; ++k; }
					}
				if ( k < 3 || std::isnan( top[i] ) ) continue;
				const double d = std::fabs( top[i] - sum / k );
				all.push_back( d );
				if ( interior ) inner.push_back( d );
			}
			if ( inner.size() >= 3 ) return median( inner );
			return all.empty() ? 0.0 : median( all );
		};
		int next = 0;
		std::vector<size_t> stack;
		for ( size_t s = 0; s < cells; ++s )
		{
			if ( !opened[s] || m_label[s] ) continue;
			const signed char sg = opened[s];
			std::vector<size_t> members;
			stack.assign( 1, s );
			m_label[s] = -1;
			while ( !stack.empty() )
			{
				const size_t i = stack.back(); stack.pop_back();
				members.push_back( i );
				const int c = static_cast<int>( i % m_cols ), r = static_cast<int>( i / m_cols );
				for ( int dy = -1; dy <= 1; ++dy )
					for ( int dx = -1; dx <= 1; ++dx )
					{
						const int cc = c + dx, rr = r + dy;
						if ( cc < 0 || rr < 0 || cc >= m_cols || rr >= m_rows ) continue;
						const size_t j = static_cast<size_t>( rr ) * m_cols + cc;
						if ( opened[j] == sg && !m_label[j] ) { m_label[j] = -1; stack.push_back( j ); }
					}
			}
			if ( static_cast<double>( members.size() ) < minCells )
			{
				for ( size_t i : members ) m_label[i] = 0;
				continue;
			}
			ChangeArea a;
			a.id = ++next;
			double sum = 0.0, extreme = 0.0, sx = 0.0, sy = 0.0;
			for ( size_t i : members )
			{
				m_label[i] = a.id;
				const double d = m_diff[i];
				sum += d;
				if ( std::fabs( d ) > std::fabs( extreme ) ) extreme = d;
				sx += m_ox + ( static_cast<double>( i % m_cols ) + 0.5 ) * m_cell;
				sy += m_oy + ( static_cast<double>( i / m_cols ) + 0.5 ) * m_cell;
			}
			a.area       = members.size() * cellArea;
			a.volume     = sum * cellArea;
			a.meanChange = sum / members.size();
			a.maxChange  = extreme;
			a.cx = sx / members.size();
			a.cy = sy / members.size();
			// what it is: how tall, how big, and how rough the top of what is there (after: raised;
			// before: what was removed)
			const double meanM  = std::fabs( a.meanChange ) / unit;
			const double areaM  = a.area / ( unit * unit );
			const double rough  = roughness( sg > 0 ? m_after : m_before, members, a.id ) / unit;
			const double roughT = 0.12; // a roof (flat or evenly sloped) under it, a tree's crown over it
			if ( sg > 0 && areaM <= 25.0 && meanM >= 1.0 && meanM <= 4.0 && rough < roughT ) a.kind = 7;
			else if ( meanM >= 2.0 ) a.kind = rough < roughT ? ( sg > 0 ? 1 : 2 ) : ( sg > 0 ? 3 : 4 );
			else if ( rough >= 0.25 ) a.kind = sg > 0 ? 3 : 4;
			else a.kind = sg > 0 ? 5 : 6;
			// its outline
			int c0 = m_cols, r0 = m_rows, c1 = -1, r1 = -1;
			for ( size_t i : members )
			{
				const int c = static_cast<int>( i % m_cols ), r = static_cast<int>( i / m_cols );
				c0 = std::min( c0, c ); c1 = std::max( c1, c ); r0 = std::min( r0, r ); r1 = std::max( r1, r );
			}
			const int w = c1 - c0 + 1, h = r1 - r0 + 1;
			std::vector<unsigned char> mask( static_cast<size_t>( w ) * h, 0 );
			for ( size_t i : members ) mask[static_cast<size_t>( static_cast<int>( i / m_cols ) - r0 ) * w + ( static_cast<int>( i % m_cols ) - c0 )] = 1;
			for ( const auto& p : outerBoundary( mask, w, h ) )
			{
				a.outline.push_back( m_ox + ( c0 + p.first ) * m_cell );
				a.outline.push_back( m_oy + ( r0 + p.second ) * m_cell );
			}
			areas.push_back( a );
		}
		// biggest volume first
		std::sort( areas.begin(), areas.end(), []( const ChangeArea& a, const ChangeArea& b ) { return std::fabs( a.volume ) > std::fabs( b.volume ); } );
		std::vector<int> renumber( static_cast<size_t>( next ) + 1, 0 );
		for ( size_t k = 0; k < areas.size(); ++k ) { renumber[static_cast<size_t>( areas[k].id )] = static_cast<int>( k ) + 1; areas[k].id = static_cast<int>( k ) + 1; }
		for ( int& l : m_label ) if ( l > 0 ) l = renumber[static_cast<size_t>( l )];
		return areas;
	}

	// ------------------------------------------------------------------
	// Footprint lines
	// ------------------------------------------------------------------
	namespace
	{
		const double kFootprintPi = 3.14159265358979323846;

		//! a straight wall line: a point on it, its direction, and how far it runs either way
		struct WallSeg
		{
			double mx = 0.0, my = 0.0, dx = 1.0, dy = 0.0, lo = 0.0, hi = 0.0, z = 0.0, rms = 0.0;
			int    n       = 0;
			int    leafy   = 0; //!< points coloured like leaves
			bool   squared = false;
			bool   gone    = false;
			double length() const { return hi - lo; }
			double endX( bool high ) const { return mx + dx * ( high ? hi : lo ); }
			double endY( bool high ) const { return my + dy * ( high ? hi : lo ); }
			double along( double x, double y ) const { return ( x - mx ) * dx + ( y - my ) * dy; }
			double across( double x, double y ) const { return -( x - mx ) * dy + ( y - my ) * dx; }
		};

		//! the angle between two orientations taken modulo pi, in [0, pi/2]
		double orientationGap( double a, double b )
		{
			double d = std::fmod( std::fabs( a - b ), kFootprintPi );
			return std::min( d, kFootprintPi - d );
		}

		//! the orientation of a direction, in [0, pi)
		double orientationOf( double dx, double dy )
		{
			double a = std::atan2( dy, dx );
			if ( a < 0.0 ) a += kFootprintPi;
			if ( a >= kFootprintPi ) a -= kFootprintPi;
			return a;
		}

		//! where the lines of two segments cross: false when they are parallel. 'ts' / 'tq' = along each
		bool crossing( const WallSeg& s, const WallSeg& q, double& x, double& y, double& ts, double& tq )
		{
			const double det = s.dx * ( -q.dy ) - s.dy * ( -q.dx );
			if ( std::fabs( det ) < 1e-9 ) return false;
			const double rx = q.mx - s.mx, ry = q.my - s.my;
			ts = ( rx * ( -q.dy ) - ry * ( -q.dx ) ) / det;
			x  = s.mx + s.dx * ts;
			y  = s.my + s.dy * ts;
			tq = q.along( x, y );
			return true;
		}

		//! segments by area, to find the ones near each other quickly
		class SegmentIndex
		{
		public:
			SegmentIndex( const std::vector<WallSeg>& segs, double bucket ) : m_bucket( std::max( bucket, 1e-6 ) )
			{
				m_minX = m_minY = std::numeric_limits<double>::max();
				double maxX = -std::numeric_limits<double>::max(), maxY = maxX;
				for ( const WallSeg& s : segs )
				{
					if ( s.gone ) continue;
					for ( int e = 0; e < 2; ++e )
					{
						m_minX = std::min( m_minX, s.endX( e ) );
						m_minY = std::min( m_minY, s.endY( e ) );
						maxX   = std::max( maxX, s.endX( e ) );
						maxY   = std::max( maxY, s.endY( e ) );
					}
				}
				if ( maxX < m_minX ) return;
				m_cols = std::min( 4000, static_cast<int>( ( maxX - m_minX ) / m_bucket ) + 1 );
				m_rows = std::min( 4000, static_cast<int>( ( maxY - m_minY ) / m_bucket ) + 1 );
				m_cells.resize( static_cast<size_t>( m_cols ) * m_rows );
				for ( size_t i = 0; i < segs.size(); ++i )
				{
					const WallSeg& s = segs[i];
					if ( s.gone ) continue;
					int c0, r0, c1, r1;
					range( std::min( s.endX( false ), s.endX( true ) ), std::min( s.endY( false ), s.endY( true ) ),
					       std::max( s.endX( false ), s.endX( true ) ), std::max( s.endY( false ), s.endY( true ) ), 0.0, c0, r0, c1, r1 );
					for ( int r = r0; r <= r1; ++r )
						for ( int c = c0; c <= c1; ++c ) m_cells[static_cast<size_t>( r ) * m_cols + c].push_back( static_cast<int>( i ) );
				}
			}
			//! the segments with a part within 'reach' of the box (each once, ascending)
			std::vector<int> near( double x0, double y0, double x1, double y1, double reach ) const
			{
				std::vector<int> out;
				if ( m_cells.empty() ) return out;
				int c0, r0, c1, r1;
				range( std::min( x0, x1 ), std::min( y0, y1 ), std::max( x0, x1 ), std::max( y0, y1 ), reach, c0, r0, c1, r1 );
				for ( int r = r0; r <= r1; ++r )
					for ( int c = c0; c <= c1; ++c )
					{
						const std::vector<int>& v = m_cells[static_cast<size_t>( r ) * m_cols + c];
						out.insert( out.end(), v.begin(), v.end() );
					}
				std::sort( out.begin(), out.end() );
				out.erase( std::unique( out.begin(), out.end() ), out.end() );
				return out;
			}

		private:
			void range( double x0, double y0, double x1, double y1, double reach, int& c0, int& r0, int& c1, int& r1 ) const
			{
				auto clampTo = []( double v, int n ) { return std::max( 0, std::min( n - 1, static_cast<int>( std::floor( v ) ) ) ); };
				c0 = clampTo( ( x0 - reach - m_minX ) / m_bucket, m_cols );
				c1 = clampTo( ( x1 + reach - m_minX ) / m_bucket, m_cols );
				r0 = clampTo( ( y0 - reach - m_minY ) / m_bucket, m_rows );
				r1 = clampTo( ( y1 + reach - m_minY ) / m_bucket, m_rows );
			}
			double m_bucket, m_minX = 0.0, m_minY = 0.0;
			int    m_cols = 0, m_rows = 0;
			std::vector<std::vector<int>> m_cells;
		};
	}

	FootprintResult FootprintLines( const float* xyz, const std::vector<uint32_t>& cand, const std::vector<float>& nx,
	                                const std::vector<float>& ny, const FootprintParams& p, const std::vector<uint8_t>* leafy )
	{
		FootprintResult result;
		const size_t m = cand.size();
		const bool   withNormals = !nx.empty(); // without: each wall cell faces across the line its neighbouring wall cells form
		if ( !xyz || m < 50 || ( withNormals && ( nx.size() != m || ny.size() != m ) ) )
		{
			return result;
		}
		if ( leafy && leafy->size() != m ) leafy = nullptr;
		const double unit = p.unit > 0.0 ? p.unit : 1.0;
		auto X = [&]( size_t k ) { return static_cast<double>( xyz[3 * static_cast<size_t>( cand[k] )] ); };
		auto Y = [&]( size_t k ) { return static_cast<double>( xyz[3 * static_cast<size_t>( cand[k] ) + 1] ); };
		auto Z = [&]( size_t k ) { return static_cast<double>( xyz[3 * static_cast<size_t>( cand[k] ) + 2] ); };

		// ---- 1. the grid, and the cells where the near-vertical points stand tall: walls ----
		double minX = std::numeric_limits<double>::max(), minY = minX, maxX = -minX, maxY = -minX;
		for ( size_t k = 0; k < m; ++k )
		{
			minX = std::min( minX, X( k ) );
			maxX = std::max( maxX, X( k ) );
			minY = std::min( minY, Y( k ) );
			maxY = std::max( maxY, Y( k ) );
		}
		double cell = std::max( 0.02, p.cell ) * unit;
		while ( ( ( maxX - minX ) / cell + 1.0 ) * ( ( maxY - minY ) / cell + 1.0 ) > 4.0e7 ) cell *= 1.25; // a very large site: coarser
		result.cellUsed = cell / unit;
		const int    W = static_cast<int>( ( maxX - minX ) / cell ) + 1;
		const int    H = static_cast<int>( ( maxY - minY ) / cell ) + 1;
		const size_t N = static_cast<size_t>( W ) * static_cast<size_t>( H );
		result.gridCols = static_cast<size_t>( W );
		result.gridRows = static_cast<size_t>( H );
		std::vector<uint32_t> count( N, 0 ), cellOf( m );
		std::vector<float>    zLow( N, std::numeric_limits<float>::max() ), zHigh( N, -std::numeric_limits<float>::max() );
		for ( size_t k = 0; k < m; ++k )
		{
			const int    cx = std::min( W - 1, static_cast<int>( ( X( k ) - minX ) / cell ) );
			const int    cy = std::min( H - 1, static_cast<int>( ( Y( k ) - minY ) / cell ) );
			const size_t c  = static_cast<size_t>( cy ) * W + cx;
			cellOf[k]       = static_cast<uint32_t>( c );
			++count[c];
			const float z = static_cast<float>( Z( k ) );
			zLow[c]       = std::min( zLow[c], z );
			zHigh[c]      = std::max( zHigh[c], z );
		}
		// without normals, every point came in: a wall cell is also covered from its foot to its top (60% of its half-metre
		// layers have points), where the edge of a roof over a street, or a tree crown over its trunk, leaves a gap
		std::vector<uint64_t> layers;
		if ( !withNormals )
		{
			layers.assign( N, 0 );
			const double layer = 0.5 * unit;
			for ( size_t k = 0; k < m; ++k )
			{
				const size_t c = cellOf[k];
				const int    b = std::min( 63, static_cast<int>( ( Z( k ) - zLow[c] ) / layer ) );
				layers[c] |= ( uint64_t( 1 ) << b );
			}
		}
		std::vector<uint8_t> wall( N, 0 );
		const double         minSpan = p.minSpan * unit;
		auto tall = [&]( size_t c ) { return count[c] >= static_cast<uint32_t>( std::max( 1, p.minPoints ) ) && zHigh[c] - zLow[c] >= minSpan; };
		auto spanLayersOf = [&]( size_t c ) { return std::min( 64, static_cast<int>( ( zHigh[c] - zLow[c] ) / ( 0.5 * unit ) ) + 1 ); };
		std::vector<size_t> patchy; // without normals: columns 30-60% filled, looked at again with the columns around them
		for ( size_t c = 0; c < N; ++c )
		{
			if ( tall( c ) )
			{
				if ( !withNormals )
				{
					const int filled     = static_cast<int>( std::bitset<64>( layers[c] ).count() );
					const int spanLayers = spanLayersOf( c );
					if ( filled < 0.6 * spanLayers )
					{
						if ( p.lumpyWalls && filled >= 0.3 * spanLayers ) patchy.push_back( c );
						continue;
					}
				}
				wall[c] = 1;
				++result.wallCells;
			}
		}
		// a rough wall (a drone photo survey under the eaves) leans and bulges, so one 25 cm column holds only part of
		// it: the columns beside it, set to the same height, fill it in. The edge of a roof over the ground stays out:
		// its own column is nearly empty between the two (under 30%)
		for ( size_t c : patchy )
		{
			const int    cy = static_cast<int>( c / W ), cx = static_cast<int>( c % W );
			const int    spanLayers = spanLayersOf( c );
			const double layer      = 0.5 * unit;
			uint64_t     bits       = layers[c];
			for ( int dy = -1; dy <= 1; ++dy )
				for ( int dx = -1; dx <= 1; ++dx )
				{
					const int x = cx + dx, y = cy + dy;
					if ( ( !dx && !dy ) || x < 0 || y < 0 || x >= W || y >= H ) continue;
					const size_t q = static_cast<size_t>( y ) * W + x;
					if ( !tall( q ) ) continue;
					const long s = std::lround( ( zLow[q] - zLow[c] ) / layer );
					if ( s >= 64 || s <= -64 ) continue;
					bits |= s >= 0 ? ( layers[q] << s ) : ( layers[q] >> ( -s ) );
				}
			if ( spanLayers < 64 ) bits &= ( uint64_t( 1 ) << spanLayers ) - 1;
			if ( static_cast<int>( std::bitset<64>( bits ).count() ) >= 0.6 * spanLayers )
			{
				wall[c] = 1;
				++result.wallCells;
			}
		}
		std::vector<uint64_t>().swap( layers );
		std::vector<float>().swap( zLow );
		std::vector<float>().swap( zHigh );

		// ---- 2. the points on the walls, and which way each wall cell faces (normals, doubled angle) ----
		std::vector<float>   facing( N, 0.0f );
		std::vector<uint8_t> clear( N, 0 ); // the points in the cell face one way (not a corner or a tree)
		if ( withNormals )
		{
			std::vector<float> sumC( N, 0.0f ), sumS( N, 0.0f );
			for ( size_t k = 0; k < m; ++k )
			{
				const size_t c = cellOf[k];
				if ( !wall[c] ) continue;
				result.wallPoints.push_back( static_cast<uint32_t>( k ) );
				const double a = std::atan2( static_cast<double>( ny[k] ), static_cast<double>( nx[k] ) );
				sumC[c] += static_cast<float>( std::cos( 2.0 * a ) );
				sumS[c] += static_cast<float>( std::sin( 2.0 * a ) );
			}
			for ( size_t c = 0; c < N; ++c )
			{
				if ( !wall[c] ) continue;
				const double coherence = std::hypot( sumC[c], sumS[c] ) / std::max<uint32_t>( 1, count[c] );
				if ( coherence > 0.5 )
				{
					clear[c]  = 1;
					facing[c] = static_cast<float>( 0.5 * std::atan2( sumS[c], sumC[c] ) );
				}
			}
		}
		else
		{
			// no normals: the wall cells within 75 cm of a cell lie along a line (a wall) or in a heap (a tree, a
			// corner); the line's direction, turned a quarter, is the way the wall faces
			for ( size_t k = 0; k < m; ++k )
			{
				if ( wall[cellOf[k]] ) result.wallPoints.push_back( static_cast<uint32_t>( k ) );
			}
			// a rough wall can be a band of cells over a metre wide: where 75 cm around shows no line, 1.5 m around is tried
			const int R1 = std::max( 2, static_cast<int>( std::lround( 0.75 * unit / cell ) ) );
			const int R2 = p.lumpyWalls ? std::max( R1 + 1, static_cast<int>( std::lround( 1.5 * unit / cell ) ) ) : 0;
			auto lineThrough = [&]( int x, int y, int R, double& angle ) -> bool
			{
				double sxx = 0.0, syy = 0.0, sxy = 0.0;
				int    seen = 0;
				for ( int dy = -R; dy <= R; ++dy )
					for ( int dx = -R; dx <= R; ++dx )
					{
						const int xx = x + dx, yy = y + dy;
						if ( xx < 0 || yy < 0 || xx >= W || yy >= H || dx * dx + dy * dy > R * R ) continue;
						if ( !wall[static_cast<size_t>( yy ) * W + xx] ) continue;
						sxx += dx * dx;
						syy += dy * dy;
						sxy += dx * dy;
						++seen;
					}
				if ( seen < R + 1 ) return false; // a speck
				const double tr = sxx + syy, diff = std::sqrt( ( sxx - syy ) * ( sxx - syy ) + 4.0 * sxy * sxy );
				const double coherence = tr > 0.0 ? diff / tr : 0.0; // 1 on a straight line of cells, 0 in a round heap
				if ( coherence <= 0.6 ) return false;
				angle = 0.5 * std::atan2( 2.0 * sxy, sxx - syy ) + 0.5 * kFootprintPi; // across the line
				if ( angle > 0.5 * kFootprintPi ) angle -= kFootprintPi;
				return true;
			};
			for ( int y = 0; y < H; ++y )
				for ( int x = 0; x < W; ++x )
				{
					const size_t c = static_cast<size_t>( y ) * W + x;
					if ( !wall[c] ) continue;
					double a = 0.0;
					if ( lineThrough( x, y, R1, a ) || ( R2 > 0 && lineThrough( x, y, R2, a ) ) )
					{
						clear[c]  = 1;
						facing[c] = static_cast<float>( a );
					}
				}
		}

		// ---- 3. walls: neighbouring cells facing the same way (within 12 degrees of where the wall started) ----
		std::vector<int> label( N, -1 );
		int              regions = 0;
		{
			const double        tol = 12.0 * kFootprintPi / 180.0;
			std::vector<size_t> stack;
			for ( size_t start = 0; start < N; ++start )
			{
				if ( !clear[start] || label[start] >= 0 ) continue;
				const double seed = facing[start];
				label[start]      = regions;
				stack.assign( 1, start );
				while ( !stack.empty() )
				{
					const size_t c = stack.back();
					stack.pop_back();
					const int cy = static_cast<int>( c / W ), cx = static_cast<int>( c % W );
					for ( int dy = -1; dy <= 1; ++dy )
						for ( int dx = -1; dx <= 1; ++dx )
						{
							if ( !dx && !dy ) continue;
							const int x = cx + dx, y = cy + dy;
							if ( x < 0 || y < 0 || x >= W || y >= H ) continue;
							const size_t q = static_cast<size_t>( y ) * W + x;
							if ( clear[q] && label[q] < 0 && orientationGap( facing[q], seed ) < tol )
							{
								label[q] = regions;
								stack.push_back( q );
							}
						}
				}
				++regions;
			}
		}
		std::vector<uint8_t>().swap( clear );
		std::vector<float>().swap( facing );

		// the wall points of each wall, together
		std::vector<size_t> first( static_cast<size_t>( regions ) + 1, 0 );
		for ( uint32_t k : result.wallPoints )
		{
			const int r = label[cellOf[k]];
			if ( r >= 0 ) ++first[static_cast<size_t>( r ) + 1];
		}
		for ( size_t r = 1; r < first.size(); ++r ) first[r] += first[r - 1];
		std::vector<uint32_t> byRegion( first.back() );
		{
			std::vector<size_t> fill( first.begin(), first.end() - 1 );
			for ( uint32_t k : result.wallPoints )
			{
				const int r = label[cellOf[k]];
				if ( r >= 0 ) byRegion[fill[static_cast<size_t>( r )]++] = k;
			}
		}
		std::vector<int>().swap( label );
		std::vector<uint32_t>().swap( cellOf );
		std::vector<uint32_t>().swap( count );
		std::vector<uint8_t>().swap( wall );

		// ---- 4. a straight line through each wall's points, cut where the wall breaks ----
		std::vector<WallSeg> segs;
		{
			const double fitTol = p.fitTol * unit, splitGap = p.splitGap * unit, minLine = p.minLine * unit;
			std::vector<std::pair<double, size_t>> along;
			std::vector<double>                    zs;
			auto fit = [&]( const uint32_t* pts, size_t n, const std::vector<char>* use, double& mx, double& my, double& dx, double& dy ) -> bool
			{
				double sx = 0.0, sy = 0.0;
				size_t used = 0;
				const size_t step = std::max<size_t>( 1, n / 20000 );
				for ( size_t i = 0; i < n; i += step )
				{
					if ( use && !( *use )[i] ) continue;
					sx += X( pts[i] );
					sy += Y( pts[i] );
					++used;
				}
				if ( used < 3 ) return false;
				mx = sx / used;
				my = sy / used;
				double a = 0.0, b = 0.0, c = 0.0;
				for ( size_t i = 0; i < n; i += step )
				{
					if ( use && !( *use )[i] ) continue;
					const double u = X( pts[i] ) - mx, v = Y( pts[i] ) - my;
					a += u * u;
					b += u * v;
					c += v * v;
				}
				const double theta = 0.5 * std::atan2( 2.0 * b, a - c );
				dx = std::cos( theta );
				dy = std::sin( theta );
				return true;
			};
			for ( int r = 0; r < regions; ++r )
			{
				const uint32_t* pts = byRegion.data() + first[static_cast<size_t>( r )];
				const size_t    n   = first[static_cast<size_t>( r ) + 1] - first[static_cast<size_t>( r )];
				if ( n < 30 ) continue;
				double rmx, rmy, rdx, rdy;
				if ( !fit( pts, n, nullptr, rmx, rmy, rdx, rdy ) ) continue;
				// a wall's points can hold more than one face side by side (a rough wall and the edge of its eaves, a
				// wall and the posts of a walkway): the line goes through the densest strip, then the next strip at
				// least 1.2 m away is tried, up to four
				std::vector<char>   left( n, 1 ), inlier( n, 0 );
				std::vector<double> offsets( n ), peaks;
				std::vector<int>    bins;
				size_t              remaining = n;
				for ( size_t i = 0; i < n; ++i ) offsets[i] = -( X( pts[i] ) - rmx ) * rdy + ( Y( pts[i] ) - rmy ) * rdx;
				for ( int pass = 0; pass < 4 && remaining >= 30; ++pass )
				{
					double lowOff = std::numeric_limits<double>::max(), highOff = -lowOff;
					for ( size_t i = 0; i < n; ++i )
					{
						if ( !left[i] ) continue;
						lowOff  = std::min( lowOff, offsets[i] );
						highOff = std::max( highOff, offsets[i] );
					}
					const double bin   = 0.05 * unit;
					const size_t nBins = static_cast<size_t>( ( highOff - lowOff ) / bin ) + 1;
					if ( nBins > 2000000 ) break;
					bins.assign( nBins, 0 );
					for ( size_t i = 0; i < n; ++i )
					{
						if ( left[i] ) ++bins[std::min( nBins - 1, static_cast<size_t>( ( offsets[i] - lowOff ) / bin ) )];
					}
					const int half = std::max( 1, static_cast<int>( std::lround( fitTol / bin ) ) );
					long      window = 0, best = -1;
					size_t    bestCentre = 0;
					for ( size_t b = 0; b < nBins + static_cast<size_t>( half ); ++b )
					{
						if ( b < nBins ) window += bins[b];
						if ( b >= static_cast<size_t>( 2 * half + 1 ) ) window -= bins[b - static_cast<size_t>( 2 * half + 1 )];
						if ( b >= static_cast<size_t>( half ) && window > best )
						{
							best       = window;
							bestCentre = b - static_cast<size_t>( half );
						}
					}
					const double peak = lowOff + ( bestCentre + 0.5 ) * bin;
					size_t       inliers = 0;
					for ( size_t i = 0; i < n; ++i )
					{
						inlier[i] = ( left[i] && std::fabs( offsets[i] - peak ) < fitTol ) ? 1 : 0;
						inliers += inlier[i];
					}
					if ( inliers < 20 ) break;
					for ( size_t i = 0; i < n; ++i )
					{
						if ( inlier[i] )
						{
							left[i] = 0;
							--remaining;
						}
					}
					bool beside = false; // the eaves or bulge of a face already drawn
					for ( double q : peaks ) beside = beside || std::fabs( q - peak ) < 1.2 * unit;
					if ( beside ) continue;
					peaks.push_back( peak );
					double mx, my, dx, dy;
					if ( !fit( pts, n, &inlier, mx, my, dx, dy ) ) continue;
					along.clear();
					for ( size_t i = 0; i < n; ++i )
					{
						if ( !inlier[i] ) continue;
						const double off = -( X( pts[i] ) - mx ) * dy + ( Y( pts[i] ) - my ) * dx;
						if ( std::fabs( off ) >= fitTol ) continue; // the refitted line moved a little
						along.emplace_back( ( X( pts[i] ) - mx ) * dx + ( Y( pts[i] ) - my ) * dy, i );
					}
					std::sort( along.begin(), along.end() );
					size_t runStart = 0;
					for ( size_t j = 1; j <= along.size(); ++j )
					{
						if ( j < along.size() && along[j].first - along[j - 1].first <= splitGap ) continue;
						const size_t runN = j - runStart;
						if ( runN >= 15 )
						{
							const double lo = along[runStart + static_cast<size_t>( 0.01 * ( runN - 1 ) )].first;
							const double hi = along[runStart + static_cast<size_t>( 0.99 * ( runN - 1 ) )].first;
							if ( hi - lo >= minLine )
							{
								WallSeg s;
								s.mx = mx;
								s.my = my;
								s.dx = dx;
								s.dy = dy;
								s.lo = lo;
								s.hi = hi;
								s.n  = static_cast<int>( runN );
								zs.clear();
								double sq = 0.0;
								for ( size_t q = runStart; q < j; ++q )
								{
									const size_t i   = along[q].second;
									const double off = -( X( pts[i] ) - mx ) * dy + ( Y( pts[i] ) - my ) * dx;
									sq += off * off;
									zs.push_back( Z( pts[i] ) );
									if ( leafy && ( *leafy )[pts[i]] ) ++s.leafy;
								}
								s.rms                 = std::sqrt( sq / runN );
								const size_t lowIndex = static_cast<size_t>( 0.02 * ( zs.size() - 1 ) );
								std::nth_element( zs.begin(), zs.begin() + static_cast<std::ptrdiff_t>( lowIndex ), zs.end() );
								s.z = zs[lowIndex];
								segs.push_back( s );
							}
						}
						runStart = j;
					}
				}
			}
		}
		std::vector<uint32_t>().swap( byRegion );
		if ( segs.empty() )
		{
			return result;
		}

		// ---- 5. the site's main directions (length-weighted), and lines close to one turned onto it ----
		{
			const int           bins = 180;
			std::vector<double> hist( bins, 0.0 ), smooth( bins, 0.0 );
			for ( const WallSeg& s : segs ) hist[static_cast<size_t>( std::min( bins - 1, static_cast<int>( orientationOf( s.dx, s.dy ) / kFootprintPi * bins ) ) )] += s.length();
			for ( int b = 0; b < bins; ++b )
				for ( int k = -6; k <= 6; ++k ) smooth[static_cast<size_t>( b )] += hist[static_cast<size_t>( ( b + k + bins ) % bins )] * std::exp( -0.5 * k * k / 4.0 );
			std::vector<int> order( bins );
			std::iota( order.begin(), order.end(), 0 );
			std::sort( order.begin(), order.end(), [&]( int a, int b ) { return smooth[static_cast<size_t>( a )] > smooth[static_cast<size_t>( b )]; } );
			const double top = smooth[static_cast<size_t>( order.front() )];
			for ( int b : order )
			{
				if ( smooth[static_cast<size_t>( b )] < 0.1 * top || result.directions.size() >= 4 ) break;
				const double a = ( b + 0.5 ) * kFootprintPi / bins;
				bool         apart = true;
				for ( double d : result.directions ) apart = apart && orientationGap( a, d ) > 10.0 * kFootprintPi / 180.0;
				if ( apart ) result.directions.push_back( a );
			}
			const double snap = p.snapAngle * kFootprintPi / 180.0;
			if ( snap > 0.0 )
			{
				for ( WallSeg& s : segs )
				{
					const double a = orientationOf( s.dx, s.dy );
					for ( double d : result.directions )
					{
						if ( orientationGap( a, d ) >= snap ) continue;
						const double cx = 0.5 * ( s.endX( false ) + s.endX( true ) ), cy = 0.5 * ( s.endY( false ) + s.endY( true ) ), half = 0.5 * s.length();
						double       ux = std::cos( d ), uy = std::sin( d );
						if ( ux * s.dx + uy * s.dy < 0.0 )
						{
							ux = -ux;
							uy = -uy;
						}
						s.mx = cx;
						s.my = cy;
						s.dx = ux;
						s.dy = uy;
						s.lo = -half;
						s.hi = half;
						s.squared = true;
						break;
					}
				}
			}
		}

		// ---- 6. pieces of one straight wall joined (a doorway, an awning, a tree in front made the break) ----
		{
			const double joinGap = p.joinGap * unit, joinOffset = p.joinOffset * unit, parallel = std::cos( 4.0 * kFootprintPi / 180.0 );
			for ( int pass = 0; pass < 6; ++pass )
			{
				bool changed = false;
				std::sort( segs.begin(), segs.end(), []( const WallSeg& a, const WallSeg& b ) { return a.length() > b.length(); } );
				const SegmentIndex index( segs, std::max( 10.0 * unit, 2.0 * joinGap ) );
				for ( size_t i = 0; i < segs.size(); ++i )
				{
					WallSeg& s = segs[i];
					if ( s.gone ) continue;
					for ( int j : index.near( s.endX( false ), s.endY( false ), s.endX( true ), s.endY( true ), joinGap ) )
					{
						if ( static_cast<size_t>( j ) <= i ) continue;
						WallSeg& q = segs[static_cast<size_t>( j )];
						if ( q.gone || std::fabs( s.dx * q.dx + s.dy * q.dy ) < parallel ) continue;
						const double ax = q.endX( false ), ay = q.endY( false ), bx = q.endX( true ), by = q.endY( true );
						if ( std::fabs( s.across( ax, ay ) ) > joinOffset || std::fabs( s.across( bx, by ) ) > joinOffset ) continue;
						const double t0 = std::min( s.along( ax, ay ), s.along( bx, by ) ), t1 = std::max( s.along( ax, ay ), s.along( bx, by ) );
						const double gap = std::max( { t0 - s.hi, s.lo - t1, 0.0 } );
						if ( gap > joinGap ) continue;
						s.lo = std::min( s.lo, t0 );
						s.hi = std::max( s.hi, t1 );
						s.z  = std::min( s.z, q.z );
						s.rms = ( s.rms * s.n + q.rms * q.n ) / std::max( 1, s.n + q.n );
						s.n += q.n;
						s.leafy += q.leafy;
						q.gone  = true;
						changed = true;
					}
				}
				segs.erase( std::remove_if( segs.begin(), segs.end(), []( const WallSeg& s ) { return s.gone; } ), segs.end() );
				if ( !changed ) break;
			}
		}

		// ---- 7. a facade that bends a little along a curved street: the pieces meet at the bend ----
		{
			const double reach = p.bendReach * unit, minCos = std::cos( 25.0 * kFootprintPi / 180.0 ), maxCos = std::cos( 1.0 * kFootprintPi / 180.0 );
			const SegmentIndex index( segs, std::max( 10.0 * unit, 2.0 * reach ) );
			for ( size_t i = 0; i < segs.size(); ++i )
			{
				for ( int j : index.near( segs[i].endX( false ), segs[i].endY( false ), segs[i].endX( true ), segs[i].endY( true ), reach ) )
				{
					if ( static_cast<size_t>( j ) <= i ) continue;
					WallSeg&     s = segs[i];
					WallSeg&     q = segs[static_cast<size_t>( j )];
					const double c = std::fabs( s.dx * q.dx + s.dy * q.dy );
					if ( c < minCos || c > maxCos ) continue;
					double best = reach;
					int    bs = -1, bq = -1;
					for ( int es = 0; es < 2; ++es )
						for ( int eq = 0; eq < 2; ++eq )
						{
							const double d = std::hypot( s.endX( es ) - q.endX( eq ), s.endY( es ) - q.endY( eq ) );
							if ( d < best )
							{
								best = d;
								bs   = es;
								bq   = eq;
							}
						}
					if ( bs < 0 ) continue;
					const double psx = s.endX( bs ), psy = s.endY( bs ), pqx = q.endX( bq ), pqy = q.endY( bq );
					const double outward = ( pqx - psx ) * s.dx * ( bs ? 1.0 : -1.0 ) + ( pqy - psy ) * s.dy * ( bs ? 1.0 : -1.0 );
					if ( outward < -0.5 * unit ) continue; // side by side, not one after the other
					double x, y, ts, tq;
					if ( !crossing( s, q, x, y, ts, tq ) || std::hypot( x - psx, y - psy ) > reach || std::hypot( x - pqx, y - pqy ) > reach )
					{
						x = 0.5 * ( psx + pqx );
						y = 0.5 * ( psy + pqy );
					}
					( bs ? s.hi : s.lo ) = s.along( x, y );
					( bq ? q.hi : q.lo ) = q.along( x, y );
				}
			}
		}

		// ---- 8. corners: walls that meet are extended or trimmed to where they cross ----
		{
			const double reach = p.cornerReach * unit, maxCos = std::cos( 30.0 * kFootprintPi / 180.0 );
			const SegmentIndex index( segs, std::max( 10.0 * unit, 2.0 * reach ) );
			for ( size_t i = 0; i < segs.size(); ++i )
			{
				for ( int j : index.near( segs[i].endX( false ), segs[i].endY( false ), segs[i].endX( true ), segs[i].endY( true ), reach ) )
				{
					if ( static_cast<size_t>( j ) <= i ) continue;
					WallSeg& s = segs[i];
					WallSeg& q = segs[static_cast<size_t>( j )];
					if ( std::fabs( s.dx * q.dx + s.dy * q.dy ) > maxCos ) continue;
					double x, y, ts, tq;
					if ( !crossing( s, q, x, y, ts, tq ) ) continue;
					const double ds = std::min( std::fabs( ts - s.lo ), std::fabs( ts - s.hi ) ), dq = std::min( std::fabs( tq - q.lo ), std::fabs( tq - q.hi ) );
					if ( ds > reach || dq > reach ) continue;
					( std::fabs( ts - s.lo ) < std::fabs( ts - s.hi ) ? s.lo : s.hi ) = ts;
					( std::fabs( tq - q.lo ) < std::fabs( tq - q.hi ) ? q.lo : q.hi ) = tq;
				}
			}
		}

		// ---- 9. the lines ----
		const double minLine = p.minLine * unit;
		for ( const WallSeg& s : segs )
		{
			if ( s.length() < minLine ) continue;
			FootprintLine l;
			l.x0      = s.endX( false );
			l.y0      = s.endY( false );
			l.x1      = s.endX( true );
			l.y1      = s.endY( true );
			l.z       = s.z;
			l.points  = s.n;
			l.rms     = s.rms;
			l.squared = s.squared;
			l.leafy   = s.n > 0 ? static_cast<double>( s.leafy ) / s.n : 0.0;
			result.lines.push_back( l );
		}
		return result;
	}
	namespace
	{
		//! the squared distance of (px, py) from the segment a-b
		double segmentDistance2( double px, double py, double ax, double ay, double bx, double by )
		{
			const double dx = bx - ax, dy = by - ay, len2 = dx * dx + dy * dy;
			double       t  = len2 > 0.0 ? ( ( px - ax ) * dx + ( py - ay ) * dy ) / len2 : 0.0;
			t               = std::max( 0.0, std::min( 1.0, t ) );
			const double ex = ax + t * dx - px, ey = ay + t * dy - py;
			return ex * ex + ey * ey;
		}

		//! Douglas-Peucker: the vertices of x/y [first, last] to keep, marked in 'keep'
		void simplifyRun( const std::vector<double>& x, const std::vector<double>& y, size_t first, size_t last, double tol2, std::vector<char>& keep )
		{
			std::vector<std::pair<size_t, size_t>> stack( 1, { first, last } );
			while ( !stack.empty() )
			{
				const auto run = stack.back();
				stack.pop_back();
				if ( run.second <= run.first + 1 ) continue;
				double worst = -1.0;
				size_t at    = run.first;
				for ( size_t i = run.first + 1; i < run.second; ++i )
				{
					const double d = segmentDistance2( x[i], y[i], x[run.first], y[run.first], x[run.second], y[run.second] );
					if ( d > worst )
					{
						worst = d;
						at    = i;
					}
				}
				if ( worst > tol2 )
				{
					keep[at] = 1;
					stack.push_back( { run.first, at } );
					stack.push_back( { at, run.second } );
				}
			}
		}
	}

	std::vector<TracedLine> TraceSlice( const std::vector<double>& xy, const SliceTraceParams& p, double* cellUsed )
	{
		std::vector<TracedLine> out;
		const size_t            n = xy.size() / 2;
		if ( n < 10 ) return out;
		const double unit = p.unit > 0.0 ? p.unit : 1.0;
		double       minX = std::numeric_limits<double>::max(), minY = minX, maxX = -minX, maxY = -minX;
		for ( size_t i = 0; i < n; ++i )
		{
			minX = std::min( minX, xy[2 * i] );
			maxX = std::max( maxX, xy[2 * i] );
			minY = std::min( minY, xy[2 * i + 1] );
			maxY = std::max( maxY, xy[2 * i + 1] );
		}
		double cell = std::max( 0.02, p.cell ) * unit;
		while ( ( ( maxX - minX ) / cell + 9.0 ) * ( ( maxY - minY ) / cell + 9.0 ) > 6.0e7 ) cell *= 1.25; // a very large site: coarser
		if ( cellUsed ) *cellUsed = cell / unit;
		const int    pad = 4;
		const int    W   = static_cast<int>( ( maxX - minX ) / cell ) + 1 + 2 * pad;
		const int    H   = static_cast<int>( ( maxY - minY ) / cell ) + 1 + 2 * pad;
		const size_t N   = static_cast<size_t>( W ) * static_cast<size_t>( H );
		const double ox = minX - pad * cell, oy = minY - pad * cell; // the corner of cell (0, 0)
		std::vector<uint8_t> mask( N, 0 ), work( N, 0 );
		for ( size_t i = 0; i < n; ++i )
		{
			const int x = static_cast<int>( ( xy[2 * i] - ox ) / cell ), y = static_cast<int>( ( xy[2 * i + 1] - oy ) / cell );
			if ( x >= 0 && y >= 0 && x < W && y < H ) mask[static_cast<size_t>( y ) * W + x] = 1;
		}
		auto at = [&]( int x, int y ) { return static_cast<size_t>( y ) * W + x; };
		// grow or shrink by one cell (8 neighbours), 'times' times
		auto morph = [&]( std::vector<uint8_t>& m, bool grow, int times )
		{
			for ( int t = 0; t < times; ++t )
			{
				work = m;
				for ( int y = 1; y < H - 1; ++y )
					for ( int x = 1; x < W - 1; ++x )
					{
						const size_t c = at( x, y );
						if ( grow ? work[c] : !work[c] ) continue;
						bool any = false;
						for ( int dy = -1; dy <= 1 && !any; ++dy )
							for ( int dx = -1; dx <= 1 && !any; ++dx ) any = grow ? work[at( x + dx, y + dy )] != 0 : !work[at( x + dx, y + dy )];
						if ( any ) m[c] = grow ? 1 : 0;
					}
			}
		};
		// gaps in a wall (a window, a gap in the points) bridged
		const int closeCells = std::max( 1, static_cast<int>( std::lround( p.closeGap * unit / ( 2.0 * cell ) ) ) );
		morph( mask, true, closeCells );
		morph( mask, false, closeCells );
		// specks dropped
		{
			const size_t      minCells = static_cast<size_t>( std::max( 1.0, p.minSpeck * unit * unit / ( cell * cell ) ) );
			std::vector<int>  comp( N, -1 );
			std::vector<size_t> stack, members;
			for ( size_t s = 0; s < N; ++s )
			{
				if ( !mask[s] || comp[s] >= 0 ) continue;
				comp[s] = 1;
				stack.assign( 1, s );
				members.clear();
				while ( !stack.empty() )
				{
					const size_t c = stack.back();
					stack.pop_back();
					members.push_back( c );
					const int cx = static_cast<int>( c % W ), cy = static_cast<int>( c / W );
					for ( int dy = -1; dy <= 1; ++dy )
						for ( int dx = -1; dx <= 1; ++dx )
						{
							const int x = cx + dx, y = cy + dy;
							if ( x < 0 || y < 0 || x >= W || y >= H ) continue;
							const size_t q = at( x, y );
							if ( mask[q] && comp[q] < 0 )
							{
								comp[q] = 1;
								stack.push_back( q );
							}
						}
				}
				if ( members.size() < minCells )
					for ( size_t c : members ) mask[c] = 0;
			}
		}
		// the wide parts (a roof or floor cut flat by the slice): opened out, and only their edge kept
		std::vector<uint8_t> fat = mask;
		const int            fatCells = std::max( 1, static_cast<int>( std::lround( p.fatWidth * unit / ( 2.0 * cell ) ) ) );
		morph( fat, false, fatCells );
		morph( fat, true, fatCells );
		std::vector<uint8_t> line( N, 0 );
		for ( size_t c = 0; c < N; ++c )
			if ( fat[c] ) mask[c] = 0; // the thin parts stay in 'mask'
		{
			std::vector<uint8_t> inner = fat;
			morph( inner, false, 1 );
			for ( size_t c = 0; c < N; ++c )
				if ( fat[c] && !inner[c] ) line[c] = 1; // the edge of the wide parts
		}
		// the thin parts thinned to their middle line (Zhang-Suen)
		{
			std::vector<size_t> remove;
			for ( int iter = 0; iter < 200; ++iter )
			{
				bool changed = false;
				for ( int sub = 0; sub < 2; ++sub )
				{
					remove.clear();
					for ( int y = 1; y < H - 1; ++y )
						for ( int x = 1; x < W - 1; ++x )
						{
							const size_t c = at( x, y );
							if ( !mask[c] ) continue;
							// P2..P9 clockwise from north
							const int P[8] = { mask[at( x, y + 1 )], mask[at( x + 1, y + 1 )], mask[at( x + 1, y )], mask[at( x + 1, y - 1 )],
							                   mask[at( x, y - 1 )], mask[at( x - 1, y - 1 )], mask[at( x - 1, y )], mask[at( x - 1, y + 1 )] };
							int B = 0, A = 0;
							for ( int k = 0; k < 8; ++k )
							{
								B += P[k];
								A += ( !P[k] && P[( k + 1 ) % 8] ) ? 1 : 0;
							}
							if ( B < 2 || B > 6 || A != 1 ) continue;
							if ( sub == 0 && ( ( P[0] && P[2] && P[4] ) || ( P[2] && P[4] && P[6] ) ) ) continue;
							if ( sub == 1 && ( ( P[0] && P[2] && P[6] ) || ( P[0] && P[4] && P[6] ) ) ) continue;
							remove.push_back( c );
						}
					for ( size_t c : remove ) mask[c] = 0;
					changed = changed || !remove.empty();
				}
				if ( !changed ) break;
			}
			for ( size_t c = 0; c < N; ++c )
				if ( mask[c] ) line[c] = 1;
		}
		// the line cells chained into polylines: from each loose end first, then from what is left (the branches, the
		// rings), always on to the next cell that bends least; a branch starts at the cell it leaves
		auto neighbours = [&]( size_t c, size_t* q, const std::vector<uint8_t>& m, bool want ) -> int
		{
			const int cx = static_cast<int>( c % W ), cy = static_cast<int>( c / W );
			int       k  = 0;
			for ( int dy = -1; dy <= 1; ++dy )
				for ( int dx = -1; dx <= 1; ++dx )
				{
					if ( !dx && !dy ) continue;
					const size_t a = at( cx + dx, cy + dy ); // the grid has a margin: never off its edge
					if ( line[a] && ( m[a] != 0 ) == want ) q[k++] = a;
				}
			return k;
		};
		std::vector<uint8_t> used( N, 0 ), none( N, 0 );
		std::vector<size_t>  path;
		const double         tol2   = p.simplify * unit * p.simplify * unit;
		const double         minLen = p.minLength * unit;
		auto emit = [&]( const std::vector<size_t>& cells, bool closed )
		{
			if ( cells.size() < 2 ) return;
			TracedLine l;
			l.closed = closed;
			std::vector<double> x( cells.size() ), y( cells.size() );
			for ( size_t i = 0; i < cells.size(); ++i )
			{
				x[i] = ox + ( static_cast<double>( cells[i] % W ) + 0.5 ) * cell;
				y[i] = oy + ( static_cast<double>( cells[i] / W ) + 0.5 ) * cell;
			}
			double length = 0.0;
			for ( size_t i = 1; i < x.size(); ++i ) length += std::hypot( x[i] - x[i - 1], y[i] - y[i - 1] );
			if ( length < minLen ) return;
			std::vector<char> keep( x.size(), 0 );
			keep[0] = keep[x.size() - 1] = 1;
			if ( closed && x.size() > 3 )
			{
				const size_t mid = x.size() / 2;
				keep[mid]        = 1;
				simplifyRun( x, y, 0, mid, tol2, keep );
				simplifyRun( x, y, mid, x.size() - 1, tol2, keep );
			}
			else
			{
				simplifyRun( x, y, 0, x.size() - 1, tol2, keep );
			}
			for ( size_t i = 0; i < x.size(); ++i )
			{
				if ( !keep[i] ) continue;
				l.x.push_back( x[i] );
				l.y.push_back( y[i] );
			}
			if ( l.x.size() >= 2 ) out.push_back( std::move( l ) );
		};
		size_t q[8];
		std::vector<size_t> seeds;
		for ( size_t c = 0; c < N; ++c )
			if ( line[c] && neighbours( c, q, none, false ) == 1 ) seeds.push_back( c ); // loose ends first
		for ( size_t c = 0; c < N; ++c )
			if ( line[c] ) seeds.push_back( c );
		for ( size_t seed : seeds )
		{
			if ( used[seed] ) continue;
			path.clear();
			if ( neighbours( seed, q, used, true ) > 0 ) path.push_back( q[0] ); // a branch: from the line it leaves
			size_t cur = seed;
			int    dirX = 0, dirY = 0;
			while ( true )
			{
				used[cur] = 1;
				path.push_back( cur );
				const int k = neighbours( cur, q, used, false );
				if ( k == 0 ) break;
				const int cx = static_cast<int>( cur % W ), cy = static_cast<int>( cur / W );
				int       best = 0;
				double    bestScore = -1e9;
				for ( int i = 0; i < k; ++i )
				{
					const int    nx = static_cast<int>( q[i] % W ) - cx, ny = static_cast<int>( q[i] / W ) - cy;
					const double straight = ( dirX || dirY ) ? ( nx * dirX + ny * dirY ) / ( std::hypot( nx, ny ) * std::hypot( dirX, dirY ) ) : 0.0;
					const double score    = straight + ( ( nx == 0 || ny == 0 ) ? 0.01 : 0.0 ); // straight on; side steps before diagonal ones
					if ( score > bestScore )
					{
						bestScore = score;
						best      = i;
					}
				}
				dirX = static_cast<int>( q[best] % W ) - cx;
				dirY = static_cast<int>( q[best] / W ) - cy;
				cur  = q[best];
			}
			// back where it started: a ring
			bool closed = false;
			if ( path.size() > 4 )
			{
				const long dx = static_cast<long>( path.front() % W ) - static_cast<long>( path.back() % W );
				const long dy = static_cast<long>( path.front() / W ) - static_cast<long>( path.back() / W );
				if ( std::labs( dx ) <= 1 && std::labs( dy ) <= 1 )
				{
					path.push_back( path.front() );
					closed = true;
				}
			}
			emit( path, closed );
		}
		return out;
	}
}

