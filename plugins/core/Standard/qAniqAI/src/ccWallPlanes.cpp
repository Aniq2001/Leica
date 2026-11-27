//##########################################################################
//#                                                                        #
//#                 LEICA CLOUD MAPPER PLUGIN: qAniqAI                     #
//#                                                                        #
//##########################################################################

// S1.1: a building's walls as planes and its footprint from them (see ccWallPlanes.h). Plain C++.

#include "ccWallPlanes.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <map>
#include <numeric>
#include <string>

namespace WallPlanes
{
	namespace
	{
		const double kPi = 3.14159265358979323846;
		using BuildingOutlines::Point;
		using BuildingOutlines::Ring;
		using Mask = std::vector<unsigned char>;

		struct Grid
		{
			int    W = 0, H = 0;
			double x0 = 0.0, y0 = 0.0, cs = 1.0; //!< local units
			size_t size() const { return static_cast<size_t>( W ) * static_cast<size_t>( H ); }
			size_t at( int x, int y ) const { return static_cast<size_t>( y ) * static_cast<size_t>( W ) + static_cast<size_t>( x ); }
		};

		//! chamfer (3-4) distance in cells from every cell to the nearest 'on' cell
		std::vector<float> distanceTo( const Mask& on, int W, int H )
		{
			const float big = 1e9f;
			std::vector<float> d( on.size() );
			for ( size_t i = 0; i < on.size(); ++i ) d[i] = on[i] ? 0.0f : big;
			auto at = [W]( int x, int y ) { return static_cast<size_t>( y ) * static_cast<size_t>( W ) + static_cast<size_t>( x ); };
			for ( int y = 0; y < H; ++y )
				for ( int x = 0; x < W; ++x )
				{
					float& v = d[at( x, y )];
					if ( v == 0.0f ) continue;
					if ( x > 0 ) v = std::min( v, d[at( x - 1, y )] + 3.0f );
					if ( y > 0 )
					{
						v = std::min( v, d[at( x, y - 1 )] + 3.0f );
						if ( x > 0 ) v = std::min( v, d[at( x - 1, y - 1 )] + 4.0f );
						if ( x + 1 < W ) v = std::min( v, d[at( x + 1, y - 1 )] + 4.0f );
					}
				}
			for ( int y = H - 1; y >= 0; --y )
				for ( int x = W - 1; x >= 0; --x )
				{
					float& v = d[at( x, y )];
					if ( v == 0.0f ) continue;
					if ( x + 1 < W ) v = std::min( v, d[at( x + 1, y )] + 3.0f );
					if ( y + 1 < H )
					{
						v = std::min( v, d[at( x, y + 1 )] + 3.0f );
						if ( x + 1 < W ) v = std::min( v, d[at( x + 1, y + 1 )] + 4.0f );
						if ( x > 0 ) v = std::min( v, d[at( x - 1, y + 1 )] + 4.0f );
					}
				}
			for ( float& v : d ) v /= 3.0f;
			return d;
		}

		Mask dilate( const Mask& m, int W, int H, double r )
		{
			if ( r <= 0.0 ) return m;
			const std::vector<float> d = distanceTo( m, W, H );
			Mask out( m.size() );
			for ( size_t i = 0; i < m.size(); ++i ) out[i] = d[i] <= r ? 1 : 0;
			return out;
		}

		Mask erode( const Mask& m, int W, int H, double r )
		{
			if ( r <= 0.0 ) return m;
			Mask inv( m.size() );
			for ( size_t i = 0; i < m.size(); ++i ) inv[i] = m[i] ? 0 : 1;
			// (outside the grid is off: the border cells are next to it)
			const std::vector<float> d = distanceTo( inv, W, H );
			Mask out( m.size() );
			for ( int y = 0; y < H; ++y )
				for ( int x = 0; x < W; ++x )
				{
					const size_t i = static_cast<size_t>( y ) * W + x;
					const double toBorder = std::min( std::min( x + 1, W - x ), std::min( y + 1, H - y ) );
					out[i] = m[i] && d[i] > r && toBorder > r ? 1 : 0;
				}
			return out;
		}

		Mask closeMask( const Mask& m, int W, int H, double r ) { return erode( dilate( m, W, H, r ), W, H, r ); }
		Mask openMask( const Mask& m, int W, int H, double r ) { return dilate( erode( m, W, H, r ), W, H, r ); }

		//! the off cells not reachable from the border (4-connected) turned on
		Mask fillHoles( const Mask& m, int W, int H )
		{
			Mask reached( m.size(), 0 );
			std::vector<size_t> stack;
			auto push = [&]( int x, int y )
			{
				const size_t i = static_cast<size_t>( y ) * W + x;
				if ( !m[i] && !reached[i] ) { reached[i] = 1; stack.push_back( i ); }
			};
			for ( int x = 0; x < W; ++x ) { push( x, 0 ); push( x, H - 1 ); }
			for ( int y = 0; y < H; ++y ) { push( 0, y ); push( W - 1, y ); }
			while ( !stack.empty() )
			{
				const size_t i = stack.back();
				stack.pop_back();
				const int x = static_cast<int>( i % W ), y = static_cast<int>( i / W );
				if ( x > 0 ) push( x - 1, y );
				if ( x + 1 < W ) push( x + 1, y );
				if ( y > 0 ) push( x, y - 1 );
				if ( y + 1 < H ) push( x, y + 1 );
			}
			Mask out( m.size() );
			for ( size_t i = 0; i < m.size(); ++i ) out[i] = ( m[i] || !reached[i] ) ? 1 : 0;
			return out;
		}

		//! the cells of 'm' 4-connected to an on cell of 'seed'
		Mask componentOf( const Mask& m, const Mask& seed, int W, int H )
		{
			Mask out( m.size(), 0 );
			std::vector<size_t> stack;
			for ( size_t i = 0; i < m.size(); ++i )
				if ( m[i] && seed[i] ) { out[i] = 1; stack.push_back( i ); }
			while ( !stack.empty() )
			{
				const size_t i = stack.back();
				stack.pop_back();
				const int x = static_cast<int>( i % W ), y = static_cast<int>( i / W );
				const int nx[4] = { x - 1, x + 1, x, x }, ny[4] = { y, y, y - 1, y + 1 };
				for ( int k = 0; k < 4; ++k )
				{
					if ( nx[k] < 0 || ny[k] < 0 || nx[k] >= W || ny[k] >= H ) continue;
					const size_t j = static_cast<size_t>( ny[k] ) * W + nx[k];
					if ( m[j] && !out[j] ) { out[j] = 1; stack.push_back( j ); }
				}
			}
			return out;
		}

		//! a ring's cells (cell centres inside), by scanlines
		Mask rasterize( const Ring& ring, const Grid& g )
		{
			Mask out( g.size(), 0 );
			if ( ring.size() < 3 ) return out;
			std::vector<double> xs;
			for ( int y = 0; y < g.H; ++y )
			{
				const double cy = g.y0 + ( y + 0.5 ) * g.cs;
				xs.clear();
				for ( size_t a = 0, b = ring.size() - 1; a < ring.size(); b = a++ )
				{
					const Point& p = ring[a];
					const Point& q = ring[b];
					if ( ( p.y > cy ) != ( q.y > cy ) ) xs.push_back( p.x + ( cy - p.y ) * ( q.x - p.x ) / ( q.y - p.y ) );
				}
				std::sort( xs.begin(), xs.end() );
				for ( size_t k = 0; k + 1 < xs.size(); k += 2 )
				{
					const int xa = std::max( 0, static_cast<int>( std::ceil( ( xs[k] - g.x0 ) / g.cs - 0.5 ) ) );
					const int xb = std::min( g.W - 1, static_cast<int>( std::floor( ( xs[k + 1] - g.x0 ) / g.cs - 0.5 ) ) );
					for ( int x = xa; x <= xb; ++x ) out[g.at( x, y )] = 1;
				}
			}
			return out;
		}

		size_t countOn( const Mask& m ) { return static_cast<size_t>( std::count( m.begin(), m.end(), static_cast<unsigned char>( 1 ) ) ); }

		//! (tests) a mask as a PGM picture, north up
		void writePgm( const std::string& path, const Mask& m, int W, int H )
		{
			std::FILE* f = std::fopen( path.c_str(), "wb" );
			if ( !f ) return;
			std::fprintf( f, "P5\n%d %d\n255\n", W, H );
			std::vector<unsigned char> row( static_cast<size_t>( W ) );
			for ( int y = H - 1; y >= 0; --y )
			{
				for ( int x = 0; x < W; ++x ) row[static_cast<size_t>( x )] = static_cast<unsigned char>( m[static_cast<size_t>( y ) * W + x] ? 255 : 0 );
				std::fwrite( row.data(), 1, row.size(), f );
			}
			std::fclose( f );
		}

		//! the outer boundary of a mask's largest 4-connected part (holes ignored), counter-clockwise, in cell-corner units
		std::vector<std::pair<int, int>> traceOuter( const Mask& m, int W, int H )
		{
			// directed boundary edges with the inside on the left; from each vertex at most two leave (a pinch)
			const int VW = W + 1;
			std::vector<int> next1( static_cast<size_t>( VW ) * ( H + 1 ), -1 ), next2( next1.size(), -1 );
			auto vid = [VW]( int x, int y ) { return y * VW + x; };
			auto on = [&]( int x, int y ) { return x >= 0 && y >= 0 && x < W && y < H && m[static_cast<size_t>( y ) * W + x]; };
			auto add = [&]( int a, int b ) { if ( next1[static_cast<size_t>( a )] < 0 ) next1[static_cast<size_t>( a )] = b; else next2[static_cast<size_t>( a )] = b; };
			int start = -1;
			for ( int y = 0; y < H; ++y )
				for ( int x = 0; x < W; ++x )
				{
					if ( !on( x, y ) ) continue;
					if ( !on( x, y - 1 ) ) { add( vid( x, y ), vid( x + 1, y ) ); if ( start < 0 ) start = vid( x, y ); }
					if ( !on( x + 1, y ) ) add( vid( x + 1, y ), vid( x + 1, y + 1 ) );
					if ( !on( x, y + 1 ) ) add( vid( x + 1, y + 1 ), vid( x, y + 1 ) );
					if ( !on( x - 1, y ) ) add( vid( x, y + 1 ), vid( x, y ) );
				}
			std::vector<std::pair<int, int>> out;
			if ( start < 0 ) return out;
			int cur = start, prev = -1;
			const size_t guard = next1.size() * 2 + 8;
			for ( size_t steps = 0; steps < guard; ++steps )
			{
				out.emplace_back( cur % VW, cur / VW );
				int a = next1[static_cast<size_t>( cur )], b = next2[static_cast<size_t>( cur )], nxt = a;
				if ( b >= 0 && prev >= 0 )
				{
					// a pinch: the left turn keeps to this part
					const int dx = cur % VW - prev % VW, dy = cur / VW - prev / VW;
					const int ax = a % VW - cur % VW, ay = a / VW - cur / VW;
					const int cross = dx * ay - dy * ax;
					nxt = cross > 0 ? a : b;
				}
				if ( nxt < 0 ) break;
				if ( nxt == next1[static_cast<size_t>( cur )] ) next1[static_cast<size_t>( cur )] = next2[static_cast<size_t>( cur )], next2[static_cast<size_t>( cur )] = -1;
				else next2[static_cast<size_t>( cur )] = -1;
				prev = cur;
				cur  = nxt;
				if ( cur == start ) break;
			}
			// only the corners (where the direction changes)
			std::vector<std::pair<int, int>> corners;
			const size_t n = out.size();
			for ( size_t i = 0; i < n; ++i )
			{
				const auto& p = out[( i + n - 1 ) % n];
				const auto& c = out[i];
				const auto& q = out[( i + 1 ) % n];
				if ( ( c.first - p.first ) * ( q.second - c.second ) - ( c.second - p.second ) * ( q.first - c.first ) != 0 ) corners.push_back( c );
			}
			return corners;
		}

		double segDist( const Point& p, const Point& a, const Point& b )
		{
			const double vx = b.x - a.x, vy = b.y - a.y, l2 = vx * vx + vy * vy;
			const double t = l2 > 0.0 ? std::max( 0.0, std::min( 1.0, ( ( p.x - a.x ) * vx + ( p.y - a.y ) * vy ) / l2 ) ) : 0.0;
			return std::hypot( p.x - a.x - t * vx, p.y - a.y - t * vy );
		}

		void dpRange( const Ring& r, size_t i0, size_t i1, double tol, std::vector<char>& keep )
		{
			if ( i1 <= i0 + 1 ) return;
			double best = -1.0;
			size_t at = i0;
			for ( size_t i = i0 + 1; i < i1; ++i )
			{
				const double d = segDist( r[i], r[i0], r[i1 % r.size()] );
				if ( d > best ) { best = d; at = i; }
			}
			if ( best > tol )
			{
				keep[at] = 1;
				dpRange( r, i0, at, tol, keep );
				dpRange( r, at, i1, tol, keep );
			}
		}

		Ring simplify( const Ring& r, double tol )
		{
			if ( r.size() < 4 ) return r;
			// split at the corner farthest from the first
			size_t far = 0;
			double best = -1.0;
			for ( size_t i = 1; i < r.size(); ++i )
			{
				const double d = std::hypot( r[i].x - r[0].x, r[i].y - r[0].y );
				if ( d > best ) { best = d; far = i; }
			}
			std::vector<char> keep( r.size(), 0 );
			keep[0] = keep[far] = 1;
			dpRange( r, 0, far, tol, keep );
			dpRange( r, far, r.size(), tol, keep );
			Ring out;
			for ( size_t i = 0; i < r.size(); ++i ) if ( keep[i] ) out.push_back( r[i] );
			return out;
		}

