//##########################################################################
//#                                                                        #
//#                 LEICA CLOUD MAPPER PLUGIN: qAniqAI                     #
//#                                                                        #
//##########################################################################

#include "ccStraightSides.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace StraightSides
{
	namespace
	{
		using Point = BuildingOutlines::Point;
		const double kPi = 3.14159265358979323846;

		// Douglas-Peucker on an open chain: the points kept marked in 'keep'
		void simplify( const std::vector<Point>& P, size_t a, size_t b, double tol, std::vector<char>& keep )
		{
			if ( b <= a + 1 ) return;
			const double dx = P[b].x - P[a].x, dy = P[b].y - P[a].y, L = std::hypot( dx, dy );
			double worst = -1.0;
			size_t at = a;
			for ( size_t i = a + 1; i < b; ++i )
			{
				const double d = L > 0.0 ? std::fabs( ( P[i].x - P[a].x ) * dy - ( P[i].y - P[a].y ) * dx ) / L : std::hypot( P[i].x - P[a].x, P[i].y - P[a].y );
				if ( d > worst ) { worst = d; at = i; }
			}
			if ( worst <= tol ) return;
			keep[at] = 1;
			simplify( P, a, at, tol, keep );
			simplify( P, at, b, tol, keep );
		}

		struct Line
		{
			Point p, d; // a point on it, its unit direction
		};

		// the straight line through P[a..b] (least squares, square to the line); through 'anchor' when given
		Line fitLine( const std::vector<Point>& P, size_t a, size_t b, const Point* anchor )
		{
			Point c{ 0.0, 0.0 };
			if ( anchor ) c = *anchor;
			else
			{
				for ( size_t i = a; i <= b; ++i ) { c.x += P[i].x; c.y += P[i].y; }
				c.x /= ( b - a + 1 ); c.y /= ( b - a + 1 );
			}
			double sxx = 0.0, sxy = 0.0, syy = 0.0;
			for ( size_t i = a; i <= b; ++i )
			{
				const double dx = P[i].x - c.x, dy = P[i].y - c.y;
				sxx += dx * dx; sxy += dx * dy; syy += dy * dy;
			}
			const double angle = 0.5 * std::atan2( 2.0 * sxy, sxx - syy );
			Point d{ std::cos( angle ), std::sin( angle ) };
			// (pointing along the chain)
			if ( d.x * ( P[b].x - P[a].x ) + d.y * ( P[b].y - P[a].y ) < 0.0 ) { d.x = -d.x; d.y = -d.y; }
			return { c, d };
		}

		double turn( const Point& a, const Point& b, const Point& c )
		{
			const double ux = b.x - a.x, uy = b.y - a.y, vx = c.x - b.x, vy = c.y - b.y;
			const double lu = std::hypot( ux, uy ), lv = std::hypot( vx, vy );
			if ( lu <= 0.0 || lv <= 0.0 ) return 0.0;
			return std::acos( std::max( -1.0, std::min( 1.0, ( ux * vx + uy * vy ) / ( lu * lv ) ) ) );
		}
	}

	BuildingOutlines::Ring Straighten( const BuildingOutlines::Ring& face, double tol, double minPiece, double flatDeg, double joinDeg )
	{
		const size_t n = face.size();
		if ( n < 4 ) return face;
		// the chain: from the bottom's right end (vertex 1) round the top to its left end (vertex 0)
		std::vector<Point> chain( face.begin() + 1, face.end() );
		chain.push_back( face[0] );
		std::vector<char> keep( chain.size(), 0 );
		keep.front() = keep.back() = 1;
		simplify( chain, 0, chain.size() - 1, tol, keep );
		std::vector<size_t> K;
		for ( size_t i = 0; i < chain.size(); ++i )
			if ( keep[i] ) K.push_back( i );

		// neighbouring pieces turning less than 'joinDeg' are one straight piece: a least-squares line through their original
		// points (through the chain's own end for the first and the last), new corners where the lines meet - a rounded gable
		// or arc comes out as straight slopes, not a many-sided polygon
		std::vector<Point> C;
		{
			const double join = joinDeg * kPi / 180.0;
			std::vector<std::pair<size_t, size_t>> groups; // pieces [first, last]; piece j runs from K[j] to K[j + 1]
			const size_t pieces = K.size() - 1;
			size_t first = 0;
			for ( size_t j = 1; j <= pieces; ++j )
				if ( j == pieces || turn( chain[K[j - 1]], chain[K[j]], chain[K[j + 1]] ) >= join )
				{
					groups.emplace_back( first, j - 1 );
					first = j;
				}
			std::vector<Line> lines;
			for ( size_t g = 0; g < groups.size(); ++g )
			{
				const size_t a = K[groups[g].first], b = K[groups[g].second + 1];
				if ( groups[g].first == groups[g].second )
				{
					const double L = std::hypot( chain[b].x - chain[a].x, chain[b].y - chain[a].y );
					lines.push_back( { chain[a], L > 0.0 ? Point{ ( chain[b].x - chain[a].x ) / L, ( chain[b].y - chain[a].y ) / L } : Point{ 1.0, 0.0 } } );
				}
				else
				{
					const Point* anchor = g == 0 ? &chain.front() : g + 1 == groups.size() ? &chain.back() : nullptr;
					lines.push_back( fitLine( chain, a, b, anchor ) );
				}
			}
			C.push_back( chain.front() );
			for ( size_t g = 0; g + 1 < groups.size(); ++g )
			{
				const Point& shared = chain[K[groups[g].second + 1]];
				const Line& l1 = lines[g];
				const Line& l2 = lines[g + 1];
				const double det = l1.d.x * l2.d.y - l1.d.y * l2.d.x;
				Point corner = shared;
				if ( std::fabs( det ) > std::sin( 5.0 * kPi / 180.0 ) )
				{
					const double t = ( ( l2.p.x - l1.p.x ) * l2.d.y - ( l2.p.y - l1.p.y ) * l2.d.x ) / det;
					const Point x{ l1.p.x + t * l1.d.x, l1.p.y + t * l1.d.y };
					// (not far from where the pieces met: lines nearly in line meet far away)
					if ( std::hypot( x.x - shared.x, x.y - shared.y ) <= 5.0 * tol ) corner = x;
				}
				C.push_back( corner );
			}
			C.push_back( chain.back() );
		}

		// (the uprights at the face's two ends: the bottom's ends and the points straight over them stay)
		const double uStart = face[1].x, uEnd = face[0].x;
		// short pieces merged into their neighbours
		for ( bool merged = true; merged && C.size() > 3; )
		{
			merged = false;
			size_t best = 0;
			double shortest = minPiece;
			for ( size_t i = 0; i + 1 < C.size(); ++i )
			{
				const double L = std::hypot( C[i + 1].x - C[i].x, C[i + 1].y - C[i].y );
				if ( L < shortest ) { shortest = L; best = i; merged = true; }
			}
			if ( !merged ) break;
			const size_t i = best, j = best + 1;
			if ( i == 0 ) C.erase( C.begin() + 1 );                                                 // (onto the chain's start)
			else if ( j == C.size() - 1 ) C.erase( C.begin() + static_cast<std::ptrdiff_t>( i ) ); // (onto its end)
			else
			{
				C[i] = { 0.5 * ( C[i].x + C[j].x ), 0.5 * ( C[i].y + C[j].y ) };
				C.erase( C.begin() + static_cast<std::ptrdiff_t>( j ) );
			}
		}
		// level and upright pieces squared (twice: a corner shared by two squared pieces settles)
		const double flat = flatDeg * kPi / 180.0;
		for ( int pass = 0; pass < 2; ++pass )
			for ( size_t i = 0; i + 1 < C.size(); ++i )
			{
				const double du = C[i + 1].x - C[i].x, dz = C[i + 1].y - C[i].y;
				if ( std::hypot( du, dz ) <= 0.0 ) continue;
				const double a = std::atan2( std::fabs( dz ), std::fabs( du ) );
				if ( a < flat )
				{
					// (the bottom's ends stay on the ground)
					if ( i == 0 || i + 1 == C.size() - 1 ) continue;
					const double z = 0.5 * ( C[i].y + C[i + 1].y );
					C[i].y = C[i + 1].y = z;
				}
				else if ( a > kPi / 2.0 - flat )
				{
					double u = 0.5 * ( C[i].x + C[i + 1].x );
					if ( i == 0 ) u = uStart;
					else if ( i + 1 == C.size() - 1 ) u = uEnd;
					C[i].x = C[i + 1].x = u;
				}
			}
		// (a corner squaring left in line with its neighbours goes)
		for ( size_t i = 1; i + 1 < C.size(); )
		{
			if ( turn( C[i - 1], C[i], C[i + 1] ) < 1e-3 ) C.erase( C.begin() + static_cast<std::ptrdiff_t>( i ) );
			else ++i;
		}
		BuildingOutlines::Ring out;
		out.push_back( face[0] );
		for ( size_t i = 0; i + 1 < C.size(); ++i ) out.push_back( C[i] ); // (the chain's last point is face[0] again)
		return out;
	}

	BuildingOutlines::Ring ClipTop( const BuildingOutlines::Ring& face, double u0, double u1, double top )
	{
		const size_t n = face.size();
		if ( n < 4 || u1 <= u0 ) return face;
		// the top chain from vertex 1 round to vertex 0, cut where it crosses u0, u1 and the height 'top' between them
		std::vector<Point> chain( face.begin() + 1, face.end() );
		chain.push_back( face[0] );
		std::vector<Point> cut;
		cut.push_back( chain[0] );
		for ( size_t i = 0; i + 1 < chain.size(); ++i )
		{
			const Point a = chain[i], b = chain[i + 1];
			std::vector<double> ts;
			for ( double u : { u0, u1 } )
				if ( ( a.x - u ) * ( b.x - u ) < 0.0 ) ts.push_back( ( u - a.x ) / ( b.x - a.x ) );
			if ( ( a.y - top ) * ( b.y - top ) < 0.0 ) ts.push_back( ( top - a.y ) / ( b.y - a.y ) );
			std::sort( ts.begin(), ts.end() );
			for ( double t : ts ) cut.push_back( { a.x + ( b.x - a.x ) * t, a.y + ( b.y - a.y ) * t } );
			cut.push_back( b );
		}
		bool changed = false;
		for ( size_t i = 1; i + 1 < cut.size(); ++i ) // (not the bottom's two ends)
			if ( cut[i].x >= u0 - 1e-9 && cut[i].x <= u1 + 1e-9 && cut[i].y > top ) { cut[i].y = top; changed = true; }
		if ( !changed ) return face;
		BuildingOutlines::Ring out;
		out.push_back( face[0] );
		for ( size_t i = 0; i + 1 < cut.size(); ++i )
			if ( out.empty() || std::hypot( cut[i].x - out.back().x, cut[i].y - out.back().y ) > 1e-9 ) out.push_back( cut[i] );
		return out;
	}

	BuildingOutlines::Ring RedrawBumps( const BuildingOutlines::Ring& face, std::vector<Point> samples, const std::vector<Point>& raw, double minRise,
	                                    double maxWidth, double edgeRise, double window, size_t* redrawn, bool levelSides )
	{
		if ( face.size() < 4 || samples.size() < 8 ) return face;
		std::sort( samples.begin(), samples.end(), []( const Point& a, const Point& b ) { return a.x < b.x; } );
		const size_t m = samples.size();
		const double metre = maxWidth / 2.5; // (the bumps are under 2.5 m wide)
		// the wall top under each point: the median of the points within window / 2 along
		std::vector<double> level( m );
		{
			size_t lo = 0, hi = 0;
			std::vector<double> zs;
			for ( size_t i = 0; i < m; ++i )
			{
				while ( samples[lo].x < samples[i].x - 0.5 * window ) ++lo;
				while ( hi < m && samples[hi].x <= samples[i].x + 0.5 * window ) ++hi;
				zs.clear();
				for ( size_t j = lo; j < hi; ++j ) zs.push_back( samples[j].y );
				std::nth_element( zs.begin(), zs.begin() + static_cast<std::ptrdiff_t>( zs.size() / 2 ), zs.end() );
				level[i] = zs[zs.size() / 2];
			}
		}
		auto levelAt = [&]( double u )
		{
			const auto it = std::lower_bound( samples.begin(), samples.end(), u, []( const Point& p, double v ) { return p.x < v; } );
			const size_t i = std::min( m - 1, static_cast<size_t>( it - samples.begin() ) );
			return level[i];
		};
		// the top chain (from the bottom's right end round to its left end), its height along it
		std::vector<Point> chain( face.begin() + 1, face.end() );
		chain.push_back( face[0] );
		struct Bump
		{
			double u0, u1, base0, base1, top, centre;
			bool   pointed;
		};
		std::vector<Bump> bumps;
		for ( size_t i = 0; i < m; )
		{
			if ( samples[i].y < level[i] + edgeRise ) { ++i; continue; }
			size_t j = i;
			while ( j + 1 < m && samples[j + 1].y >= level[j + 1] + edgeRise && samples[j + 1].x - samples[j].x <= 0.6 * metre ) ++j;
			const size_t first = i, last = j;
			i = j + 1;
			// (its edges where the points cross the wall top + edgeRise, between the last one under and the first one over)
			auto cross = [&]( size_t in, size_t out )
			{
				const double zin = samples[in].y - ( level[in] + edgeRise ), zout = samples[out].y - ( level[out] + edgeRise );
				const double t = zin - zout != 0.0 ? zin / ( zin - zout ) : 0.5;
				return samples[in].x + ( samples[out].x - samples[in].x ) * std::max( 0.0, std::min( 1.0, t ) );
			};
			const double u0 = first > 0 ? cross( first, first - 1 ) : samples[first].x;
			const double u1 = last + 1 < m ? cross( last, last + 1 ) : samples[last].x;
			if ( first == 0 || last + 1 == m || u1 - u0 >= maxWidth || u1 - u0 <= 0.0 ) continue; // (not at the wall's ends)
			std::vector<double> zs;
			double lvl = 0.0;
			for ( size_t k = first; k <= last; ++k ) { zs.push_back( samples[k].y ); lvl += level[k] / ( last - first + 1 ); }
			// (its height: the 98th percentile of the points over it - the face's own when given, else the wall tops')
			{
				std::vector<double> own;
				for ( const Point& q : raw )
					if ( q.x >= u0 && q.x <= u1 ) own.push_back( q.y );
				if ( own.size() >= 10 ) zs.swap( own );
			}
			std::sort( zs.begin(), zs.end() );
			const double top = zs[std::min( zs.size() - 1, static_cast<size_t>( 0.98 * ( zs.size() - 1 ) + 0.5 ) )];
			if ( top - lvl < minRise ) continue;
			// (on a level wall top: the wall top 2 m either side within 0.25 m)
			const double l0 = levelAt( u0 - 2.0 * metre ), l1 = levelAt( u1 + 2.0 * metre );
			if ( std::fabs( l0 - l1 ) > 0.25 * metre ) continue;
			// (and level on each side on its own, from 1 to 3 m out: a gable's peak has the same height 2 m either side, on its two
			// slopes - St Peter MERGE's transept ends, gables rising 8.5 m over 9 m, were redrawn as a 2 m spike on a level top
			// 8 m under the gable, 2 Dec 2026. 'levelSides' false as before)
			if ( levelSides )
			{
				const double s0 = levelAt( u0 - 1.0 * metre ) - levelAt( u0 - 3.0 * metre ), s1 = levelAt( u1 + 1.0 * metre ) - levelAt( u1 + 3.0 * metre );
				if ( std::fabs( s0 ) > 0.25 * metre || std::fabs( s1 ) > 0.25 * metre ) continue;
			}
			// pointed when its points narrow to a tip: under half its base wide at 80 % of its height
			// (its width there where the points cross that height, between the last one under and the first one over)
			const double z80 = lvl + 0.8 * ( top - lvl );
			size_t a80 = last + 1, b80 = first;
			for ( size_t k = first; k <= last; ++k )
				if ( samples[k].y >= z80 ) { a80 = std::min( a80, k ); b80 = std::max( b80, k ); }
			auto at80 = [&]( size_t in, size_t out )
			{
				const double t = samples[in].y - samples[out].y != 0.0 ? ( samples[in].y - z80 ) / ( samples[in].y - samples[out].y ) : 0.5;
				return samples[in].x + ( samples[out].x - samples[in].x ) * std::max( 0.0, std::min( 1.0, t ) );
			};
			bool pointed = a80 <= b80 && at80( b80, b80 + 1 ) - at80( a80, a80 - 1 ) < 0.5 * ( u1 - u0 );
			{
				// (from the face's own points when it has them: their second highest in each 0.1 m along the bump - the wall tops, one in
				// 0.25 m, are the third highest of a thin tip and can read a pointed pinnacle as a flat one: St Peter drone)
				const double step = 0.1 * metre;
				const int    cells = std::max( 1, static_cast<int>( std::ceil( ( u1 - u0 ) / step ) ) );
				// (the second highest in each: a stray point alone does not widen it)
				std::vector<double> high( static_cast<size_t>( cells ), -std::numeric_limits<double>::max() ), first( high );
				size_t count = 0;
				for ( const Point& q : raw )
					if ( q.x >= u0 && q.x <= u1 )
					{
						const size_t c = static_cast<size_t>( std::min( cells - 1, static_cast<int>( ( q.x - u0 ) / step ) ) );
						if ( q.y > first[c] ) { high[c] = first[c]; first[c] = q.y; }
						else if ( q.y > high[c] ) high[c] = q.y;
						++count;
					}
				if ( count >= 10 )
				{
					int c0 = cells, c1 = -1;
					for ( int c = 0; c < cells; ++c )
						if ( high[static_cast<size_t>( c )] >= z80 ) { c0 = std::min( c0, c ); c1 = std::max( c1, c ); }
					pointed = c1 >= c0 && ( c1 - c0 + 1 ) * step < 0.5 * ( u1 - u0 );
				}
			}
			bumps.push_back( { u0, u1, lvl, lvl, top, 0.5 * ( u0 + u1 ), pointed } );
		}
		if ( bumps.empty() ) return face;
		// each bump in the line: the line's corners over it and up to half a bump's width either side (standing over the wall top)
		// go, the bump's own shape goes in, its base on the line where the line is left
		for ( const Bump& b : bumps )
		{
			const double reach = 0.5 * ( b.u1 - b.u0 ) + 0.5 * metre;
			std::vector<Point> kept;
			kept.push_back( chain.front() );
			for ( size_t i = 1; i + 1 < chain.size(); ++i )
			{
				const Point& p = chain[i];
				const bool near = p.x > b.u0 - reach && p.x < b.u1 + reach;
				if ( near && ( ( p.x > b.u0 && p.x < b.u1 ) || p.y > b.base0 + 0.5 * edgeRise ) ) continue;
				kept.push_back( p );
			}
			kept.push_back( chain.back() );
			// the line's height where the bump's base meets it
			auto heightAt = [&]( double u )
			{
				for ( size_t i = 0; i + 1 < kept.size(); ++i )
				{
					const Point& a = kept[i];
					const Point& c = kept[i + 1];
					if ( ( a.x - u ) * ( c.x - u ) <= 0.0 && a.x != c.x ) return a.y + ( c.y - a.y ) * ( u - a.x ) / ( c.x - a.x );
				}
				return b.base0;
			};
			const double z1 = heightAt( b.u1 ), z0 = heightAt( b.u0 );
			std::vector<Point> shape; // (the chain runs from high u to low u)
			shape.push_back( { b.u1, z1 } );
			if ( b.pointed ) shape.push_back( { b.centre, b.top } );
			else { shape.push_back( { b.u1, b.top } ); shape.push_back( { b.u0, b.top } ); }
			shape.push_back( { b.u0, z0 } );
			std::vector<Point> next;
			bool inserted = false;
			for ( size_t i = 0; i < kept.size(); ++i )
			{
				if ( !inserted && i > 0 && kept[i].x <= b.u0 && kept[i - 1].x >= b.u1 )
				{
					next.insert( next.end(), shape.begin(), shape.end() );
					inserted = true;
				}
				next.push_back( kept[i] );
			}
			if ( !inserted ) continue;
			chain.swap( next );
			if ( redrawn ) ++*redrawn;
		}
		BuildingOutlines::Ring out;
		out.push_back( face[0] );
		for ( size_t i = 0; i + 1 < chain.size(); ++i ) out.push_back( chain[i] );
		return out;
	}

	size_t Bends( const BuildingOutlines::Ring& line, bool closed, double deg )
	{
		const size_t n = line.size();
		if ( n < 3 ) return 0;
		const double c = std::cos( deg * kPi / 180.0 );
		size_t bends = 0;
		const size_t last = closed ? n : n - 2;
		for ( size_t k = 0; k < last; ++k )
		{
			const Point& a = line[k];
			const Point& b = line[( k + 1 ) % n];
			const Point& d = line[( k + 2 ) % n];
			const double ux = b.x - a.x, uy = b.y - a.y, vx = d.x - b.x, vy = d.y - b.y;
			const double lu = std::hypot( ux, uy ), lv = std::hypot( vx, vy );
			if ( lu <= 0.0 || lv <= 0.0 ) continue;
			bends += ( ux * vx + uy * vy ) / ( lu * lv ) < c ? 1 : 0;
		}
		return bends;
	}
}
