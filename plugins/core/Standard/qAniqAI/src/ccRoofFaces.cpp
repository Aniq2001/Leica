//##########################################################################
//#                                                                        #
//#                 LEICA CLOUD MAPPER PLUGIN: qAniqAI                     #
//#                                                                        #
//##########################################################################

#include "ccRoofFaces.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <deque>
#include <limits>
#include <map>
#include <set>
#include <utility>

namespace RoofFaces
{
	namespace
	{
		const double kPi = 3.14159265358979323846;

		// least squares for z = a + b x + c y over (x, y, z); false when singular
		bool fitPlane( const std::vector<std::array<double, 3>>& p, double out[3], double* rms = nullptr )
		{
			if ( p.size() < 3 ) return false;
			double S[3][4] = {};
			for ( const auto& q : p )
			{
				const double r[3] = { 1.0, q[0], q[1] };
				for ( int i = 0; i < 3; ++i )
				{
					for ( int j = 0; j < 3; ++j ) S[i][j] += r[i] * r[j];
					S[i][3] += r[i] * q[2];
				}
			}
			for ( int c = 0; c < 3; ++c )
			{
				int piv = c;
				for ( int r = c + 1; r < 3; ++r ) if ( std::fabs( S[r][c] ) > std::fabs( S[piv][c] ) ) piv = r;
				if ( std::fabs( S[piv][c] ) < 1e-12 ) return false;
				for ( int j = 0; j < 4; ++j ) std::swap( S[c][j], S[piv][j] );
				for ( int r = 0; r < 3; ++r )
				{
					if ( r == c ) continue;
					const double f = S[r][c] / S[c][c];
					for ( int j = c; j < 4; ++j ) S[r][j] -= f * S[c][j];
				}
			}
			for ( int i = 0; i < 3; ++i ) out[i] = S[i][3] / S[i][i];
			if ( rms )
			{
				double e2 = 0.0;
				for ( const auto& q : p ) { const double e = q[2] - ( out[0] + out[1] * q[0] + out[2] * q[1] ); e2 += e * e; }
				*rms = std::sqrt( e2 / p.size() );
			}
			return true;
		}

		bool inside( const BuildingOutlines::Ring& ring, double x, double y )
		{
			bool in = false;
			for ( size_t a = 0, b = ring.size() - 1; a < ring.size(); b = a++ )
			{
				const BuildingOutlines::Point& p = ring[a];
				const BuildingOutlines::Point& q = ring[b];
				if ( ( p.y > y ) != ( q.y > y ) && x < ( q.x - p.x ) * ( y - p.y ) / ( q.y - p.y ) + p.x ) in = !in;
			}
			return in;
		}

		double percentile( std::vector<double> v, double q )
		{
			std::sort( v.begin(), v.end() );
			const double pos = q * ( v.size() - 1 );
			const size_t lo = static_cast<size_t>( std::floor( pos ) ), hi = std::min( v.size() - 1, lo + 1 );
			return v[lo] + ( v[hi] - v[lo] ) * ( pos - lo );
		}
	}