		double ringArea( const Ring& r )
		{
			if ( r.size() < 3 ) return 0.0;
			const double ox = r[0].x, oy = r[0].y;
			double a = 0.0;
			for ( size_t i = 0; i < r.size(); ++i )
			{
				const Point& p = r[i];
				const Point& q = r[( i + 1 ) % r.size()];
				a += ( p.x - ox ) * ( q.y - oy ) - ( q.x - ox ) * ( p.y - oy );
			}
			return 0.5 * a;
		}

		bool segmentsCross( const Point& a, const Point& b, const Point& c, const Point& d )
		{
			auto orient = []( const Point& p, const Point& q, const Point& r ) { return ( q.x - p.x ) * ( r.y - p.y ) - ( q.y - p.y ) * ( r.x - p.x ); };
			const double o1 = orient( a, b, c ), o2 = orient( a, b, d ), o3 = orient( c, d, a ), o4 = orient( c, d, b );
			return ( ( o1 > 0 ) != ( o2 > 0 ) ) && ( ( o3 > 0 ) != ( o4 > 0 ) ) && o1 != 0 && o2 != 0 && o3 != 0 && o4 != 0;
		}

		bool selfCrossing( const Ring& r )
		{
			const size_t n = r.size();
			if ( n > 2000 ) return false; // (not checked: too many)
			for ( size_t i = 0; i < n; ++i )
				for ( size_t j = i + 2; j < n; ++j )
				{
					if ( i == 0 && j + 1 == n ) continue;
					if ( segmentsCross( r[i], r[( i + 1 ) % n], r[j], r[( j + 1 ) % n] ) ) return true;
				}
			return false;
		}

		//! a straight line: a point on it and its unit direction
		struct Line
		{
			double px = 0.0, py = 0.0, dx = 1.0, dy = 0.0;
			bool   fitted = false;
		};

		bool intersect( const Line& a, const Line& b, Point& at )
		{
			const double den = a.dx * b.dy - a.dy * b.dx;
			if ( std::fabs( den ) < 1e-9 ) return false;
			const double t = ( ( b.px - a.px ) * b.dy - ( b.py - a.py ) * b.dx ) / den;
			at = { a.px + t * a.dx, a.py + t * a.dy };
			return true;
		}

		Point project( const Point& p, const Line& l )
		{
			const double t = ( p.x - l.px ) * l.dx + ( p.y - l.py ) * l.dy;
			return { l.px + t * l.dx, l.py + t * l.dy };
		}

		double angleBetween( double dx1, double dy1, double dx2, double dy2 ) //!< unsigned, mod 180, degrees
		{
			double a = std::fabs( std::atan2( dx1 * dy2 - dy1 * dx2, dx1 * dx2 + dy1 * dy2 ) ) * 180.0 / kPi;
			if ( a > 90.0 ) a = 180.0 - a;
			return a;
		}

		//! drops repeated corners, corners on a straight line through their neighbours (within 'flat') and edges under 'shortest'
		Ring tidy( Ring r, double flat, double shortest )
		{
			for ( bool changed = true; changed && r.size() > 3; )
			{
				changed = false;
				for ( size_t i = 0; i < r.size() && r.size() > 3; ++i )
				{
					const size_t n = r.size();
					const Point& p = r[( i + n - 1 ) % n];
					const Point& c = r[i];
					const Point& q = r[( i + 1 ) % n];
					if ( std::hypot( q.x - c.x, q.y - c.y ) < shortest )
					{
						r[i] = { 0.5 * ( c.x + q.x ), 0.5 * ( c.y + q.y ) };
						r.erase( r.begin() + static_cast<std::ptrdiff_t>( ( i + 1 ) % n ) );
						changed = true;
						break;
					}
					const double L = std::hypot( q.x - p.x, q.y - p.y );
					const double off = L > 0.0 ? std::fabs( ( c.x - p.x ) * ( q.y - p.y ) - ( c.y - p.y ) * ( q.x - p.x ) ) / L : 0.0;
					const bool between = ( c.x - p.x ) * ( q.x - p.x ) + ( c.y - p.y ) * ( q.y - p.y ) >= 0.0 && ( c.x - q.x ) * ( p.x - q.x ) + ( c.y - q.y ) * ( p.y - q.y ) >= 0.0;
					if ( off < flat && between )
					{
						r.erase( r.begin() + static_cast<std::ptrdiff_t>( i ) );
						changed = true;
						break;
					}
				}
			}
			return r;
		}

		double median( std::vector<double> v )
		{
			if ( v.empty() ) return 0.0;
			const size_t k = v.size() / 2;
			std::nth_element( v.begin(), v.begin() + static_cast<std::ptrdiff_t>( k ), v.end() );
			return v[k];
		}
	}

	std::vector<double> MainDirections( const Ring& ring, double tolDeg )
	{
		std::vector<double> out;
		const size_t n = ring.size();
		if ( n < 2 ) return out;
		std::vector<double> ang( n ), wt( n );
		double total = 0.0;
		for ( size_t i = 0; i < n; ++i )
		{
			const Point& a = ring[i];
			const Point& b = ring[( i + 1 ) % n];
			double t = std::atan2( b.y - a.y, b.x - a.x );
			while ( t < 0.0 ) t += kPi;
			while ( t >= kPi ) t -= kPi;
			ang[i] = t;
			wt[i]  = ( b.x - a.x ) * ( b.x - a.x ) + ( b.y - a.y ) * ( b.y - a.y );
			total += wt[i];
		}
		if ( total <= 0.0 ) return out;
		std::vector<char> used( n, 0 );
		const double tol = tolDeg * kPi / 180.0;
		auto diff = []( double a, double b ) { double d = std::fabs( a - b ); while ( d > kPi ) d -= kPi; return std::min( d, kPi - d ); };
		for ( int k = 0; k < 4; ++k )
		{
			// the direction holding the most weight within the tolerance (tried at each edge's own direction)
			double best = -1.0;
			size_t at = 0;
			for ( size_t i = 0; i < n; ++i )
			{
				if ( used[i] ) continue;
				double w = 0.0;
				for ( size_t j = 0; j < n; ++j ) if ( !used[j] && diff( ang[i], ang[j] ) <= tol ) w += wt[j];
				if ( w > best ) { best = w; at = i; }
			}
			if ( best < 0.0 || ( k > 0 && best < 0.05 * total ) ) break;
			double sx = 0.0, sy = 0.0;
			for ( size_t j = 0; j < n; ++j )
				if ( !used[j] && diff( ang[at], ang[j] ) <= tol )
				{
					sx += wt[j] * std::cos( 2.0 * ang[j] );
					sy += wt[j] * std::sin( 2.0 * ang[j] );
					used[j] = 1;
				}
			double m = 0.5 * std::atan2( sy, sx );
			while ( m < 0.0 ) m += kPi;
			out.push_back( m );
		}
		return out;
	}

	std::vector<MainSide> MainSides( const Ring& ringIn, double metre )
	{
		std::vector<MainSide> out;
		Ring ring = ringIn;
		if ( ring.size() < 3 ) return out;
		if ( ringArea( ring ) < 0.0 ) std::reverse( ring.begin(), ring.end() );
		const size_t n = ring.size();
		const std::vector<double> mains = MainDirections( ring, 15.0 );
		auto diff = []( double a, double b ) { double d = std::fabs( a - b ); while ( d > kPi ) d -= kPi; return std::min( d, kPi - d ); };
		// 1-2: each edge's direction (the way round), a main one taken exactly
		std::vector<double> len( n ), dirX( n ), dirY( n ), midX( n ), midY( n );
		for ( size_t i = 0; i < n; ++i )
		{
			const Point& a = ring[i];
			const Point& b = ring[( i + 1 ) % n];
			len[i] = std::hypot( b.x - a.x, b.y - a.y );
			double t = std::atan2( b.y - a.y, b.x - a.x );
			double tm = t;
			while ( tm < 0.0 ) tm += kPi;
			while ( tm >= kPi ) tm -= kPi;
			for ( double m : mains )
				if ( diff( tm, m ) <= 15.0 * kPi / 180.0 )
				{
					// the main direction the same way round as the edge
					const double c1 = std::cos( m ), s1 = std::sin( m );
					t = ( c1 * std::cos( t ) + s1 * std::sin( t ) ) >= 0.0 ? m : m + kPi;
					break;
				}
			dirX[i] = std::cos( t );
			dirY[i] = std::sin( t );
			midX[i] = 0.5 * ( a.x + b.x );
			midY[i] = 0.5 * ( a.y + b.y );
		}
		auto turn = [&]( size_t i, size_t j ) // (degrees, 0 to 180: the way round counts)
		{ return std::acos( std::max( -1.0, std::min( 1.0, dirX[i] * dirX[j] + dirY[i] * dirY[j] ) ) ) * 180.0 / kPi; };
		// 3: the start
		const double two = 2.0 * metre;
		size_t start = n;
		for ( size_t i = 0; i < n && start == n; ++i )
		{
			if ( len[i] < two ) continue;
			size_t p = ( i + n - 1 ) % n;
			size_t guard = 0;
			while ( len[p] < two && guard++ < n ) p = ( p + n - 1 ) % n;
			if ( p != i && turn( p, i ) > 15.0 ) start = i;
		}
		if ( start == n ) start = static_cast<size_t>( std::max_element( len.begin(), len.end() ) - len.begin() );
		// 4-5: the walk
		std::vector<std::vector<size_t>> sides;
		size_t k = 0;
		while ( k < n )
		{
			const size_t first = ( start + k ) % n;
			std::vector<size_t> side{ first };
			++k;
			while ( k < n )
			{
				const size_t e = ( start + k ) % n;
				auto belongs = [&]( size_t j )
				{
					if ( turn( first, j ) > 15.0 ) return false;
					const double off = std::fabs( ( midX[j] - ring[first].x ) * dirY[first] - ( midY[j] - ring[first].y ) * dirX[first] );
					return off <= 1.5 * metre;
				};
				if ( belongs( e ) ) { side.push_back( e ); ++k; continue; }
				// short pieces of another direction, 8 at most, followed by an edge of the side
				size_t m = 0;
				while ( m < 8 && k + m < n && len[( start + k + m ) % n] < two && !belongs( ( start + k + m ) % n ) ) ++m;
				if ( m > 0 && k + m < n && belongs( ( start + k + m ) % n ) )
				{
					for ( size_t q = 0; q <= m; ++q ) side.push_back( ( start + k + q ) % n );
					k += m + 1;
					continue;
				}
				break;
			}
			sides.push_back( side );
		}
		// 6-7: each side's line and ends
		for ( const std::vector<size_t>& side : sides )
		{
			MainSide s;
			s.first = side.front();
			s.last  = side.back();
			const size_t f = side.front();
			const double dx = dirX[f], dy = dirY[f];
			const double nx = dy, ny = -dx; // outside (right of a counter-clockwise ring)
			// offsets of the side's own-direction edges (the pieces of other directions are not the wall)
			std::map<long, double> bins;
			std::vector<std::pair<double, double>> offs; // (offset, length)
			for ( size_t e : side )
			{
				if ( turn( f, e ) > 15.0 ) continue;
				const double o = ( midX[e] - ring[f].x ) * nx + ( midY[e] - ring[f].y ) * ny;
				offs.emplace_back( o, len[e] );
				bins[static_cast<long>( std::floor( o / ( 0.1 * metre ) ) )] += len[e];
			}
			double plane = 0.0;
			if ( !bins.empty() )
			{
				long best = bins.begin()->first;
				double most = -1.0;
				for ( const auto& b : bins ) if ( b.second > most ) { most = b.second; best = b.first; }
				const double centre = ( best + 0.5 ) * 0.1 * metre;
				double sw = 0.0, so = 0.0;
				for ( const auto& o : offs ) if ( std::fabs( o.first - centre ) <= 0.15 * metre ) { sw += o.second; so += o.second * o.first; }
				plane = sw > 0.0 ? so / sw : centre;
			}
			s.dx = dx;
			s.dy = dy;
			s.px = ring[f].x + plane * nx;
			s.py = ring[f].y + plane * ny;
			const Point& A = ring[side.front()];
			const Point& B = ring[( side.back() + 1 ) % n];
			const double ta = ( A.x - s.px ) * dx + ( A.y - s.py ) * dy, tb = ( B.x - s.px ) * dx + ( B.y - s.py ) * dy;
			s.ax = s.px + ta * dx; s.ay = s.py + ta * dy;
			s.bx = s.px + tb * dx; s.by = s.py + tb * dy;
			s.length = tb - ta;
			out.push_back( s );
		}
		return out;
	}

