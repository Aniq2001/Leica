//##########################################################################
//#                                                                        #
//#                 LEICA CLOUD MAPPER PLUGIN: qAniqAI                     #
//#                                                                        #
//##########################################################################

#include "ccRoofCheck.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace RoofCheck
{
	Points::Points( const std::vector<P3>& points, double unit ) : m_points( points ), m_unit( unit > 0.0 ? unit : 1.0 ), m_cell( 0.5 * ( unit > 0.0 ? unit : 1.0 ) )
	{
		for ( unsigned i = 0; i < m_points.size(); ++i )
			m_columns[key( static_cast<int64_t>( std::floor( m_points[i][0] / m_cell ) ), static_cast<int64_t>( std::floor( m_points[i][1] / m_cell ) ) )].push_back( i );
	}

	template <typename F> void Points::near( double x, double y, double r, F&& f ) const
	{
		const int64_t x0 = static_cast<int64_t>( std::floor( ( x - r ) / m_cell ) ), x1 = static_cast<int64_t>( std::floor( ( x + r ) / m_cell ) );
		const int64_t y0 = static_cast<int64_t>( std::floor( ( y - r ) / m_cell ) ), y1 = static_cast<int64_t>( std::floor( ( y + r ) / m_cell ) );
		for ( int64_t ix = x0; ix <= x1; ++ix )
			for ( int64_t iy = y0; iy <= y1; ++iy )
			{
				const auto it = m_columns.find( key( ix, iy ) );
				if ( it == m_columns.end() ) continue;
				for ( unsigned i : it->second ) f( m_points[i] );
			}
	}

	namespace
	{
		// (numpy's percentile: linear between the two nearest)
		double percentile( std::vector<double>& v, double q )
		{
			std::sort( v.begin(), v.end() );
			const double pos = q * ( v.size() - 1 );
			const size_t lo = static_cast<size_t>( std::floor( pos ) ), hi = std::min( v.size() - 1, lo + 1 );
			return v[lo] + ( v[hi] - v[lo] ) * ( pos - lo );
		}

		// least squares: the sum of squared residuals of y against the columns of A (n rows, m <= 4 columns); coef out
		double fit( const std::vector<std::array<double, 4>>& A, const std::vector<double>& y, int m, double coef[4] )
		{
			double N[4][5] = {};
			for ( size_t r = 0; r < y.size(); ++r )
				for ( int i = 0; i < m; ++i )
				{
					for ( int j = 0; j < m; ++j ) N[i][j] += A[r][i] * A[r][j];
					N[i][4] += A[r][i] * y[r];
				}
			// (Gauss-Jordan with partial pivoting; a singular system: no fit)
			for ( int c = 0; c < m; ++c )
			{
				int p = c;
				for ( int r = c + 1; r < m; ++r ) if ( std::fabs( N[r][c] ) > std::fabs( N[p][c] ) ) p = r;
				if ( std::fabs( N[p][c] ) < 1e-12 ) return std::numeric_limits<double>::max();
				for ( int j = 0; j < 5; ++j ) std::swap( N[c][j], N[p][j] );
				for ( int r = 0; r < m; ++r )
				{
					if ( r == c ) continue;
					const double f = N[r][c] / N[c][c];
					for ( int j = c; j < 5; ++j ) N[r][j] -= f * N[c][j];
				}
			}
			for ( int i = 0; i < m; ++i ) coef[i] = N[i][4] / N[i][i];
			double rss = 0.0;
			for ( size_t r = 0; r < y.size(); ++r )
			{
				double e = y[r];
				for ( int i = 0; i < m; ++i ) e -= A[r][i] * coef[i];
				rss += e * e;
			}
			return rss;
		}

		enum class Piece { Supported, OffCrease, Unsupported, Unseen };

		// one place on the line: c (x, y), its direction (tx, ty), the line's height zl
		Piece look( const Points& points, double cx, double cy, double tx, double ty, double zl, double heightOffMax )
		{
			const double u = points.unit(), half = 2.0 * u, bin = 0.2 * u;
			const int    bins = 20;
			const double nx = -ty, ny = tx;
			std::vector<std::vector<double>> inBin( bins );
			size_t n = 0;
			points.near( cx, cy, std::hypot( half, 0.25 * u ), [&]( const P3& p )
			{
				const double dx = p[0] - cx, dy = p[1] - cy;
				const double along = dx * tx + dy * ty, across = dx * nx + dy * ny;
				if ( std::fabs( along ) > 0.25 * u || std::fabs( across ) >= half ) return;
				const int b = std::min( bins - 1, std::max( 0, static_cast<int>( std::floor( ( across + half ) / bin ) ) ) );
				inBin[static_cast<size_t>( b )].push_back( p[2] );
				++n;
			} );
			if ( n < 10 ) return Piece::Unseen;
			std::vector<double> d, y;
			int left = 0, right = 0;
			for ( int b = 0; b < bins; ++b )
			{
				if ( inBin[static_cast<size_t>( b )].size() < 2 ) continue;
				const double centre = -half + ( b + 0.5 ) * bin;
				d.push_back( centre );
				y.push_back( percentile( inBin[static_cast<size_t>( b )], 0.9 ) );
				if ( centre < 0.0 && centre > -1.6 * u ) ++left;
				if ( centre > 0.0 && centre < 1.6 * u ) ++right;
			}
			if ( left < 3 || right < 3 ) return Piece::Unseen;
			std::vector<std::array<double, 4>> A( d.size() );
			double c[4];
			for ( size_t r = 0; r < d.size(); ++r ) A[r] = { 1.0, d[r], 0.0, 0.0 };
			const double one = fit( A, y, 2, c );
			const double floor = 0.03 * u * 0.03 * u * d.size();
			double bestScore = -1.0, bestX0 = 0.0, bestH = 0.0;
			for ( int s = -14; s <= 14; ++s )
			{
				const double x0 = 0.1 * s * u;
				int nl = 0, nr = 0;
				for ( double v : d ) ( v < x0 ? nl : nr ) += 1;
				if ( nl < 3 || nr < 3 ) continue;
				// a crease: z = a + bl min(d - x0, 0) + br max(d - x0, 0)
				for ( size_t r = 0; r < d.size(); ++r ) A[r] = { 1.0, std::min( d[r] - x0, 0.0 ), std::max( d[r] - x0, 0.0 ), 0.0 };
				const double r1 = fit( A, y, 3, c );
				if ( r1 < std::numeric_limits<double>::max() && std::fabs( c[2] - c[1] ) >= 0.15 && one >= 2.0 * ( r1 + floor ) )
				{
					const double score = one / ( r1 + floor );
					if ( score > bestScore ) { bestScore = score; bestX0 = x0; bestH = c[0]; }
				}
				// a step: two lines apart at x0
				for ( size_t r = 0; r < d.size(); ++r )
				{
					const bool L = d[r] < x0;
					A[r] = { L ? 1.0 : 0.0, L ? d[r] - x0 : 0.0, L ? 0.0 : 1.0, L ? 0.0 : d[r] - x0 };
				}
				const double r2 = fit( A, y, 4, c );
				if ( r2 < std::numeric_limits<double>::max() && std::fabs( c[2] - c[0] ) >= 0.3 * u && one >= 2.0 * ( r2 + floor ) )
				{
					const double score = one / ( r2 + floor );
					if ( score > bestScore ) { bestScore = score; bestX0 = x0; bestH = std::max( c[0], c[2] ); }
				}
			}
			if ( bestScore < 0.0 ) return Piece::Unsupported;
			// (a crease or step far over or under the line is not the line's: unsupported here - "roof_lines_height", 30 Nov 2026)
			if ( heightOffMax > 0.0 && std::fabs( bestH - zl ) > heightOffMax * u ) return Piece::Unsupported;
			return std::fabs( bestX0 ) <= 0.4 * u + 1e-9 && std::fabs( bestH - zl ) <= 0.6 * u ? Piece::Supported : Piece::OffCrease;
		}
	}

	Result Check( const Points& points, const std::vector<P3>& line, double heightOffMax )
	{
		Result r;
		const double u = points.unit();
		for ( size_t s = 0; s + 1 < line.size(); ++s )
		{
			const P3& p = line[s];
			const P3& q = line[s + 1];
			const double L = std::hypot( q[0] - p[0], q[1] - p[1] );
			if ( L < 0.3 * u ) continue;
			const double tx = ( q[0] - p[0] ) / L, ty = ( q[1] - p[1] ) / L;
			const int k = std::max( 1, static_cast<int>( std::lround( L / ( 0.5 * u ) ) ) );
			for ( int i = 0; i < k; ++i )
			{
				const double t = ( i + 0.5 ) / k;
				const Piece v = look( points, p[0] + ( q[0] - p[0] ) * t, p[1] + ( q[1] - p[1] ) * t, tx, ty, p[2] + ( q[2] - p[2] ) * t, heightOffMax );
				( v == Piece::Supported ? r.supported : v == Piece::OffCrease ? r.offCrease : v == Piece::Unsupported ? r.unsupported : r.unseen ) += L / k / u;
			}
		}
		const double seen = r.supported + r.offCrease + r.unsupported;
		r.verdict = seen < 1.5                                   ? Verdict::Unseen
		            : r.supported >= 0.5 * seen                  ? Verdict::Real
		            : r.supported + r.offCrease >= 0.5 * seen    ? Verdict::NeedsReview
		                                                         : Verdict::NotInScan;
		return r;
	}

	std::vector<P3> Moved( const std::vector<P3>& line, double by )
	{
		std::vector<P3> out = line;
		if ( line.size() < 2 ) return out;
		const double dx = line.back()[0] - line.front()[0], dy = line.back()[1] - line.front()[1], L = std::hypot( dx, dy );
		if ( L <= 0.0 ) return out;
		for ( P3& p : out ) { p[0] += -dy / L * by; p[1] += dx / L * by; }
		return out;
	}

	bool Along( const std::vector<P3>& line, const std::vector<std::vector<P3>>& others, double tol )
	{
		if ( line.size() < 2 ) return false;
		const double dx = line.back()[0] - line.front()[0], dy = line.back()[1] - line.front()[1], L = std::hypot( dx, dy );
		if ( L <= 0.0 ) return false;
		const double mx = 0.5 * ( line.front()[0] + line.back()[0] ), my = 0.5 * ( line.front()[1] + line.back()[1] );
		for ( const std::vector<P3>& o : others )
			for ( size_t s = 0; s + 1 < o.size(); ++s )
			{
				const double ex = o[s + 1][0] - o[s][0], ey = o[s + 1][1] - o[s][1], E = std::hypot( ex, ey );
				if ( E <= 0.0 || std::fabs( dx * ex + dy * ey ) / ( L * E ) < std::cos( 15.0 * 3.14159265358979323846 / 180.0 ) ) continue;
				const double t = std::max( 0.0, std::min( 1.0, ( ( mx - o[s][0] ) * ex + ( my - o[s][1] ) * ey ) / ( E * E ) ) );
				if ( std::hypot( mx - ( o[s][0] + ex * t ), my - ( o[s][1] + ey * t ) ) <= tol ) return true;
			}
		return false;
	}
}