	std::vector<BuildingOutlines::RoofLine> Lines( const std::vector<BuildingOutlines::RoofPoint>& points, const BuildingOutlines::Ring& outline,
	                                               double unit, Stats* stats )
	{
		std::vector<BuildingOutlines::RoofLine> lines;
		if ( points.size() < 100 || outline.size() < 3 ) return lines;
		const double u = unit > 0.0 ? unit : 1.0;
		// ---- the height grid: the highest point of each cell, inside the outline
		double x0 = std::numeric_limits<double>::max(), y0 = x0, x1 = -x0, y1 = -x0;
		for ( const auto& p : points ) { x0 = std::min( x0, p.x ); y0 = std::min( y0, p.y ); x1 = std::max( x1, p.x ); y1 = std::max( y1, p.y ); }
		double c = 0.25 * u;
		while ( ( ( x1 - x0 ) / c + 1 ) * ( ( y1 - y0 ) / c + 1 ) > 4.0e6 ) c *= 1.5; // (a huge roof: coarser cells)
		const int nx = static_cast<int>( ( x1 - x0 ) / c ) + 1, ny = static_cast<int>( ( y1 - y0 ) / c ) + 1;
		const double none = -std::numeric_limits<double>::max();
		std::vector<double> H( static_cast<size_t>( nx ) * ny, none );
		auto at = [&]( int j, int i ) -> double& { return H[static_cast<size_t>( j ) * nx + i]; };
		for ( const auto& p : points )
		{
			const int i = std::min( nx - 1, static_cast<int>( ( p.x - x0 ) / c ) ), j = std::min( ny - 1, static_cast<int>( ( p.y - y0 ) / c ) );
			at( j, i ) = std::max( at( j, i ), p.z );
		}
		for ( int j = 0; j < ny; ++j )
			for ( int i = 0; i < nx; ++i )
				if ( at( j, i ) != none && !inside( outline, x0 + ( i + 0.5 ) * c, y0 + ( j + 0.5 ) * c ) ) at( j, i ) = none;
		auto X = [&]( int i ) { return x0 + ( i + 0.5 ) * c; };
		auto Y = [&]( int j ) { return y0 + ( j + 0.5 ) * c; };
		// ---- a plane at each cell from its 5 x 5 neighbourhood: its slope (normal) and how flat it is there
		const int R = 2;
		std::vector<double> rmsOf( H.size(), std::numeric_limits<double>::max() );
		std::vector<std::array<double, 3>> normalOf( H.size(), { 0.0, 0.0, 1.0 } );
		for ( int j = R; j < ny - R; ++j )
			for ( int i = R; i < nx - R; ++i )
			{
				if ( at( j, i ) == none ) continue;
				std::vector<std::array<double, 3>> w;
				for ( int dj = -R; dj <= R; ++dj )
					for ( int di = -R; di <= R; ++di )
						if ( at( j + dj, i + di ) != none ) w.push_back( { di * c, dj * c, at( j + dj, i + di ) } );
				if ( w.size() < 12 ) continue;
				double p[3], rms = 0.0;
				if ( !fitPlane( w, p, &rms ) ) continue;
				const double L = std::sqrt( p[1] * p[1] + p[2] * p[2] + 1.0 );
				rmsOf[static_cast<size_t>( j ) * nx + i] = rms;
				normalOf[static_cast<size_t>( j ) * nx + i] = { -p[1] / L, -p[2] / L, 1.0 / L };
			}
		// ---- region growing: the flattest cells first, each grown over its neighbours of the same slope and plane
		std::vector<int> label( H.size(), 0 );
		std::vector<size_t> order;
		for ( size_t k = 0; k < H.size(); ++k ) if ( rmsOf[k] < 0.08 * u ) order.push_back( k );
		std::sort( order.begin(), order.end(), [&]( size_t a, size_t b ) { return rmsOf[a] < rmsOf[b]; } );
		const double cosGrow = std::cos( 8.0 * kPi / 180.0 );
		std::map<int, std::vector<size_t>> cellsOf;
		int next = 0;
		for ( size_t seed : order )
		{
			if ( label[seed] ) continue;
			const int L = ++next;
			const auto& n0 = normalOf[seed];
			const double sx = X( static_cast<int>( seed % nx ) ), sy = Y( static_cast<int>( seed / nx ) ), sz = H[seed];
			std::deque<size_t> q{ seed };
			label[seed] = L;
			std::vector<size_t>& cells = cellsOf[L];
			cells.push_back( seed );
			while ( !q.empty() )
			{
				const size_t k = q.front();
				q.pop_front();
				const int j = static_cast<int>( k / nx ), i = static_cast<int>( k % nx );
				const int nb[4][2] = { { 1, 0 }, { -1, 0 }, { 0, 1 }, { 0, -1 } };
				for ( const auto& d : nb )
				{
					const int v = j + d[0], w = i + d[1];
					if ( v < 0 || v >= ny || w < 0 || w >= nx ) continue;
					const size_t m = static_cast<size_t>( v ) * nx + w;
					if ( label[m] || rmsOf[m] >= 0.08 * u ) continue;
					const auto& nm = normalOf[m];
					if ( nm[0] * n0[0] + nm[1] * n0[1] + nm[2] * n0[2] < cosGrow ) continue;
					const double zp = sz - ( n0[0] * ( X( w ) - sx ) + n0[1] * ( Y( v ) - sy ) ) / n0[2];
					if ( std::fabs( H[m] - zp ) > 0.15 * u ) continue;
					label[m] = L;
					cells.push_back( m );
					q.push_back( m );
				}
			}
		}
		// ---- faces of 1.5 m2 or more, each with its plane
		std::map<int, std::array<double, 3>> plane;
		for ( auto& kv : cellsOf )
		{
			if ( kv.second.size() * c * c < 1.5 * u * u )
			{
				for ( size_t k : kv.second ) label[k] = 0;
				continue;
			}
			std::vector<std::array<double, 3>> pts;
			for ( size_t k : kv.second ) pts.push_back( { X( static_cast<int>( k % nx ) ), Y( static_cast<int>( k / nx ) ), H[k] } );
			double p[3];
			if ( fitPlane( pts, p ) ) plane[kv.first] = { p[0], p[1], p[2] };
			else for ( size_t k : kv.second ) label[k] = 0;
		}
		if ( plane.size() < 2 ) return lines;
		auto zOn = [&]( int f, double x, double y ) { const auto& p = plane[f]; return p[0] + p[1] * x + p[2] * y; };
		// ---- the faces grown into the cells between them (the creases' own cells): three passes
		for ( int pass = 0; pass < 3; ++pass )
		{
			std::vector<int> grown = label;
			for ( int j = 0; j < ny; ++j )
				for ( int i = 0; i < nx; ++i )
				{
					const size_t k = static_cast<size_t>( j ) * nx + i;
					if ( label[k] || H[k] == none ) continue;
					int best = 0;
					double bd = 0.3 * u;
					for ( int dj = -1; dj <= 1; ++dj )
						for ( int di = -1; di <= 1; ++di )
						{
							const int v = j + dj, w = i + di;
							if ( v < 0 || v >= ny || w < 0 || w >= nx ) continue;
							const int f = label[static_cast<size_t>( v ) * nx + w];
							if ( !f ) continue;
							const double d = std::fabs( H[k] - zOn( f, X( i ), Y( j ) ) );
							if ( d < bd ) { bd = d; best = f; }
						}
					if ( best ) grown[k] = best;
				}
			label.swap( grown );
		}
		// ---- the borders between faces
		std::map<std::pair<int, int>, std::vector<std::array<double, 2>>> border;
		for ( int j = 0; j < ny; ++j )
			for ( int i = 0; i < nx; ++i )
			{
				const int a = label[static_cast<size_t>( j ) * nx + i];
				if ( !a ) continue;
				const int nb[4][2] = { { 1, 0 }, { 0, 1 }, { 1, 1 }, { 1, -1 } };
				for ( const auto& d : nb )
				{
					const int v = j + d[0], w = i + d[1];
					if ( v < 0 || v >= ny || w < 0 || w >= nx ) continue;
					const int b = label[static_cast<size_t>( v ) * nx + w];
					if ( !b || b == a ) continue;
					border[{ std::min( a, b ), std::max( a, b ) }].push_back( { 0.5 * ( X( i ) + X( w ) ), 0.5 * ( Y( j ) + Y( v ) ) } );
				}
			}
		// ---- a crease where two faces meet: their planes' intersection, cut to their border
		struct Crease
		{
			int a = 0, b = 0;
			std::array<double, 3> p0, p1;
		};
		std::vector<Crease> creases;
		const double cosCrease = std::cos( 12.0 * kPi / 180.0 );
		for ( const auto& kv : border )
		{
			if ( kv.second.size() < 8 ) continue; // (a shared border of about 2 m or more)
			const int a = kv.first.first, b = kv.first.second;
			const auto& pa = plane[a];
			const auto& pb = plane[b];
			const double la = std::sqrt( pa[1] * pa[1] + pa[2] * pa[2] + 1.0 ), lb = std::sqrt( pb[1] * pb[1] + pb[2] * pb[2] + 1.0 );
			if ( ( pa[1] * pb[1] + pa[2] * pb[2] + 1.0 ) / ( la * lb ) > cosCrease ) continue; // (nearly one slope: no crease)
			const double A = pa[1] - pb[1], B = pa[2] - pb[2], C = pb[0] - pa[0]; // the line A x + B y = C, in plan
			const double AB = std::hypot( A, B );
			if ( AB < 1e-9 ) continue;
			const double dx = -B / AB, dy = A / AB;
			double mx = 0.0, my = 0.0;
			for ( const auto& p : kv.second ) { mx += p[0]; my += p[1]; }
			mx /= kv.second.size();
			my /= kv.second.size();
			const double off = ( A * mx + B * my - C ) / ( AB * AB );
			const double ox = mx - off * A, oy = my - off * B; // the border's middle, onto the line
			std::vector<double> dist, along;
			for ( const auto& p : kv.second )
			{
				const double t = ( p[0] - ox ) * dx + ( p[1] - oy ) * dy, d = std::fabs( -( p[0] - ox ) * dy + ( p[1] - oy ) * dx );
				dist.push_back( d );
				if ( d < 1.0 * u ) along.push_back( t );
			}
			if ( percentile( dist, 0.25 ) > 0.6 * u || along.size() < 8 ) continue;
			const double lo = percentile( along, 0.02 ), hi = percentile( along, 0.98 );
			if ( hi - lo < 1.0 * u ) continue;
			Crease cr;
			cr.a = a;
			cr.b = b;
			cr.p0 = { ox + dx * lo, oy + dy * lo, 0.0 };
			cr.p1 = { ox + dx * hi, oy + dy * hi, 0.0 };
			cr.p0[2] = zOn( a, cr.p0[0], cr.p0[1] );
			cr.p1[2] = zOn( a, cr.p1[0], cr.p1[1] );
			creases.push_back( cr );
		}
		// ---- the ends within 1 m of each other joined at one corner: on all the meeting faces' planes (least squares)
		size_t corners = 0;
		std::vector<std::pair<size_t, int>> ends;
		for ( size_t k = 0; k < creases.size(); ++k ) { ends.push_back( { k, 0 } ); ends.push_back( { k, 1 } ); }
		auto endOf = [&]( const std::pair<size_t, int>& e ) -> std::array<double, 3>& { return e.second == 0 ? creases[e.first].p0 : creases[e.first].p1; };
		std::vector<char> done( ends.size(), 0 );
		for ( size_t s = 0; s < ends.size(); ++s )
		{
			if ( done[s] ) continue;
			const std::array<double, 3> e0 = endOf( ends[s] );
			std::vector<size_t> group;
			for ( size_t t = s; t < ends.size(); ++t )
			{
				if ( done[t] ) continue;
				const auto& e = endOf( ends[t] );
				if ( std::sqrt( ( e[0] - e0[0] ) * ( e[0] - e0[0] ) + ( e[1] - e0[1] ) * ( e[1] - e0[1] ) + ( e[2] - e0[2] ) * ( e[2] - e0[2] ) ) <= 1.0 * u ) group.push_back( t );
			}
			for ( size_t t : group ) done[t] = 1;
			if ( group.size() < 2 ) continue;
			std::array<double, 3> mean = { 0.0, 0.0, 0.0 };
			std::set<int> faces;
			for ( size_t t : group )
			{
				const auto& e = endOf( ends[t] );
				for ( int k = 0; k < 3; ++k ) mean[k] += e[k] / group.size();
				faces.insert( creases[ends[t].first].a );
				faces.insert( creases[ends[t].first].b );
			}
			std::array<double, 3> corner = mean;
			if ( faces.size() >= 3 )
			{
				// a0 + a1 x + a2 y - z = 0 for each face: the normal equations of [a1 a2 -1] (x y z) = -a0
				double M[3][4] = {};
				for ( int f : faces )
				{
					const auto& p = plane[f];
					const double r[3] = { p[1], p[2], -1.0 };
					for ( int i = 0; i < 3; ++i )
					{
						for ( int j = 0; j < 3; ++j ) M[i][j] += r[i] * r[j];
						M[i][3] += r[i] * -p[0];
					}
				}
				bool ok = true;
				for ( int col = 0; col < 3 && ok; ++col )
				{
					int piv = col;
					for ( int r = col + 1; r < 3; ++r ) if ( std::fabs( M[r][col] ) > std::fabs( M[piv][col] ) ) piv = r;
					if ( std::fabs( M[piv][col] ) < 1e-9 ) { ok = false; break; }
					for ( int j = 0; j < 4; ++j ) std::swap( M[col][j], M[piv][j] );
					for ( int r = 0; r < 3; ++r )
					{
						if ( r == col ) continue;
						const double f = M[r][col] / M[col][col];
						for ( int j = col; j < 4; ++j ) M[r][j] -= f * M[col][j];
					}
				}
				if ( ok )
				{
					const std::array<double, 3> v = { M[0][3] / M[0][0], M[1][3] / M[1][1], M[2][3] / M[2][2] };
					if ( std::sqrt( ( v[0] - mean[0] ) * ( v[0] - mean[0] ) + ( v[1] - mean[1] ) * ( v[1] - mean[1] ) + ( v[2] - mean[2] ) * ( v[2] - mean[2] ) ) <= 1.5 * u )
						corner = v;
				}
			}
			for ( size_t t : group ) endOf( ends[t] ) = corner;
			++corners;
		}
		// ---- each crease a ridge, hip or valley. Beside it the roof is the lower of the two planes where it folds down (a ridge
		// or a hip) and the higher where it folds up (a valley): which of the two the roof's own heights (the grid) lie closer to,
		// at 0.5, 0.75 and 1 m to either side along it, decides
		auto gridAt = [&]( double x, double y ) -> double
		{
			const int i = static_cast<int>( ( x - x0 ) / c ), j = static_cast<int>( ( y - y0 ) / c );
			if ( i < 0 || i >= nx || j < 0 || j >= ny ) return none;
			return at( j, i );
		};
		for ( const Crease& cr : creases )
		{
			const double L = std::hypot( cr.p1[0] - cr.p0[0], cr.p1[1] - cr.p0[1] );
			if ( L < 0.5 * u ) continue;
			const double nxv = -( cr.p1[1] - cr.p0[1] ) / L, nyv = ( cr.p1[0] - cr.p0[0] ) / L;
			int down = 0, up = 0;
			for ( double t : { 0.25, 0.5, 0.75 } )
				for ( double s : { -1.0, -0.75, -0.5, 0.5, 0.75, 1.0 } )
				{
					const double x = cr.p0[0] + ( cr.p1[0] - cr.p0[0] ) * t + nxv * s * u, y = cr.p0[1] + ( cr.p1[1] - cr.p0[1] ) * t + nyv * s * u;
					const double h = gridAt( x, y );
					if ( h == none ) continue;
					const double za = zOn( cr.a, x, y ), zb = zOn( cr.b, x, y );
					( std::fabs( h - std::min( za, zb ) ) <= std::fabs( h - std::max( za, zb ) ) ? down : up ) += 1;
				}
			const bool rising = up > down;
			BuildingOutlines::RoofLine rl;
			rl.kind = rising ? BuildingOutlines::RoofLine::Valley
			          : std::fabs( cr.p1[2] - cr.p0[2] ) < 0.1 * L ? BuildingOutlines::RoofLine::Ridge
			                                                         : BuildingOutlines::RoofLine::Hip;
			rl.x0 = cr.p0[0]; rl.y0 = cr.p0[1]; rl.z0 = cr.p0[2];
			rl.x1 = cr.p1[0]; rl.y1 = cr.p1[1]; rl.z1 = cr.p1[2];
			lines.push_back( rl );
		}
		if ( stats )
		{
			stats->faces = plane.size();
			stats->lines = lines.size();
			stats->corners = corners;
		}
		return lines;
	}
}