	Result Find( const std::vector<WallPoint>& points, const Ring& seedRing, const std::vector<Ring>& others, const Params& p )
	{
		Result res;
		const double unit = p.unit > 0.0 ? p.unit : 1.0;
		if ( seedRing.size() < 3 || points.empty() ) { res.why = "no outline or no points"; return res; }
		Ring seed;
		for ( const Point& q : seedRing ) seed.push_back( { q.x - p.originX, q.y - p.originY } );
		if ( ringArea( seed ) < 0.0 ) std::reverse( seed.begin(), seed.end() );
		res.seedArea = std::fabs( ringArea( seed ) ) / ( unit * unit );
		// ---- the grid ----
		double x0 = seed[0].x, y0 = seed[0].y, x1 = x0, y1 = y0;
		for ( const Point& q : seed ) { x0 = std::min( x0, q.x ); y0 = std::min( y0, q.y ); x1 = std::max( x1, q.x ); y1 = std::max( y1, q.y ); }
		const double reach = p.reach * unit;
		Grid g;
		double cellM = p.cell;
		for ( ;; )
		{
			g.cs = cellM * unit;
			g.x0 = x0 - reach - 2.0 * g.cs;
			g.y0 = y0 - reach - 2.0 * g.cs;
			g.W  = static_cast<int>( std::ceil( ( x1 - x0 + 2.0 * reach ) / g.cs ) ) + 4;
			g.H  = static_cast<int>( std::ceil( ( y1 - y0 + 2.0 * reach ) / g.cs ) ) + 4;
			if ( g.size() <= 30000000 || cellM >= 0.5 ) break;
			cellM *= 2.0;
		}
		const int W = g.W, H = g.H;
		const double m1 = 1.0 / cellM; // cells a metre
		// ---- 1. the upright surfaces in the two bands ----
		const double Hb   = std::max( 0.0, p.height );
		const double lowA = 0.3, lowB = std::max( 2.0, std::min( 5.5, 0.45 * Hb ) );
		const bool   twoBands = Hb >= 7.0;
		const double midA = 0.45 * Hb, midB = 0.70 * Hb;
		std::vector<uint16_t> cntL( g.size(), 0 ), cntM( g.size(), 0 );
		std::vector<float> loL( g.size(), 1e9f ), hiL( g.size(), -1e9f ), loM( g.size(), 1e9f ), hiM( g.size(), -1e9f );
		// the roof cover, on 0.5 m blocks: the highest point over each (unknown where nothing was seen)
		const int B = std::max( 1, static_cast<int>( std::lround( 0.5 / cellM ) ) );
		const int BW = ( W + B - 1 ) / B, BH = ( H + B - 1 ) / B;
		std::vector<float> blockTop( static_cast<size_t>( BW ) * BH, -1e9f );
		for ( const WallPoint& q : points )
		{
			if ( q.green ) continue;
			const int cx = static_cast<int>( std::floor( ( q.x - g.x0 ) / g.cs ) ), cy = static_cast<int>( std::floor( ( q.y - g.y0 ) / g.cs ) );
			if ( cx < 0 || cy < 0 || cx >= W || cy >= H ) continue;
			const size_t c = g.at( cx, cy );
			const size_t bc = static_cast<size_t>( cy / B ) * BW + static_cast<size_t>( cx / B );
			blockTop[bc] = std::max( blockTop[bc], q.h );
			if ( q.h >= lowA && q.h <= lowB )
			{
				if ( cntL[c] < 65535 ) ++cntL[c];
				loL[c] = std::min( loL[c], q.h );
				hiL[c] = std::max( hiL[c], q.h );
			}
			if ( twoBands && q.h >= midA && q.h <= midB )
			{
				if ( cntM[c] < 65535 ) ++cntM[c];
				loM[c] = std::min( loM[c], q.h );
				hiM[c] = std::max( hiM[c], q.h );
			}
		}
		Mask wallL( g.size(), 0 ), wallM( g.size(), 0 );
		for ( size_t c = 0; c < g.size(); ++c )
		{
			// (a metre of upright surface or more: a wall over an arch or a door is seen only above it)
			wallL[c] = cntL[c] >= 3 && hiL[c] - loL[c] >= std::min( 1.0, 0.6 * ( lowB - lowA ) ) ? 1 : 0;
			if ( twoBands ) wallM[c] = cntM[c] >= 3 && hiM[c] - loM[c] >= std::min( 1.0, 0.6 * ( midB - midA ) ) ? 1 : 0;
		}
		std::vector<uint16_t>().swap( cntL );
		std::vector<uint16_t>().swap( cntM );
		std::vector<float>().swap( loL );
		std::vector<float>().swap( loM );
		std::vector<float>().swap( hiL );
		std::vector<float>().swap( hiM );
		// other buildings' cells (60 m2 or more) are theirs
		Mask blocked( g.size(), 0 );
		for ( const Ring& o : others )
		{
			Ring r;
			for ( const Point& q : o ) r.push_back( { q.x - p.originX, q.y - p.originY } );
			if ( std::fabs( ringArea( r ) ) / ( unit * unit ) < 60.0 ) continue;
			const Mask m = rasterize( r, g );
			for ( size_t c = 0; c < g.size(); ++c ) if ( m[c] ) blocked[c] = 1;
		}
		for ( size_t c = 0; c < g.size(); ++c ) if ( blocked[c] ) wallL[c] = wallM[c] = 0;
		res.wallCellsLow = countOn( wallL );
		res.wallCellsMid = countOn( wallM );
		// ---- 2. the inside ----
		const Mask seed0 = rasterize( seed, g );
		if ( countOn( seed0 ) == 0 ) { res.why = "outline smaller than a cell"; return res; }
		// the overhang: how far inside the outline the walls stand (the median over its edge cells with a wall inside within 2 m)
		{
			Mask wallIn( g.size(), 0 );
			for ( size_t c = 0; c < g.size(); ++c ) wallIn[c] = ( wallL[c] || wallM[c] ) && seed0[c];
			const std::vector<float> d = distanceTo( wallIn, W, H );
			std::vector<double> ds;
			size_t edgeCells = 0;
			for ( int y = 1; y + 1 < H; ++y )
				for ( int x = 1; x + 1 < W; ++x )
				{
					const size_t c = g.at( x, y );
					if ( !seed0[c] || ( seed0[c - 1] && seed0[c + 1] && seed0[c - W] && seed0[c + W] ) ) continue;
					++edgeCells;
					if ( d[c] <= 2.0 * m1 ) ds.push_back( d[c] / m1 );
				}
			res.overhang = edgeCells > 0 && ds.size() >= 0.3 * edgeCells ? std::min( 1.5, median( ds ) + 0.1 ) : 0.0;
		}
		Mask seedIn = erode( seed0, W, H, res.overhang * m1 );
		if ( countOn( seedIn ) < 0.2 * countOn( seed0 ) ) seedIn = seed0;
		// (main = the main walls' band: a window gap up to 2.5 m bridged, and the roof-first outline is no part of it, only its
		// anchor: it only tells which part of the walls at the ground is an overhang)
		auto inside = [&]( const Mask& walls, bool main, int need )
		{
			Mask m = closeMask( walls, W, H, ( main ? 1.25 : 0.75 ) * m1 );
			// a cell with a wall every way it looks (the 8 directions of the grid) is inside, so a gap in the walls (a wall the scan
			// missed, an open door) leaks only along a few thin lines, closed below; a cell in a recess (between two towers) sees
			// out one way at least and stays outside
			{
				// (the rays look at the walls with their gaps up to 3 m bridged - a face hidden behind a canopy, a wide doorway - so a
				// building's long middle is not cut by a line seeing out through one)
				const Mask seenWalls = closeMask( walls, W, H, 1.5 * m1 );
				std::vector<unsigned char> votes( g.size(), 0 );
				Mask hit( g.size() );
				const int dirs[8][2] = { { 1, 0 }, { -1, 0 }, { 0, 1 }, { 0, -1 }, { 1, 1 }, { 1, -1 }, { -1, 1 }, { -1, -1 } };
				for ( const auto& d : dirs )
				{
					const int dx = d[0], dy = d[1];
					for ( int yi = 0; yi < H; ++yi )
					{
						const int y = dy > 0 ? H - 1 - yi : yi;
						for ( int xi = 0; xi < W; ++xi )
						{
							const int x = dx > 0 ? W - 1 - xi : xi;
							const size_t c = g.at( x, y );
							const int nx = x + dx, ny = y + dy;
							hit[c] = seenWalls[c] || ( nx >= 0 && ny >= 0 && nx < W && ny < H && hit[g.at( nx, ny )] ) ? 1 : 0;
						}
					}
					for ( size_t c = 0; c < g.size(); ++c ) votes[c] = static_cast<unsigned char>( votes[c] + hit[c] );
				}
				// (7 of the 8: a cell seeing out through one gap of the walls only is still inside - else each gap leaves a line of
				// "outside" across the building; a recess open on one side sees out three ways or more)
				for ( size_t c = 0; c < g.size(); ++c ) if ( votes[c] >= need ) m[c] = 1;
				// (the lines seeing out through a gap, closed: up to 2 m wide in the main walls' band)
				m = closeMask( m, W, H, ( main ? 1.0 : 0.5 ) * m1 );
			}
			if ( !main ) for ( size_t c = 0; c < g.size(); ++c ) if ( seedIn[c] ) m[c] = 1;
			m = fillHoles( closeMask( m, W, H, 0.75 * m1 ), W, H );
			for ( size_t c = 0; c < g.size(); ++c ) if ( blocked[c] ) m[c] = 0;
			return componentOf( m, seedIn, W, H );
		};
		Mask M = inside( wallL, false, 8 );
		Mask stripsAll( g.size(), 0 ); // (the overhang strips left out)
		if ( !p.debug.empty() )
		{
			writePgm( p.debug + "_wallL.pgm", wallL, W, H );
			writePgm( p.debug + "_wallM.pgm", wallM, W, H );
			writePgm( p.debug + "_seed.pgm", seedIn, W, H );
			writePgm( p.debug + "_Mlow.pgm", M, W, H );
		}
		if ( twoBands && p.arcadeDepth > 0.0 && res.wallCellsMid > 0 )
		{
			const Mask Mm = inside( wallM, true, 7 );
			// (the overhang strips against the strict inside - every way walls: an arcade's bay sees out through its arch one way)
			const Mask MmStrict = inside( wallM, true, 8 );
			if ( !p.debug.empty() ) writePgm( p.debug + "_Mmid.pgm", Mm, W, H );
			if ( countOn( Mm ) >= 0.5 * countOn( M ) )
			{
				// (what the main walls close in is inside, though the walls at the ground were hidden there - under a canopy, behind
				// a porch's posts)
				for ( size_t c = 0; c < g.size(); ++c ) if ( Mm[c] ) M[c] = 1;
				M = componentOf( fillHoles( M, W, H ), seedIn, W, H );
				// the walls at the ground standing out in front of the main walls in a strip up to arcadeDepth deep: an overhang
				Mask D( g.size(), 0 );
				for ( size_t c = 0; c < g.size(); ++c ) D[c] = M[c] && !MmStrict[c];
				const Mask wide = openMask( D, W, H, 0.5 * p.arcadeDepth * m1 );
				Mask thin( g.size(), 0 );
				for ( size_t c = 0; c < g.size(); ++c ) thin[c] = D[c] && !wide[c];
				// (a strip only: under 0.5 m2 of it is the ragged edge between the two bands, kept; and only a strip standing in
				// front of a main wall - against its wall cells - is an overhang)
				Mask thinOpen = openMask( thin, W, H, 0.25 * m1 );
				{
					// (and its outer face low: under half of it by a main wall's cells - a tower the main band did not close stands
					// tall all round)
					const Mask mainNear = dilate( wallM, W, H, 0.5 * m1 );
					// (on trial, "open_front": an arcade's front is open - its points 0.5 to 2 m up, within 0.5 m of its front, fill 80 % of
					// its 0.25 m columns or less; a solid ground floor standing out under a set-back facade, a podium's shop front, is no
					// overhang. Off by default: on St Peter's scans the arcade's fronts read 90-100 % filled this way)
					std::vector<unsigned char> lowCount( g.size(), 0 ); // points 0.5 to 2 m up, a cell
					for ( const WallPoint& q : points )
					{
						if ( q.green || q.h < 0.5f || q.h > 2.0f ) continue;
						const int cx = static_cast<int>( std::floor( ( q.x - g.x0 ) / g.cs ) ), cy = static_cast<int>( std::floor( ( q.y - g.y0 ) / g.cs ) );
						if ( cx < 0 || cy < 0 || cx >= W || cy >= H ) continue;
						unsigned char& v = lowCount[g.at( cx, cy )];
						if ( v < 255 ) ++v;
					}
					Mask outsideM( g.size() );
					for ( size_t c = 0; c < g.size(); ++c ) outsideM[c] = M[c] ? 0 : 1;
					const std::vector<float> toOutside = distanceTo( outsideM, W, H );
					const std::vector<float> toMain = distanceTo( wallM, W, H ); // (the strip's front: its outer edge farthest from the main wall)
					Mask keep( g.size(), 0 ), left = thinOpen;
					std::vector<std::vector<size_t>> candidates; // (open_face: the strips its cue decides on, together)
					for ( int guard = 0; guard < 512 && countOn( left ) > 0; ++guard )
					{
						Mask one( g.size(), 0 );
						for ( size_t c = 0; c < g.size(); ++c ) if ( left[c] ) { one[c] = 1; break; }
						one = componentOf( left, one, W, H );
						bool against = false;
						size_t outer = 0, outerTall = 0;
						for ( int y = 1; y + 1 < H; ++y )
							for ( int x = 1; x + 1 < W; ++x )
							{
								const size_t c = g.at( x, y );
								if ( !one[c] ) continue;
								left[c] = 0;
								against = against || mainNear[c];
								if ( !M[c - 1] || !M[c + 1] || !M[c - W] || !M[c + W] )
								{
									++outer;
									if ( mainNear[c] ) ++outerTall;
								}
							}
						// (and on the building's outer edge: a strip inside it - a line of the main walls' inside that leaked - is no overhang)
						size_t nearOut = 0, cellsOne = 0, edgeCells = 0, nearOutSolid = 0;
						float deepest = 0.0f;
						for ( size_t c = 0; c < g.size(); ++c ) if ( one[c] && toMain[c] < 1e8f ) deepest = std::max( deepest, toMain[c] );
						// its front: next to the outside and within 0.5 m of its deepest from the main wall (not its sides); seen square on
						// (along the front's own direction), the share of 0.25 m columns with points 0.5 to 2 m up within 0.5 m of it
						std::vector<size_t> front;
						double fx = 0.0, fy = 0.0;
						for ( size_t c = 0; c < g.size(); ++c )
							if ( one[c] )
							{
								++cellsOne;
								if ( toOutside[c] <= 0.3 * m1 ) ++nearOut;
								if ( toOutside[c] <= 1.0 && toMain[c] >= deepest - 0.5 * m1 ) { front.push_back( c ); fx += static_cast<double>( c % W ); fy += static_cast<double>( c / W ); }
							}
						bool openFront = !p.openFront && !p.openFace;
						if ( !openFront && !p.openFace && front.size() >= 5 )
						{
							fx /= front.size(); fy /= front.size();
							double sxx = 0.0, sxy = 0.0, syy = 0.0;
							for ( size_t c : front )
							{
								const double ex = static_cast<double>( c % W ) - fx, ey = static_cast<double>( c / W ) - fy;
								sxx += ex * ex; sxy += ex * ey; syy += ey * ey;
							}
							const double th = 0.5 * std::atan2( 2.0 * sxy, sxx - syy ), ux = std::cos( th ), uy = std::sin( th );
							double u0 = 1e30, u1 = -1e30;
							for ( size_t c : front )
							{
								const double u = ( static_cast<double>( c % W ) - fx ) * ux + ( static_cast<double>( c / W ) - fy ) * uy;
								u0 = std::min( u0, u ); u1 = std::max( u1, u );
							}
							const double colW = 0.25 * m1; // (cells)
							const int ncol = std::max( 1, static_cast<int>( std::ceil( ( u1 - u0 ) / colW ) ) );
							std::vector<int> colSum( static_cast<size_t>( ncol ), 0 );
							Mask fm( g.size(), 0 );
							for ( size_t c : front ) fm[c] = 1;
							fm = dilate( fm, W, H, 0.5 * m1 );
							for ( size_t c = 0; c < g.size(); ++c )
							{
								if ( !fm[c] || !lowCount[c] ) continue;
								const double u = ( static_cast<double>( c % W ) - fx ) * ux + ( static_cast<double>( c / W ) - fy ) * uy;
								const int k = static_cast<int>( ( u - u0 ) / colW );
								if ( k >= 0 && k < ncol ) colSum[static_cast<size_t>( k )] += lowCount[c];
							}
							for ( int k = 0; k < ncol; ++k ) nearOutSolid += colSum[static_cast<size_t>( k )] >= 3 ? 1 : 0;
							edgeCells = static_cast<size_t>( ncol );
							openFront = nearOutSolid <= 0.8 * edgeCells;
						}
						if ( !p.debug.empty() )
						{
							double sx = 0.0, sy = 0.0;
							for ( size_t c = 0; c < g.size(); ++c ) if ( one[c] ) { sx += static_cast<double>( c % W ); sy += static_cast<double>( c / W ); }
							std::fprintf( stderr, "STRIP at %.1f %.1f: %zu cells, against %d, outer %zu tall %zu, near the outside %zu, edge %zu (solid %zu)\n", g.x0 + sx / cellsOne * g.cs + p.originX,
							              g.y0 + sy / cellsOne * g.cs + p.originY, cellsOne, against ? 1 : 0, outer, outerTall, nearOut, edgeCells, nearOutSolid );
						}
						const bool strip = against && outerTall < 0.5 * outer && nearOut >= 0.03 * cellsOne && nearOut >= 20;
						if ( strip && p.openFace )
						{
							// (the open-face cue looks at an arcade as a whole, below: its bays come as pieces parted by its buttresses)
							std::vector<size_t> cells;
							for ( size_t c = 0; c < g.size(); ++c ) if ( one[c] ) cells.push_back( c );
							candidates.push_back( std::move( cells ) );
						}
						else if ( strip && openFront )
							for ( size_t c = 0; c < g.size(); ++c ) if ( one[c] ) keep[c] = 1;
					}
					// (26 Nov 2026, on trial "open_face": the open-face cue in place of the fill's) the strips standing out along one side - an arcade's
					// bays between its buttresses, gaps up to 1.5 m bridged - seen square on along the line through their front (next to the outside,
					// within a metre of their deepest from the main wall), as far as they reach: a regular row of openings between piers 0.5 to 2 m up,
					// seen through or darker than the piers (OpenFaceRow) - an overhang; a solid front (a podium's shops, a lean-to's wall) shows
					// none: kept in the footprint
					if ( p.openFace && !candidates.empty() )
					{
						Mask cand( g.size(), 0 );
						for ( const std::vector<size_t>& cs : candidates ) for ( size_t c : cs ) cand[c] = 1;
						const Mask groups = closeMask( cand, W, H, 0.75 * m1 );
						std::vector<int> groupOf( g.size(), -1 );
						std::vector<char> groupOpen;
						for ( size_t start = 0; start < g.size(); ++start )
						{
							if ( !cand[start] || groupOf[start] >= 0 ) continue;
							Mask seedOne( g.size(), 0 );
							seedOne[start] = 1;
							const Mask grp = componentOf( groups, seedOne, W, H );
							const int id = static_cast<int>( groupOpen.size() );
							size_t n = 0;
							double sx = 0.0, sy = 0.0;
							float deepest = 0.0f;
							for ( size_t c = 0; c < g.size(); ++c )
								if ( grp[c] && cand[c] )
								{
									groupOf[c] = id;
									++n;
									sx += static_cast<double>( c % W ); sy += static_cast<double>( c / W );
									if ( toMain[c] < 1e8f ) deepest = std::max( deepest, toMain[c] );
								}
							sx /= std::max<size_t>( 1, n ); sy /= std::max<size_t>( 1, n );
							std::vector<size_t> front;
							double cx = 0.0, cy = 0.0;
							for ( size_t c = 0; c < g.size(); ++c )
								if ( grp[c] && cand[c] && toOutside[c] <= 1.0 && toMain[c] >= deepest - 1.0 * m1 )
								{
									front.push_back( c );
									cx += static_cast<double>( c % W ); cy += static_cast<double>( c / W );
								}
							bool open = false;
							std::string why = "a front under 5 cells";
							double L = 0.0;
							size_t used = 0;
							if ( front.size() >= 5 )
							{
								cx /= front.size(); cy /= front.size();
								double sxx = 0.0, sxy = 0.0, syy = 0.0;
								for ( size_t c : front )
								{
									const double ex = static_cast<double>( c % W ) - cx, ey = static_cast<double>( c / W ) - cy;
									sxx += ex * ex; sxy += ex * ey; syy += ey * ey;
								}
								const double th = 0.5 * std::atan2( 2.0 * sxy, sxx - syy ), ux = std::cos( th ), uy = std::sin( th );
								// (outward: from the strips' middle towards their front)
								double nx = -uy, ny = ux;
								if ( ( cx - sx ) * nx + ( cy - sy ) * ny < 0.0 ) { nx = -nx; ny = -ny; }
								double u0 = 1e30, u1 = -1e30;
								for ( size_t c = 0; c < g.size(); ++c )
									if ( grp[c] && cand[c] )
									{
										const double u = ( static_cast<double>( c % W ) - cx ) * ux + ( static_cast<double>( c / W ) - cy ) * uy;
										u0 = std::min( u0, u ); u1 = std::max( u1, u );
									}
								const double px = g.x0 + ( cx + 0.5 ) * g.cs, py = g.y0 + ( cy + 0.5 ) * g.cs; // (local units)
								L = ( u1 - u0 + 1.0 ) * g.cs;
								const double first = ( u0 - 0.5 ) * g.cs;
								std::vector<BuildingOutlines::WallPoint> facePts;
								for ( const WallPoint& q : points )
								{
									if ( q.green ) continue;
									const double dx = q.x - px, dy = q.y - py;
									const double u = dx * ux + dy * uy - first, d = dx * nx + dy * ny;
									if ( std::fabs( d ) > 1.5 * unit || u < 0.0 || u > L ) continue;
									BuildingOutlines::WallPoint w;
									w.u = u;
									w.d = d;
									w.h = q.h * unit;
									w.bright = q.bright >= 0.0f ? q.bright : std::numeric_limits<float>::quiet_NaN();
									facePts.push_back( w );
								}
								used = facePts.size();
								open = OpenFaceRow( facePts, L, unit, p.openFace, &why );
							}
							// (a group too small to be an arcade or a lean-to - under 10 m2, or its front under 4 m, no room for a row of three
							// openings: a ragged bit of the edge, left out as before)
							if ( n * cellM * cellM < 10.0 || L < 4.0 * unit )
							{
								open = true;
								why = "too small to judge (under 10 m2 or a front under 4 m): left out as before";
							}
							groupOpen.push_back( open ? 1 : 0 );
							if ( std::getenv( "LCM_OUTLINE_DEBUG" ) )
								std::fprintf( stderr, "OPENFACE strips at %.1f %.1f, %.0f m2, front %.1f m, %zu points: %s\n", g.x0 + sx * g.cs + p.originX, g.y0 + sy * g.cs + p.originY,
								              n * cellM * cellM, L / unit, used, why.c_str() );
						}
						for ( const std::vector<size_t>& cs : candidates )
						{
							const int id = cs.empty() ? -1 : groupOf[cs.front()];
							if ( id >= 0 && groupOpen[static_cast<size_t>( id )] ) for ( size_t c : cs ) keep[c] = 1;
							else res.solidFrontArea += cs.size() * cellM * cellM;
						}
					}
					if ( !p.debug.empty() ) writePgm( p.debug + "_strips.pgm", thinOpen, W, H );
					thinOpen.swap( keep );
					if ( !p.debug.empty() ) writePgm( p.debug + "_overhangs.pgm", thinOpen, W, H );
				}
				size_t removed = 0;
				for ( size_t c = 0; c < g.size(); ++c ) if ( thinOpen[c] ) { M[c] = 0; ++removed; }
				stripsAll = thinOpen;
				res.overhangArea = removed * cellM * cellM;
				if ( removed )
				{
					M = componentOf( M, seedIn, W, H );
					// each strip as a ring (for the drawings' overhang layer)
					Mask left = thinOpen;
					for ( int guard = 0; guard < 64 && countOn( left ) > 0; ++guard )
					{
						Mask one( g.size(), 0 );
						for ( size_t c = 0; c < g.size(); ++c ) if ( left[c] ) { one[c] = 1; break; }
						one = componentOf( left, one, W, H );
						for ( size_t c = 0; c < g.size(); ++c ) if ( one[c] ) left[c] = 0;
						if ( countOn( one ) * cellM * cellM < 2.0 ) continue;
						const std::vector<std::pair<int, int>> cs = traceOuter( one, W, H );
						Ring r;
						for ( const auto& v : cs ) r.push_back( { g.x0 + v.first * g.cs + p.originX, g.y0 + v.second * g.cs + p.originY } );
						r = simplify( r, 0.2 * unit );
						if ( r.size() >= 3 ) res.overhangs.push_back( r );
					}
				}
			}
		}
		// (before the yards: what is left of an annex's walled yard is then a yard)
		// lower buildings against it (under 0.6 of its height, half or more of them inside its walls, mostly not in its overhang
		// strips): an annex, a building of its own - its cells go, the walls' footprint stops at it (25 Nov 2026: St Peter's SE annex
		// was in on one scan, out on the other)
		for ( size_t o = 0; o < others.size() && Hb > 0.0; ++o )
		{
			if ( o >= p.othersHeight.size() || !( p.othersHeight[o] > 0.0 ) || p.othersHeight[o] >= 0.6 * Hb ) continue;
			Ring r;
			for ( const Point& q : others[o] ) r.push_back( { q.x - p.originX, q.y - p.originY } );
			const double a = std::fabs( ringArea( r ) ) / ( unit * unit );
			if ( a < 4.0 ) continue;
			const Mask om = rasterize( r, g );
			size_t n = 0, inM = 0, inStrip = 0;
			for ( size_t c = 0; c < g.size(); ++c )
				if ( om[c] ) { ++n; inM += M[c] ? 1 : 0; inStrip += stripsAll[c] ? 1 : 0; }
			if ( n == 0 || inM < 0.5 * n || inStrip >= 0.4 * n ) continue;
			const Mask grown = dilate( om, W, H, 0.3 * m1 );
			for ( size_t c = 0; c < g.size(); ++c ) if ( grown[c] ) M[c] = 0;
			res.annexesLeftOut += a;
			++res.annexes;
		}
		// walled parts with no roof over them (a yard of screens round the plant: nothing over 3.5 m on a third of it, or nothing
		// seen in it at all): out, beyond the outline
		{
			const double roofLevel = std::min( 3.5, std::max( 1.5, 0.6 * Hb ) );
			const Mask nearSeed = dilate( seedIn, W, H, 1.0 * m1 );
			const Mask wallNear = dilate( wallL, W, H, 2.0 );
			Mask rest( g.size(), 0 );
			for ( size_t c = 0; c < g.size(); ++c ) rest[c] = M[c] && !nearSeed[c];
			Mask left = rest;
			for ( int guard = 0; guard < 256 && countOn( left ) > 0; ++guard )
			{
				Mask one( g.size(), 0 );
				for ( size_t c = 0; c < g.size(); ++c ) if ( left[c] ) { one[c] = 1; break; }
				one = componentOf( left, one, W, H );
				size_t cellsIn = 0, seen = 0, roofed = 0;
				for ( int y = 0; y < H; ++y )
					for ( int x = 0; x < W; ++x )
					{
						const size_t c = g.at( x, y );
						if ( !one[c] ) continue;
						left[c] = 0;
						++cellsIn;
						if ( wallNear[c] ) continue;
						const float top = blockTop[static_cast<size_t>( y / B ) * BW + static_cast<size_t>( x / B )];
						if ( top < -1e8f ) continue;
						++seen;
						if ( top >= roofLevel ) ++roofed;
					}
				const double area = cellsIn * cellM * cellM;
				if ( area >= 4.0 && ( seen < 10 || roofed < 0.3 * seen ) )
				{
					for ( size_t c = 0; c < g.size(); ++c ) if ( one[c] ) M[c] = 0;
					res.yardsLeftOut += area;
				}
			}
			M = componentOf( M, seedIn, W, H );
		}
		// thin parts go (under 1.2 m wide: a fence, a pipe; under 2.5 m where an overhang was cut off: a buttress through an arcade
		// and the corners the main band's closing rounded at its root); the walls' lines are fitted again below
		M = openMask( fillHoles( closeMask( M, W, H, 1.0 ), W, H ), W, H, ( res.overhangArea > 0.0 ? 1.25 : 0.6 ) * m1 );
		M = componentOf( M, seedIn, W, H );
		{
			// the largest part only (a seed's spike cut off by the overhang strips is no wall of its own)
			Mask best, left = M;
			size_t most = 0;
			for ( int guard = 0; guard < 256 && countOn( left ) > 0; ++guard )
			{
				Mask one( g.size(), 0 );
				for ( size_t c = 0; c < g.size(); ++c ) if ( left[c] ) { one[c] = 1; break; }
				one = componentOf( left, one, W, H );
				const size_t k = countOn( one );
				for ( size_t c = 0; c < g.size(); ++c ) if ( one[c] ) left[c] = 0;
				if ( k > most ) { most = k; best.swap( one ); }
			}
			if ( most > 0 ) M.swap( best );
		}
		if ( !p.debug.empty() ) writePgm( p.debug + "_M.pgm", M, W, H );
		const double maskArea = countOn( M ) * cellM * cellM;
		if ( maskArea <= 0.0 ) { res.why = "no inside found"; return res; }
		// ---- 3. the footprint ----
		const std::vector<std::pair<int, int>> corners = traceOuter( M, W, H );
		Ring traced;
		for ( const auto& v : corners ) traced.push_back( { g.x0 + v.first * g.cs, g.y0 + v.second * g.cs } );
		if ( traced.size() < 3 ) { res.why = "nothing to trace"; return res; }
		if ( ringArea( traced ) < 0.0 ) std::reverse( traced.begin(), traced.end() );
		Ring coarse = simplify( traced, 0.5 * unit );
		coarse = tidy( coarse, 0.02 * unit, 0.05 * unit );
		// the wall points, indexed by 0.5 m blocks: upright-surface cells (either band, 0.2 m round them), any height
		Mask wallAny( g.size(), 0 );
		for ( size_t c = 0; c < g.size(); ++c ) wallAny[c] = wallL[c] || wallM[c];
		wallAny = dilate( wallAny, W, H, 0.2 * m1 );
		std::vector<std::vector<uint32_t>> blocks( static_cast<size_t>( BW ) * BH );
		for ( size_t i = 0; i < points.size(); ++i )
		{
			const WallPoint& q = points[i];
			if ( q.green || q.h < 0.3f ) continue;
			const int cx = static_cast<int>( std::floor( ( q.x - g.x0 ) / g.cs ) ), cy = static_cast<int>( std::floor( ( q.y - g.y0 ) / g.cs ) );
			if ( cx < 0 || cy < 0 || cx >= W || cy >= H || !wallAny[g.at( cx, cy )] ) continue;
			blocks[static_cast<size_t>( cy / B ) * BW + static_cast<size_t>( cx / B )].push_back( static_cast<uint32_t>( i ) );
		}
		auto near = [&]( const Point& a, const Point& b, double band, std::vector<uint32_t>& found )
		{
			found.clear();
			const double bx0 = std::min( a.x, b.x ) - band, bx1 = std::max( a.x, b.x ) + band;
			const double by0 = std::min( a.y, b.y ) - band, by1 = std::max( a.y, b.y ) + band;
			const int X0 = std::max( 0, static_cast<int>( ( bx0 - g.x0 ) / g.cs ) / B ), X1 = std::min( BW - 1, static_cast<int>( ( bx1 - g.x0 ) / g.cs ) / B );
			const int Y0 = std::max( 0, static_cast<int>( ( by0 - g.y0 ) / g.cs ) / B ), Y1 = std::min( BH - 1, static_cast<int>( ( by1 - g.y0 ) / g.cs ) / B );
			const double L = std::hypot( b.x - a.x, b.y - a.y );
			if ( L <= 0.0 ) return;
			const double tx = ( b.x - a.x ) / L, ty = ( b.y - a.y ) / L;
			for ( int by = Y0; by <= Y1; ++by )
				for ( int bx = X0; bx <= X1; ++bx )
					for ( uint32_t i : blocks[static_cast<size_t>( by ) * BW + bx] )
					{
						const WallPoint& q = points[i];
						const double u = ( q.x - a.x ) * tx + ( q.y - a.y ) * ty, d = ( q.x - a.x ) * ty - ( q.y - a.y ) * tx;
						if ( u >= 0.0 && u <= L && std::fabs( d ) <= band ) found.push_back( i );
					}
		};
		// a straight line through the wall points within 'band' of the segment a-b (its middle 90 %: the ends belong to the
		// corners): three rounds of a trimmed least-squares fit (the points within 2.5 robust spreads of the middle line kept, the
		// window narrowing) - the RANSAC-style refit. False with too few points, a turn over 15 degrees or a move over 0.6 m
		std::vector<uint32_t> found;
		auto fitLine = [&]( const Point& a, const Point& b, double band, Line& out ) -> bool
		{
			const double L = std::hypot( b.x - a.x, b.y - a.y );
			if ( L < 0.8 * unit ) return false;
			const double ux = ( b.x - a.x ) / L, uy = ( b.y - a.y ) / L;
			const Point a2{ a.x + 0.05 * ( b.x - a.x ), a.y + 0.05 * ( b.y - a.y ) }, b2{ b.x - 0.05 * ( b.x - a.x ), b.y - 0.05 * ( b.y - a.y ) };
			near( a2, b2, band, found );
			if ( found.size() < std::max( 15.0, 8.0 * L / unit ) ) return false;
			double cx = a.x, cy = a.y, tx = ux, ty = uy, keepW = 0.6 * unit;
			std::vector<double> ds, dev;
			for ( int round = 0; round < 3; ++round )
			{
				ds.clear();
				for ( uint32_t k : found ) ds.push_back( ( points[k].x - cx ) * ty - ( points[k].y - cy ) * tx );
				const double c = median( ds );
				dev.clear();
				for ( double dd : ds ) dev.push_back( std::fabs( dd - c ) );
				const double mad = 1.4826 * median( dev );
				const double keep = std::max( 0.06 * unit, std::min( keepW, 2.5 * mad ) );
				double sx = 0.0, sy = 0.0;
				size_t m = 0;
				for ( size_t k = 0; k < found.size(); ++k ) if ( std::fabs( ds[k] - c ) <= keep ) { sx += points[found[k]].x; sy += points[found[k]].y; ++m; }
				if ( m < 10 ) return false;
				const double mx = sx / m, my = sy / m;
				double sxx = 0.0, sxy = 0.0, syy = 0.0;
				for ( size_t k = 0; k < found.size(); ++k )
					if ( std::fabs( ds[k] - c ) <= keep )
					{
						const double ex = points[found[k]].x - mx, ey = points[found[k]].y - my;
						sxx += ex * ex; sxy += ex * ey; syy += ey * ey;
					}
				const double th = 0.5 * std::atan2( 2.0 * sxy, sxx - syy );
				double nx = std::cos( th ), ny = std::sin( th );
				if ( nx * ux + ny * uy < 0.0 ) { nx = -nx; ny = -ny; }
				cx = mx; cy = my; tx = nx; ty = ny;
				keepW = std::max( 0.1 * unit, 0.6 * keepW );
			}
			if ( angleBetween( tx, ty, ux, uy ) > 15.0 ) return false;
			if ( std::fabs( ( cx - a.x ) * uy - ( cy - a.y ) * ux ) > 0.6 * unit ) return false;
			out = { cx, cy, tx, ty, true };
			return true;
		};
		// each edge's line: refitted to its wall points (else the edge itself)
		const size_t n0 = coarse.size();
		std::vector<Line> edgeLine( n0 );
		std::vector<double> edgeLen( n0 );
		for ( size_t i = 0; i < n0; ++i )
		{
			const Point& a = coarse[i];
			const Point& b = coarse[( i + 1 ) % n0];
			edgeLen[i] = std::hypot( b.x - a.x, b.y - a.y );
			Line& ln = edgeLine[i];
			ln = { a.x, a.y, edgeLen[i] > 0.0 ? ( b.x - a.x ) / edgeLen[i] : 1.0, edgeLen[i] > 0.0 ? ( b.y - a.y ) / edgeLen[i] : 0.0, false };
			fitLine( a, b, 0.7 * unit, ln );
		}
		// (before they are grouped, each fitted edge within 10 degrees of the building's main directions - length squared, of the
		// fitted edges, mod 90 - is turned onto it: a bay of a buttressed wall fits a few degrees off its wall, and two bays of one
		// wall must agree)
		if ( p.snapDirections )
		{
			double sx = 0.0, sy = 0.0;
			for ( size_t i = 0; i < n0; ++i )
				if ( edgeLine[i].fitted )
				{
					const double t = std::atan2( edgeLine[i].dy, edgeLine[i].dx );
					sx += edgeLen[i] * edgeLen[i] * std::cos( 4.0 * t );
					sy += edgeLen[i] * edgeLen[i] * std::sin( 4.0 * t );
				}
			if ( sx != 0.0 || sy != 0.0 )
			{
				const double main = 0.25 * std::atan2( sy, sx );
				for ( size_t i = 0; i < n0; ++i )
				{
					Line& ln = edgeLine[i];
					if ( !ln.fitted ) continue;
					const double t = std::atan2( ln.dy, ln.dx );
					for ( int k = -4; k <= 4; ++k )
					{
						const double target = main + k * kPi / 2.0;
						double dd = t - target;
						while ( dd > kPi ) dd -= 2.0 * kPi;
						while ( dd < -kPi ) dd += 2.0 * kPi;
						if ( std::fabs( dd ) <= 10.0 * kPi / 180.0 )
						{
							// turned about the middle of its edge
							const Point& a = coarse[i];
							const Point& b = coarse[( i + 1 ) % n0];
							const Point mid = project( { 0.5 * ( a.x + b.x ), 0.5 * ( a.y + b.y ) }, ln );
							ln.px = mid.x;
							ln.py = mid.y;
							ln.dx = std::cos( target );
							ln.dy = std::sin( target );
							break;
						}
					}
				}
			}
		}
		// the walls: the edges of 2.5 m or more fitted to their points are the anchors; consecutive anchors on one line (6 degrees,
		// the next one's middle within 0.8 m of the wall's line - Leica's smallest wall step) are one wall when what lies between them is short (4 m in all)
		// and strays under 1.5 m from the line (the root of a buttress, a downpipe, a door's reveal). A wall's line is fitted again
		// over its whole length
		auto offFrom = []( const Line& l, const Point& q ) { return std::fabs( ( q.x - l.px ) * l.dy - ( q.y - l.py ) * l.dx ); };
		struct Run
		{
			size_t first = 0, last = 0; //!< its first and last anchor edges (indices into coarse)
			Line   line;
		};
		std::vector<size_t> anchors;
		for ( size_t i = 0; i < n0; ++i ) if ( edgeLine[i].fitted && edgeLen[i] >= 2.5 * unit ) anchors.push_back( i );
		std::vector<Run> runs;
		if ( anchors.size() >= 3 )
		{
			size_t longest = 0;
			for ( size_t k = 0; k < anchors.size(); ++k ) if ( edgeLen[anchors[k]] > edgeLen[anchors[longest]] ) longest = k;
			auto between = [&]( size_t from, size_t to ) // the edges strictly between two edges, in ring order
			{
				std::vector<size_t> e;
				for ( size_t i = ( from + 1 ) % n0; i != to; i = ( i + 1 ) % n0 ) e.push_back( i );
				return e;
			};
			auto joins = [&]( const Run& r, size_t a )
			{
				const Line& la = edgeLine[a];
				if ( angleBetween( r.line.dx, r.line.dy, la.dx, la.dy ) > 6.0 || r.line.dx * la.dx + r.line.dy * la.dy <= 0.0 ) return false;
				const Point& p0 = coarse[a];
				const Point& p1 = coarse[( a + 1 ) % n0];
				if ( offFrom( r.line, { 0.5 * ( p0.x + p1.x ), 0.5 * ( p0.y + p1.y ) } ) > 0.8 * unit ) return false;
				double len = 0.0;
				for ( size_t e : between( r.last, a ) )
				{
					len += edgeLen[e];
					if ( offFrom( r.line, coarse[( e + 1 ) % n0] ) > 1.5 * unit ) return false;
				}
				return len <= 4.0 * unit;
			};
			auto refit = [&]( Run& r )
			{
				const Point& a = coarse[r.first];
				const Point& b = coarse[( r.last + 1 ) % n0];
				Line whole;
				if ( r.first != r.last && fitLine( a, b, 0.7 * unit, whole ) ) r.line = whole;
			};
			for ( size_t k = 0; k < anchors.size(); ++k )
			{
				const size_t a = anchors[( longest + k ) % anchors.size()];
				if ( !runs.empty() && joins( runs.back(), a ) )
				{
					runs.back().last = a;
					refit( runs.back() );
					continue;
				}
				Run r;
				r.first = r.last = a;
				r.line = edgeLine[a];
				runs.push_back( r );
			}
			// (the last wall may be the first one's)
			if ( runs.size() > 2 && joins( runs.back(), runs.front().first ) )
			{
				runs.front().first = runs.back().first;
				runs.pop_back();
				refit( runs.front() );
			}
		}
		std::vector<Line> lines;
		for ( const Run& r : runs ) lines.push_back( r.line );
		const size_t nr = runs.size();
		if ( !p.debug.empty() )
		{
			std::FILE* f = std::fopen( ( p.debug + "_runs.txt" ).c_str(), "w" );
			if ( f )
			{
				for ( size_t i = 0; i < n0; ++i )
					std::fprintf( f, "edge %zu len %.2f fitted %d dir %.1f at %.2f %.2f\n", i, edgeLen[i] / unit, edgeLine[i].fitted ? 1 : 0,
					              std::atan2( edgeLine[i].dy, edgeLine[i].dx ) * 180.0 / kPi, coarse[i].x + p.originX, coarse[i].y + p.originY );
				for ( size_t r = 0; r < nr; ++r )
					std::fprintf( f, "run %zu first %zu last %zu fitted %d dir %.1f\n", r, runs[r].first, runs[r].last, lines[r].fitted ? 1 : 0, std::atan2( lines[r].dy, lines[r].dx ) * 180.0 / kPi );
				std::fclose( f );
			}
		}
		// the main direction (the walls, length squared) and the walls turned onto it
		{
			double sx = 0.0, sy = 0.0;
			for ( size_t i = 0; i < nr; ++i )
			{
				const Point& a = coarse[runs[i].first];
				const Point& b = coarse[( runs[i].last + 1 ) % n0];
				const double w = ( b.x - a.x ) * ( b.x - a.x ) + ( b.y - a.y ) * ( b.y - a.y );
				const double t = std::atan2( lines[i].dy, lines[i].dx );
				sx += w * std::cos( 4.0 * t );
				sy += w * std::sin( 4.0 * t );
			}
			res.mainDirection = sx != 0.0 || sy != 0.0 ? 0.25 * std::atan2( sy, sx ) : 0.0;
			if ( p.snapDirections && ( sx != 0.0 || sy != 0.0 ) )
				for ( Line& ln : lines )
				{
					const double t = std::atan2( ln.dy, ln.dx );
					for ( int k = -8; k <= 8; ++k )
					{
						const double target = res.mainDirection + k * kPi / 4.0;
						double dd = t - target;
						while ( dd > kPi ) dd -= 2.0 * kPi;
						while ( dd < -kPi ) dd += 2.0 * kPi;
						if ( std::fabs( dd ) <= 5.0 * kPi / 180.0 )
						{
							ln.dx = std::cos( target );
							ln.dy = std::sin( target );
							break;
						}
					}
				}
		}
		// corners where two walls meet (within 2 m of where they part, or the length between them); a step where two parallel
		// walls are offset; what lies between two walls far apart (an unscanned stretch, a curve) kept as traced, between them
		Ring built;
		for ( size_t k = 0; k < nr; ++k )
		{
			const Run& A = runs[k];
			const Run& B = runs[( k + 1 ) % nr];
			const Line& LA = lines[k];
			const Line& LB = lines[( k + 1 ) % nr];
			const Point& vs = coarse[( A.last + 1 ) % n0]; // where A's last anchor ends
			const Point& ve = coarse[B.first];             // where B's first anchor starts
			std::vector<size_t> gap;
			double gapLen = 0.0;
			for ( size_t i = ( A.last + 1 ) % n0; i != B.first; i = ( i + 1 ) % n0 ) { gap.push_back( i ); gapLen += edgeLen[i]; }
			const double ang = angleBetween( LA.dx, LA.dy, LB.dx, LB.dy );
			const Point pa = project( vs, LA ), pb = project( ve, LB );
			// (how far what lies between strays from a proposed joint)
			auto strays = [&]( const std::vector<Point>& joint )
			{
				double worst = 0.0;
				for ( size_t q = 1; q < gap.size(); ++q )
				{
					double best = std::numeric_limits<double>::max();
					for ( size_t j = 0; j + 1 < joint.size(); ++j ) best = std::min( best, segDist( coarse[gap[q]], joint[j], joint[j + 1] ) );
					worst = std::max( worst, best );
				}
				return worst;
			};
			Point x;
			if ( ang >= 20.0 && intersect( LA, LB, x ) && std::hypot( x.x - pa.x, x.y - pa.y ) <= std::max( 3.0 * unit, gapLen ) && strays( { pa, x, pb } ) <= 1.0 * unit )
			{
				// two walls meeting: the corner where their lines cross
				built.push_back( x );
				continue;
			}
			if ( ang < 20.0 )
			{
				// two parallel walls offset: a square step half-way along what lies between them (a tower standing out of a front,
				// a wing set back), or one line when they are in line
				const double off = std::fabs( ( ve.x - LA.px ) * LA.dy - ( ve.y - LA.py ) * LA.dx );
				const double ta = ( pa.x - LA.px ) * LA.dx + ( pa.y - LA.py ) * LA.dy, tb = ( pb.x - LA.px ) * LA.dx + ( pb.y - LA.py ) * LA.dy;
				const Point s1{ LA.px + 0.5 * ( ta + tb ) * LA.dx, LA.py + 0.5 * ( ta + tb ) * LA.dy };
				const Point s2 = project( s1, LB );
				if ( off < 0.8 * unit )
				{
					// (in line: under 0.8 m apart is one wall - Leica's smallest wall step - never a wobble)
					built.push_back( { 0.5 * ( pa.x + pb.x ), 0.5 * ( pa.y + pb.y ) } );
					continue;
				}
				if ( strays( { pa, s1, s2, pb } ) <= 1.0 * unit )
				{
					built.push_back( s1 );
					built.push_back( s2 );
					continue;
				}
			}
			// else what lies between, as traced
			built.push_back( pa );
			for ( size_t q = 1; q < gap.size(); ++q ) built.push_back( coarse[gap[q]] );
			built.push_back( pb );
		}
		if ( nr < 3 ) built = coarse;
		built = tidy( built, 0.05 * unit, 0.1 * unit );
		// a small loop where a step's two corners came out the wrong way round (an edge crossing the next but one, or the one
		// after): the corners between replaced by where the two edges cross
		for ( int guard = 0; guard < 200 && built.size() > 4; ++guard )
		{
			bool fixed = false;
			const size_t nb = built.size();
			for ( size_t i = 0; i < nb && !fixed; ++i )
				for ( size_t k = 2; k <= 3 && !fixed; ++k )
				{
					const size_t j = ( i + k ) % nb;
					const Point &a0 = built[i], &a1 = built[( i + 1 ) % nb], &b0 = built[j], &b1 = built[( j + 1 ) % nb];
					if ( !segmentsCross( a0, a1, b0, b1 ) ) continue;
					Line la{ a0.x, a0.y, a1.x - a0.x, a1.y - a0.y, false }, lb{ b0.x, b0.y, b1.x - b0.x, b1.y - b0.y, false };
					Point x;
					if ( !intersect( la, lb, x ) ) continue;
					// corners i+1 .. j go, x comes in
					Ring next;
					for ( size_t q = 0; q < nb; ++q )
					{
						const size_t off = ( q + nb - i ) % nb; // 0 = i
						if ( off >= 1 && off <= k ) { if ( off == 1 ) next.push_back( x ); continue; }
						next.push_back( built[q] );
					}
					built.swap( next );
					fixed = true;
				}
			if ( !fixed ) break;
		}
		Ring fp = built;
		const double builtArea = std::fabs( ringArea( built ) ) / ( unit * unit );
		if ( !p.debug.empty() )
		{
			std::FILE* f = std::fopen( ( p.debug + "_built.txt" ).c_str(), "w" );
			if ( f )
			{
				std::fprintf( f, "footprint %zu\n", built.size() );
				for ( const Point& q : built ) std::fprintf( f, "%.4f %.4f\n", q.x + p.originX, q.y + p.originY );
				std::fprintf( f, "overhang %zu\n", coarse.size() );
				for ( const Point& q : coarse ) std::fprintf( f, "%.4f %.4f\n", q.x + p.originX, q.y + p.originY );
				const size_t nb = built.size();
				for ( size_t i = 0; i < nb; ++i )
					for ( size_t j = i + 2; j < nb; ++j )
						if ( !( i == 0 && j + 1 == nb ) && segmentsCross( built[i], built[( i + 1 ) % nb], built[j], built[( j + 1 ) % nb] ) )
							std::fprintf( f, "cross %zu %zu %.3f %.3f\n", i, j, built[i].x + p.originX, built[i].y + p.originY );


							std::fclose( f );
			}
		}
		if ( built.size() < 3 || selfCrossing( built ) || builtArea < 0.85 * maskArea || builtArea > 1.15 * maskArea )
		{
			fp = coarse;
			char why[200];
			std::snprintf( why, sizeof( why ), "walls not joined (%s, %.1f m2 against %.1f m2 inside): the traced edge kept", built.size() < 3 ? "too few corners"
			               : selfCrossing( built ) ? "they cross" : "off the inside", builtArea, maskArea );
			res.why = why;
		}
		if ( ringArea( fp ) < 0.0 ) std::reverse( fp.begin(), fp.end() );
		// ---- 4. the walls: one per edge ----
		const size_t n = fp.size();
		double seenLen = 0.0, perimeter = 0.0, footLen = 0.0;
		for ( size_t i = 0; i < n; ++i )
		{
			const Point& a = fp[i];
			const Point& b = fp[( i + 1 ) % n];
			Wall w;
			w.a = { a.x + p.originX, a.y + p.originY };
			w.b = { b.x + p.originX, b.y + p.originY };
			const double L = std::hypot( b.x - a.x, b.y - a.y );
			perimeter += L;
			if ( L <= 0.0 ) { res.walls.push_back( w ); continue; }
			near( a, b, 0.25 * unit, found );
			const double tx = ( b.x - a.x ) / L, ty = ( b.y - a.y ) / L;
			const double Lm = L / unit;
			const int bins = std::max( 1, static_cast<int>( std::ceil( Lm / 0.25 ) ) );
			std::vector<int> binCount( static_cast<size_t>( bins ), 0 );
			std::vector<float> binTop( static_cast<size_t>( bins ), -1e9f ), binLow( static_cast<size_t>( bins ), 1e9f );
			std::vector<int> footCount( static_cast<size_t>( bins ), 0 );
			// (each bin's top: its third highest point - a bird, a wire or a stray point above the wall is not its top)
			std::vector<float> top1( static_cast<size_t>( bins ), -1e9f ), top2( static_cast<size_t>( bins ), -1e9f );
			double ss = 0.0;
			w.zLow = 1e30; w.zHigh = -1e30;
			for ( uint32_t k : found )
			{
				const WallPoint& q = points[k];
				const double u = ( q.x - a.x ) * tx + ( q.y - a.y ) * ty, d = ( q.x - a.x ) * ty - ( q.y - a.y ) * tx;
				ss += d * d;
				const int bi = std::min( bins - 1, std::max( 0, static_cast<int>( u / unit / 0.25 ) ) );
				++binCount[static_cast<size_t>( bi )];
				if ( q.h >= 0.3f && q.h <= 2.5f ) ++footCount[static_cast<size_t>( bi )];
				{
					const size_t b = static_cast<size_t>( bi );
					float z = q.z;
					if ( z > top1[b] ) std::swap( z, top1[b] );
					if ( z > top2[b] ) std::swap( z, top2[b] );
					if ( z > binTop[b] ) binTop[b] = z;
				}
				binLow[static_cast<size_t>( bi )] = std::min( binLow[static_cast<size_t>( bi )], q.z );
				w.zLow = std::min( w.zLow, static_cast<double>( q.z ) );
				w.zHigh = std::max( w.zHigh, static_cast<double>( q.z ) );
			}
			w.points = found.size();
			w.rms = found.empty() ? 0.0 : std::sqrt( ss / found.size() ) / unit;
			int seenBins = 0;
			for ( int c : binCount ) if ( c >= 2 ) ++seenBins;
			w.seen = static_cast<double>( seenBins ) / bins;
			int footBins = 0;
			for ( int c : footCount ) if ( c >= 2 ) ++footBins;
			w.footSeen = static_cast<double>( footBins ) / bins;
			if ( w.footSeen >= 0.3 ) footLen += L;
			w.fitted = w.points >= std::max<size_t>( 15, static_cast<size_t>( 8.0 * Lm ) ) && w.seen >= 0.4;
			if ( w.seen >= 0.4 ) seenLen += L;
			if ( found.empty() ) { w.zLow = w.zHigh = 0.0; }
			// the stretches seen (gaps of a bin bridged) and each one's face: its foot, its top bin by bin
			for ( int s = 0; s < bins; )
			{
				if ( binCount[static_cast<size_t>( s )] < 2 ) { ++s; continue; }
				int e = s;
				while ( e + 1 < bins && ( binCount[static_cast<size_t>( e + 1 )] >= 2 || ( e + 2 < bins && binCount[static_cast<size_t>( e + 2 )] >= 2 ) ) ) ++e;
				const double u0 = s * 0.25, u1 = std::min( Lm, ( e + 1 ) * 0.25 );
				w.runs.emplace_back( u0, u1 );
				std::vector<std::pair<double, double>> face;
				double foot = 1e30;
				for ( int k = s; k <= e; ++k ) if ( binCount[static_cast<size_t>( k )] >= 2 ) foot = std::min( foot, static_cast<double>( binLow[static_cast<size_t>( k )] ) );
				face.emplace_back( u0, foot );
				face.emplace_back( u1, foot );
				for ( int k = e; k >= s; --k )
				{
					if ( binCount[static_cast<size_t>( k )] < 2 ) continue;
					const double top = binTop[static_cast<size_t>( k )] > -1e8f ? binTop[static_cast<size_t>( k )] : top2[static_cast<size_t>( k )];
					face.emplace_back( std::min( u1, ( k + 1 ) * 0.25 ), top );
					face.emplace_back( std::max( u0, k * 0.25 ), top );
				}
				w.faces.push_back( face );
				s = e + 1;
			}
			// (26 Nov 2026, on trial: "wall_face_near", Params::faceNear, off) the wall's face a little off its edge: its tops from its
			// NEAREST face - the depth within 1.5 m whose 0.2 m layer fills the most 0.25 m cells (cells, not points: a taller face beside
			// it does not win by its points), 2 m or more up and no higher than the edge's own points reach (above that a tower behind a
			// low return shows, which is not the return's face) - when it is over 0.2 m off the edge and fills a quarter more cells than
			// the edge's own layer. Only the faces (its tops) change: its fit, runs and seen shares stay the edge's. St Peter every-5th: the
			// low wall north of the chancel, 0.77 m behind its edge, had no tops and was drawn at the church's eaves (13.09 m); drone and
			// clean: the south-west tower's south face, 0.27-0.37 m behind, had the aisle's 18.7 m and lost the tower's top
			if ( p.faceNear && Lm >= 1.0 )
			{
				double ownTop = -1e30; // (local units over the ground)
				for ( int k = 0; k < bins; ++k )
					if ( binCount[static_cast<size_t>( k )] >= 2 ) ownTop = std::max( ownTop, static_cast<double>( binTop[static_cast<size_t>( k )] ) );
				std::vector<uint32_t> wide;
				near( a, b, 1.5 * unit, wide );
				float hMax = 0.0f;
				for ( uint32_t k : wide ) hMax = std::max( hMax, points[k].h );
				const int NZ = std::max( 1, std::min( 2000, static_cast<int>( std::ceil( hMax / 0.25f ) ) + 1 ) );
				std::vector<std::pair<float, uint32_t>> layer; // (depth off the edge in metres, + = outside; its 0.25 m cell)
				layer.reserve( wide.size() );
				for ( uint32_t k : wide )
				{
					const WallPoint& q = points[k];
					if ( q.green || q.h < 2.0f || ( ownTop > -1e29 && q.z > ownTop ) ) continue;
					const double u = ( q.x - a.x ) * tx + ( q.y - a.y ) * ty, d = ( q.x - a.x ) * ty - ( q.y - a.y ) * tx;
					const int ub = std::min( bins - 1, std::max( 0, static_cast<int>( u / unit / 0.25 ) ) );
					const int zb = std::min( NZ - 1, static_cast<int>( q.h / 0.25f ) );
					layer.emplace_back( static_cast<float>( d / unit ), static_cast<uint32_t>( ub ) * static_cast<uint32_t>( NZ ) + static_cast<uint32_t>( zb ) );
				}
				std::sort( layer.begin(), layer.end() );
				std::vector<int> stamp( static_cast<size_t>( bins ) * static_cast<size_t>( NZ ), -1 );
				int bestCells = 0, edgeCells = 0;
				double bestDepth = 0.0;
				for ( int c = 0; c <= 60; ++c ) // (every 0.05 m from 1.5 m behind to 1.5 m in front; c = 30 is the edge)
				{
					const double depth = -1.5 + 0.05 * c;
					auto it = std::lower_bound( layer.begin(), layer.end(), std::make_pair( static_cast<float>( depth - 0.1 ), static_cast<uint32_t>( 0 ) ) );
					int cells = 0;
					for ( ; it != layer.end() && it->first <= depth + 0.1; ++it )
						if ( stamp[it->second] != c ) { stamp[it->second] = c; ++cells; }
					if ( c == 30 ) edgeCells = cells;
					if ( cells > bestCells || ( cells == bestCells && std::fabs( depth ) < std::fabs( bestDepth ) ) ) { bestCells = cells; bestDepth = depth; }
				}
				w.faceBest = bestDepth; w.faceCells = bestCells; w.faceEdgeCells = edgeCells; w.faceOwnTop = ownTop > -1e29 ? ownTop / unit : -1.0;
				// (A) the empty-edge rule: only a face BEHIND the edge, 0.2 to 1.0 m - one in front is a buttress, a pinnacle, a canopy; one
				// further behind is another wall - and only when the edge's own layer is nearly empty: a quarter of the face's cells or fewer.
				// St Peter: every-5th East side 1 took a face 1.35 m in front (+0.75 m too high), clean East side 1 one 1.30 m behind (-2.5 m))
				const bool ruleA = bestDepth < -0.2 && bestDepth >= -1.0 && bestCells >= 20 && edgeCells * 4 < bestCells;
				// (B) the tower rule: a face just behind the edge, 0.2 to 0.5 m, that rises 2 m or more over the edge's own points, its layer
				// filling 20 cells or more over them - the tower the edge's band only grazes (St Peter drone / clean: the south-west tower's
				// south face 0.27-0.37 m behind its edge; the edge's points reached the aisle's 18.7 m, the face the tower's ~26 m)
				bool ruleB = false;
				double depthB = 0.0;
				if ( !ruleA && ownTop > -1e29 )
				{
					struct Above { float d; uint32_t cell; float z; };
					std::vector<Above> above; // the points 0.5 m or more over the edge's own top, 0.05 to 0.65 m behind it
					for ( uint32_t k : wide )
					{
						const WallPoint& q = points[k];
						if ( q.green || q.z <= ownTop + 0.5 * unit ) continue;
						const double u = ( q.x - a.x ) * tx + ( q.y - a.y ) * ty, d = ( q.x - a.x ) * ty - ( q.y - a.y ) * tx;
						if ( d / unit < -0.65 || d / unit > -0.05 ) continue;
						const int ub = std::min( bins - 1, std::max( 0, static_cast<int>( u / unit / 0.25 ) ) );
						const int zb = std::min( NZ - 1, static_cast<int>( q.h / 0.25f ) );
						above.push_back( { static_cast<float>( d / unit ), static_cast<uint32_t>( ub ) * static_cast<uint32_t>( NZ ) + static_cast<uint32_t>( zb ), q.z } );
					}
					std::sort( above.begin(), above.end(), []( const Above& x, const Above& y ) { return x.d < y.d; } );
					int cellsB = 0;
					float topB = -1e9f;
					for ( int c = 20; c <= 26; ++c ) // (0.5 m to 0.2 m behind)
					{
						const double depth = -1.5 + 0.05 * c;
						auto it = std::lower_bound( above.begin(), above.end(), static_cast<float>( depth - 0.1 ),
						                            []( const Above& x, float v ) { return x.d < v; } );
						int cells = 0;
						float top = -1e9f;
						for ( ; it != above.end() && it->d <= depth + 0.1; ++it )
						{
							if ( stamp[it->cell] != c + 100 ) { stamp[it->cell] = c + 100; ++cells; }
							top = std::max( top, it->z );
						}
						if ( cells > cellsB ) { cellsB = cells; depthB = depth; topB = top; }
					}
					ruleB = cellsB >= 20 && topB >= ownTop + 2.0 * unit;
					w.faceTowerCells = cellsB;
				}
				// (the tower rule's face as a line in plan, depth = fitA + fitB * along (metres): a least-squares line through the points 0.5 m
				// or more over the edge's own top, 0.05 to 1.5 m behind it, then again through those within 0.4 m of the first line - the edge can
				// stand askew to the tower: St Peter clean, the north-west tower's face 0.5 m behind one end of its 2.24 m edge, over 1 m behind
				// the other; its tops along the edge from the points within 0.3 m of that line)
				double fitA = depthB, fitB = 0.0;
				if ( ruleB )
					for ( int round = 0; round < 2; ++round )
					{
						double su = 0.0, sd = 0.0, suu = 0.0, sud = 0.0;
						int nfit = 0;
						for ( uint32_t k : wide )
						{
							const WallPoint& q = points[k];
							if ( q.green || q.z <= ownTop + 0.5 * unit ) continue;
							const double um = ( ( q.x - a.x ) * tx + ( q.y - a.y ) * ty ) / unit, dm = ( ( q.x - a.x ) * ty - ( q.y - a.y ) * tx ) / unit;
							if ( dm < -1.5 || dm > -0.05 || ( round == 1 && std::fabs( dm - ( fitA + fitB * um ) ) > 0.4 ) ) continue;
							su += um; sd += dm; suu += um * um; sud += um * dm; ++nfit;
						}
						if ( nfit < 20 ) break;
						const double den = nfit * suu - su * su;
						fitB = std::fabs( den ) > 1e-9 ? std::max( -0.6, std::min( 0.6, ( nfit * sud - su * sd ) / den ) ) : 0.0; // (under 31 degrees)
						fitA = ( sd - fitB * su ) / nfit;
					}
				const double shiftDepth = ruleA ? bestDepth : fitA + fitB * 0.5 * Lm;
				if ( ruleA || ruleB )
				{
					w.faceRule = ruleA ? 1 : 2;
					// that face's points (0.25 m round it, as the edge's own were), bin by bin along the edge, all heights
					std::vector<int> faceCount( static_cast<size_t>( bins ), 0 );
					std::vector<float> faceTop( static_cast<size_t>( bins ), -1e9f ), faceLow( static_cast<size_t>( bins ), 1e9f );
					for ( uint32_t k : wide )
					{
						const WallPoint& q = points[k];
						const double u = ( q.x - a.x ) * tx + ( q.y - a.y ) * ty, d = ( q.x - a.x ) * ty - ( q.y - a.y ) * tx;
						// (the empty-edge rule: 0.25 m round the face; the tower rule: 0.3 m round the tower's fitted face line - found within
						// 0.5 m of the edge, it may run further back along it: St Peter clean, drawn 23.2 m against the tower's 25-26 m before)
						if ( ruleA ? std::fabs( d / unit - shiftDepth ) > 0.25 : std::fabs( d / unit - ( fitA + fitB * u / unit ) ) > 0.3 ) continue;
						const size_t bi = static_cast<size_t>( std::min( bins - 1, std::max( 0, static_cast<int>( u / unit / 0.25 ) ) ) );
						++faceCount[bi];
						faceTop[bi] = std::max( faceTop[bi], q.z );
						faceLow[bi] = std::min( faceLow[bi], q.z );
					}
					w.faces.clear();
					for ( int s = 0; s < bins; ) // (as the edge's faces above)
					{
						if ( faceCount[static_cast<size_t>( s )] < 2 ) { ++s; continue; }
						int e = s;
						while ( e + 1 < bins && ( faceCount[static_cast<size_t>( e + 1 )] >= 2 || ( e + 2 < bins && faceCount[static_cast<size_t>( e + 2 )] >= 2 ) ) ) ++e;
						const double u0 = s * 0.25, u1 = std::min( Lm, ( e + 1 ) * 0.25 );
						std::vector<std::pair<double, double>> face;
						double foot = 1e30;
						for ( int k = s; k <= e; ++k ) if ( faceCount[static_cast<size_t>( k )] >= 2 ) foot = std::min( foot, static_cast<double>( faceLow[static_cast<size_t>( k )] ) );
						face.emplace_back( u0, foot );
						face.emplace_back( u1, foot );
						for ( int k = e; k >= s; --k )
						{
							if ( faceCount[static_cast<size_t>( k )] < 2 ) continue;
							face.emplace_back( std::min( u1, ( k + 1 ) * 0.25 ), static_cast<double>( faceTop[static_cast<size_t>( k )] ) );
							face.emplace_back( std::max( u0, k * 0.25 ), static_cast<double>( faceTop[static_cast<size_t>( k )] ) );
						}
						w.faces.push_back( face );
						s = e + 1;
					}
					w.faceShift = shiftDepth;
					w.faceFitA = ruleA ? shiftDepth : fitA;
					w.faceFitB = ruleA ? 0.0 : fitB;
					for ( int k = 0; k < bins; ++k )
						if ( faceCount[static_cast<size_t>( k )] >= 2 ) w.faceTopMax = std::max( w.faceTopMax, static_cast<double>( faceTop[static_cast<size_t>( k )] ) / unit );
					if ( std::getenv( "LCM_OUTLINE_DEBUG" ) ) // (the developer's view: the moved face's top every 0.25 m, its points' count)
					{
						std::fprintf( stderr, "WALLFACE bins (%.2f m long, rule %d, line %+.2f %+.3f/m):", Lm, w.faceRule, w.faceFitA, w.faceFitB );
						for ( int k = 0; k < bins; ++k )
							std::fprintf( stderr, " %.2f:%.2f(%d)", k * 0.25, faceCount[static_cast<size_t>( k )] ? faceTop[static_cast<size_t>( k )] / unit : -1.0, faceCount[static_cast<size_t>( k )] );
						std::fprintf( stderr, "\n" );
					}
				}
			}
			res.walls.push_back( w );
		}
		for ( const Point& q : fp ) res.footprint.push_back( { q.x + p.originX, q.y + p.originY } );
		res.support = perimeter > 0.0 ? seenLen / perimeter : 0.0;
		res.footSupport = perimeter > 0.0 ? footLen / perimeter : 0.0;
		res.area    = std::fabs( ringArea( fp ) ) / ( unit * unit );
		char buf[400];
		std::snprintf( buf, sizeof( buf ), "%s%sbands %.1f-%.1f m%s, wall cells %zu / %zu, overhang %.2f m, inside %.1f m2, %zu corners traced -> %zu, %.0f %% of it on walls seen, "
		                                   "overhang strips %.1f m2, yards %.1f m2, annexes %zu (%.1f m2)",
		               res.why.c_str(), res.why.empty() ? "" : "; ", lowA, lowB,
		               twoBands ? ( std::string( " and " ) + std::to_string( midA ).substr( 0, 4 ) + "-" + std::to_string( midB ).substr( 0, 4 ) + " m" ).c_str() : "",
		               res.wallCellsLow, res.wallCellsMid, res.overhang, maskArea, corners.size(), fp.size(), 100.0 * res.support, res.overhangArea, res.yardsLeftOut, res.annexes, res.annexesLeftOut );
		res.why = buf;
		return res;
	}

	std::vector<Arch> ArcadeArches( const std::vector<BuildingOutlines::WallPoint>& points, double length, double unit )
	{
		std::vector<Arch> out;
		if ( points.size() < 200 || length <= 0.0 || unit <= 0.0 ) return out;
		// the face's surface: the median depth of its upper points (2.5 to 6 m: the piers and the wall over the arches)
		std::vector<double> ds;
		for ( const BuildingOutlines::WallPoint& q : points ) if ( q.h >= 2.5 * unit && q.h <= 6.0 * unit ) ds.push_back( q.d );
		if ( ds.size() < 50 ) return out;
		const double surface = median( ds );
		const double c = 0.25 * unit;
		const int cols = static_cast<int>( std::ceil( length / c ) ), rows = static_cast<int>( std::ceil( 8.0 * unit / c ) );
		if ( cols < 8 ) return out;
		std::vector<unsigned char> occ( static_cast<size_t>( cols ) * rows, 0 );
		for ( const BuildingOutlines::WallPoint& q : points )
		{
			if ( std::fabs( q.d - surface ) > 0.6 * unit || q.u < 0.0 || q.u >= length || q.h < 0.0 ) continue;
			const int x = static_cast<int>( q.u / c ), y = static_cast<int>( q.h / c );
			if ( x < cols && y < rows ) occ[static_cast<size_t>( y ) * cols + x] = 1;
		}
		auto filled = [&]( int x, double h0, double h1 )
		{
			int n = 0, f = 0;
			for ( int y = static_cast<int>( h0 * unit / c ); y < static_cast<int>( h1 * unit / c ) && y < rows; ++y ) { ++n; f += occ[static_cast<size_t>( y ) * cols + x]; }
			return n > 0 ? static_cast<double>( f ) / n : 0.0;
		};
		std::vector<int> kind( static_cast<size_t>( cols ), 0 ); // 1 pier, -1 open, 0 neither
		for ( int x = 0; x < cols; ++x )
		{
			const double f = filled( x, 0.5, 2.0 );
			kind[static_cast<size_t>( x )] = f >= 0.5 ? 1 : f <= 0.2 ? -1 : 0;
		}
		for ( int x = 0; x < cols; )
		{
			if ( kind[static_cast<size_t>( x )] != -1 ) { ++x; continue; }
			int e = x;
			while ( e + 1 < cols && ( kind[static_cast<size_t>( e + 1 )] == -1 || ( e + 2 < cols && kind[static_cast<size_t>( e + 1 )] == 0 && kind[static_cast<size_t>( e + 2 )] == -1 ) ) ) ++e;
			const double w = ( e - x + 1 ) * c;
			bool pierL = false, pierR = false;
			for ( int k = 1; k <= 2; ++k )
			{
				pierL = pierL || ( x - k >= 0 && kind[static_cast<size_t>( x - k )] == 1 );
				pierR = pierR || ( e + k < cols && kind[static_cast<size_t>( e + k )] == 1 );
			}
			if ( w >= 1.0 * unit && w <= 4.0 * unit && pierL && pierR )
			{
				// the arcade closed over it: the first row from 2 m up filled across half of the run or more, under 6 m
				int top = -1;
				for ( int y = static_cast<int>( 2.0 * unit / c ); y < static_cast<int>( 6.0 * unit / c ) && y < rows && top < 0; ++y )
				{
					int f = 0;
					for ( int k = x; k <= e; ++k ) f += occ[static_cast<size_t>( y ) * cols + k];
					if ( f >= 0.5 * ( e - x + 1 ) ) top = y;
				}
				int above = 0;
				if ( top >= 0 )
					for ( int y = top; y < std::min( rows, top + 8 ); ++y )
					{
						int f = 0;
						for ( int k = x; k <= e; ++k ) f += occ[static_cast<size_t>( y ) * cols + k];
						above += f >= 0.5 * ( e - x + 1 ) ? 1 : 0;
					}
				if ( top >= 0 && above >= 3 )
				{
					Arch a;
					a.u0 = x * c;
					a.u1 = ( e + 1 ) * c;
					a.top = top * c;
					a.depth = surface;
					out.push_back( a );
				}
			}
			x = e + 1;
		}
		return out;
	}

	bool OpenFaceRow( const std::vector<BuildingOutlines::WallPoint>& points, double length, double unit, int cue, std::string* why )
	{
		if ( why ) why->clear();
		if ( points.size() < 100 || length <= 0.0 || unit <= 0.0 || cue <= 0 ) { if ( why ) *why = "too few points"; return false; }
		// the face's surface: the median depth of its upper points (2.5 to 6 m: the piers and what they hold), else of its low band
		std::vector<double> ds;
		for ( const BuildingOutlines::WallPoint& q : points ) if ( q.h >= 2.5 * unit && q.h <= 6.0 * unit ) ds.push_back( q.d );
		if ( ds.size() < 30 )
		{
			ds.clear();
			for ( const BuildingOutlines::WallPoint& q : points ) if ( q.h >= 0.5 * unit && q.h <= 2.0 * unit ) ds.push_back( q.d );
		}
		if ( ds.size() < 30 ) { if ( why ) *why = "too few points on the face"; return false; }
		const double surface = median( ds );
		const double c = 0.25 * unit;
		const int cols = static_cast<int>( std::ceil( length / c ) ), rows = 6; // (0.5 to 2 m up in 0.25 m rows)
		if ( cols < 8 ) { if ( why ) *why = "a face under 2 m"; return false; }
		std::vector<unsigned char> occ( static_cast<size_t>( cols ) * rows, 0 );
		std::vector<std::vector<float>> light( static_cast<size_t>( cols ) ), lowLight( static_cast<size_t>( cols ) );
		std::vector<int> lowCount( static_cast<size_t>( cols ), 0 );
		for ( const BuildingOutlines::WallPoint& q : points )
		{
			if ( std::fabs( q.d - surface ) > 0.6 * unit || q.u < 0.0 || q.u >= length || q.h < 0.1 * unit || q.h >= 2.0 * unit ) continue;
			const int x = std::min( cols - 1, static_cast<int>( q.u / c ) );
			const bool lit = std::isfinite( q.bright ) && q.bright >= 0.0f;
			// (its foot, 0.1 to 0.5 m up: an arch reaches the ground, a shop window has its stall riser)
			if ( q.h < 0.5 * unit ) { ++lowCount[static_cast<size_t>( x )]; if ( lit ) lowLight[static_cast<size_t>( x )].push_back( q.bright ); continue; }
			const int y = std::min( rows - 1, static_cast<int>( ( q.h - 0.5 * unit ) / c ) );
			occ[static_cast<size_t>( y ) * cols + x] = 1;
			if ( lit ) light[static_cast<size_t>( x )].push_back( q.bright );
		}
		// the openings along the face: runs of open columns (one column of another kind between two open ones goes with them - a pier is 0.5 m
		// or more) 0.75 to 5 m wide, with a pier within 0.5 m on both sides, reaching the ground: at 0.1 to 0.5 m up 60 % of their columns
		// seen through (under 2 points) or dark (lowOpen, below; a shop window's stall riser is neither)
		std::vector<char> lowOpen( static_cast<size_t>( cols ), 0 );
		auto openings = [&]( const std::vector<int>& kind )
		{
			std::vector<std::pair<double, double>> out;
			for ( int x = 0; x < cols; )
			{
				if ( kind[static_cast<size_t>( x )] != -1 ) { ++x; continue; }
				int e = x;
				while ( e + 1 < cols && ( kind[static_cast<size_t>( e + 1 )] == -1 || ( e + 2 < cols && kind[static_cast<size_t>( e + 2 )] == -1 ) ) ) ++e;
				const double w = ( e - x + 1 ) * c;
				bool pierL = false, pierR = false;
				for ( int k = 1; k <= 2; ++k )
				{
					pierL = pierL || ( x - k >= 0 && kind[static_cast<size_t>( x - k )] == 1 );
					pierR = pierR || ( e + k < cols && kind[static_cast<size_t>( e + k )] == 1 );
				}
				int foot = 0;
				for ( int k = x; k <= e; ++k ) foot += lowOpen[static_cast<size_t>( k )] ? 1 : 0;
				if ( w >= 0.75 * unit && w <= 5.0 * unit && pierL && pierR && foot * 5 >= ( e - x + 1 ) * 3 ) out.emplace_back( x * c, ( e + 1 ) * c );
				x = e + 1;
			}
			return out;
		};
		// the longest row of them: of those 0.6 to 1.6 times their median width (a narrow gap beside a buttress is no arch), one after the
		// other, the next a step on or two or three (an arch missed between) - the step the lower quartile of their spacings, within 30 % of
		// it -, filling a third of the row's length or more (an arcade's arches are about as wide as its piers or wider; a solid front's
		// door and windows in a row are not)
		auto rowOf = [&]( const std::vector<std::pair<double, double>>& all )
		{
			if ( all.size() < 2 ) return all.size();
			std::vector<double> ws;
			for ( const auto& q : all ) ws.push_back( q.second - q.first );
			const double mw = median( ws );
			std::vector<std::pair<double, double>> o;
			for ( const auto& q : all ) if ( q.second - q.first >= 0.6 * mw && q.second - q.first <= 1.6 * mw ) o.push_back( q );
			if ( o.size() < 2 ) return o.size();
			std::vector<double> s;
			for ( size_t i = 1; i < o.size(); ++i ) s.push_back( 0.5 * ( o[i].first + o[i].second ) - 0.5 * ( o[i - 1].first + o[i - 1].second ) );
			std::vector<double> sq = s;
			std::sort( sq.begin(), sq.end() );
			const double step = sq[sq.size() / 4];
			size_t best = 0, run = 0;
			double width = 0.0;
			for ( size_t i = 0; i < o.size(); ++i )
			{
				bool sOk = false;
				for ( int k = 1; k <= 3 && i > 0; ++k ) sOk = sOk || std::fabs( s[i - 1] - k * step ) <= 0.3 * step;
				run = ( run > 0 && sOk ) ? run + 1 : 1;
				width = run == 1 ? o[i].second - o[i].first : width + o[i].second - o[i].first;
				const double span = o[i].second - o[i + 1 - run].first;
				if ( 3.0 * width >= span ) best = std::max( best, run );
			}
			return best;
		};
		bool open = false;
		char buf[256];
		std::string text;
		// (for the log: each opening's start and end along the face, metres)
		auto listOf = [&]( const std::vector<std::pair<double, double>>& o )
		{
			std::string t = " [";
			char b[48];
			for ( const auto& q : o ) { std::snprintf( b, sizeof( b ), "%s%.1f-%.1f", t.size() > 2 ? " " : "", q.first / unit, q.second / unit ); t += b; }
			return t + "]";
		};
		// each column seen through or not (its points 0.5 to 2 m up), and dark or light (the scan's colours: against the face's light, the
		// 85th percentile of the columns' medians)
		std::vector<int> kindSeen( static_cast<size_t>( cols ), 0 ), kindDark( static_cast<size_t>( cols ), 0 );
		for ( int x = 0; x < cols; ++x )
		{
			int f = 0;
			for ( int y = 0; y < rows; ++y ) f += occ[static_cast<size_t>( y ) * cols + x];
			kindSeen[static_cast<size_t>( x )] = f * 2 >= rows ? 1 : f * 5 <= rows ? -1 : 0;
		}
		std::vector<float> med( static_cast<size_t>( cols ), -1.0f ), have;
		for ( int x = 0; x < cols; ++x )
		{
			std::vector<float>& v = light[static_cast<size_t>( x )];
			if ( v.size() < 3 ) continue;
			std::nth_element( v.begin(), v.begin() + static_cast<std::ptrdiff_t>( v.size() / 2 ), v.end() );
			med[static_cast<size_t>( x )] = v[v.size() / 2];
			have.push_back( med[static_cast<size_t>( x )] );
		}
		double ref = 0.0;
		if ( have.size() >= 8 )
		{
			const size_t k = static_cast<size_t>( 0.85 * ( have.size() - 1 ) );
			std::nth_element( have.begin(), have.begin() + static_cast<std::ptrdiff_t>( k ), have.end() );
			ref = have[k];
			for ( int x = 0; x < cols; ++x )
			{
				const float m = med[static_cast<size_t>( x )];
				if ( m < 0.0f || ref <= 0.0 ) continue;
				kindDark[static_cast<size_t>( x )] = m < 0.66 * ref ? -1 : m >= 0.8 * ref ? 1 : 0;
			}
		}
		for ( int x = 0; x < cols; ++x )
		{
			std::vector<float>& v = lowLight[static_cast<size_t>( x )];
			bool dark = false;
			if ( v.size() >= 3 && ref > 0.0 )
			{
				std::nth_element( v.begin(), v.begin() + static_cast<std::ptrdiff_t>( v.size() / 2 ), v.end() );
				dark = v[v.size() / 2] < 0.66 * ref;
			}
			lowOpen[static_cast<size_t>( x )] = lowCount[static_cast<size_t>( x )] < 2 || dark ? 1 : 0;
		}
		auto judge = [&]( const std::vector<int>& kind, const char* name )
		{
			const std::vector<std::pair<double, double>> o = openings( kind );
			const size_t row = rowOf( o );
			open = open || row >= 3;
			std::snprintf( buf, sizeof( buf ), "%s%s: %zu openings, %zu in a row", text.empty() ? "" : "; ", name, o.size(), row );
			text += buf + listOf( o );
		};
		if ( cue & 1 ) judge( kindSeen, "seen through" );
		if ( ( cue & 2 ) && have.size() >= 8 ) judge( kindDark, "dark" );
		if ( ( cue & 4 ) )
		{
			// (both read together, column by column: open when seen through or dark, a pier when filled and not dark)
			std::vector<int> kind( static_cast<size_t>( cols ), 0 );
			for ( size_t x = 0; x < kind.size(); ++x )
				kind[x] = ( kindSeen[x] == -1 || kindDark[x] == -1 ) ? -1 : ( kindSeen[x] == 1 && kindDark[x] != -1 ) ? 1 : 0;
			judge( kind, "seen through or dark" );
		}
		if ( cue & 6 )
		{
			std::snprintf( buf, sizeof( buf ), " (the face's light %.0f, %zu columns with colours)", ref, have.size() );
			text += buf;
		}
		if ( why ) *why = text + ( open ? " -> open" : " -> solid" );
		return open;
	}
}
