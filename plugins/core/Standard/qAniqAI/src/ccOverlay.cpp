//##########################################################################
//#                                                                        #
//#                 LEICA CLOUD MAPPER PLUGIN: qAniqAI                     #
//#                                                                        #
//##########################################################################

#include "ccOverlay.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <memory>
#include <unordered_map>

namespace Overlay
{
	namespace
	{
		constexpr double kPi  = 3.14159265358979323846;
		constexpr float  kInf = std::numeric_limits<float>::infinity();

		using P2 = std::array<double, 2>;

		struct Pca2
		{
			double cx = 0.0, cy = 0.0, angle = 0.0;
		};

		Pca2 pcaOf( const std::vector<P2>& p )
		{
			Pca2 r;
			if ( p.empty() ) return r;
			for ( const P2& q : p )
			{
				r.cx += q[0];
				r.cy += q[1];
			}
			r.cx /= static_cast<double>( p.size() );
			r.cy /= static_cast<double>( p.size() );
			double sxx = 0.0, syy = 0.0, sxy = 0.0;
			for ( const P2& q : p )
			{
				const double dx = q[0] - r.cx, dy = q[1] - r.cy;
				sxx += dx * dx;
				syy += dy * dy;
				sxy += dx * dy;
			}
			r.angle = 0.5 * std::atan2( 2.0 * sxy, sxx - syy );
			return r;
		}

		double percentile( std::vector<double> v, double q )
		{
			if ( v.empty() ) return 0.0;
			const size_t k = std::min( v.size() - 1, static_cast<size_t>( q * static_cast<double>( v.size() - 1 ) + 0.5 ) );
			std::nth_element( v.begin(), v.begin() + static_cast<std::ptrdiff_t>( k ), v.end() );
			return v[k];
		}

		//! points in 3D cells of 'cell': the nearest one within 'cell' of a place
		class Hash3
		{
		public:
			Hash3( const std::vector<P3>& pts, double cell )
			    : m_pts( pts )
			    , m_cell( cell )
			{
				m_map.reserve( pts.size() / 4 + 16 );
				for ( uint32_t i = 0; i < pts.size(); ++i ) m_map[keyOf( pts[i] )].push_back( i );
			}
			//! the squared distance to the nearest point within the cell size (-1: none), its index in 'index'
			double nearest( const P3& q, uint32_t* index = nullptr ) const
			{
				const int64_t ix = cellOf( q[0] ), iy = cellOf( q[1] ), iz = cellOf( q[2] );
				double        best  = m_cell * m_cell;
				bool          found = false;
				for ( int64_t dx = -1; dx <= 1; ++dx )
					for ( int64_t dy = -1; dy <= 1; ++dy )
						for ( int64_t dz = -1; dz <= 1; ++dz )
						{
							const auto it = m_map.find( key( ix + dx, iy + dy, iz + dz ) );
							if ( it == m_map.end() ) continue;
							for ( uint32_t j : it->second )
							{
								const P3&    p  = m_pts[j];
								const double d2 = ( p[0] - q[0] ) * ( p[0] - q[0] ) + ( p[1] - q[1] ) * ( p[1] - q[1] ) + ( p[2] - q[2] ) * ( p[2] - q[2] );
								if ( d2 < best )
								{
									best  = d2;
									found = true;
									if ( index ) *index = j;
								}
							}
						}
				return found ? best : -1.0;
			}

		private:
			int64_t         cellOf( double v ) const { return static_cast<int64_t>( std::floor( v / m_cell ) ); }
			static uint64_t key( int64_t x, int64_t y, int64_t z )
			{
				return ( ( static_cast<uint64_t>( x ) & 0x1FFFFFull ) << 42 ) | ( ( static_cast<uint64_t>( y ) & 0x1FFFFFull ) << 21 )
				       | ( static_cast<uint64_t>( z ) & 0x1FFFFFull );
			}
			uint64_t keyOf( const P3& p ) const { return key( cellOf( p[0] ), cellOf( p[1] ), cellOf( p[2] ) ); }

			const std::vector<P3>&                          m_pts;
			double                                          m_cell;
			std::unordered_map<uint64_t, std::vector<uint32_t>> m_map;
		};

		//! the size, turn round Z and move that bring a onto b (least squares)
		void similarityZ( const std::vector<P3>& a, const std::vector<P3>& b, bool resize, double& s, double& th, P3& t )
		{
			const double n  = static_cast<double>( a.size() );
			P3           ma = { 0, 0, 0 }, mb = { 0, 0, 0 };
			for ( size_t i = 0; i < a.size(); ++i )
				for ( int k = 0; k < 3; ++k )
				{
					ma[k] += a[i][k] / n;
					mb[k] += b[i][k] / n;
				}
			double sxx = 0.0, sxy = 0.0, aa = 0.0;
			for ( size_t i = 0; i < a.size(); ++i )
			{
				const double ax = a[i][0] - ma[0], ay = a[i][1] - ma[1], az = a[i][2] - ma[2];
				const double bx = b[i][0] - mb[0], by = b[i][1] - mb[1];
				sxx += ax * bx + ay * by;
				sxy += ax * by - ay * bx;
				aa += ax * ax + ay * ay + az * az;
			}
			th             = std::atan2( sxy, sxx );
			const double c = std::cos( th ), sn = std::sin( th );
			double       ab = 0.0;
			for ( size_t i = 0; i < a.size(); ++i )
			{
				const double ax = a[i][0] - ma[0], ay = a[i][1] - ma[1], az = a[i][2] - ma[2];
				const double bx = b[i][0] - mb[0], by = b[i][1] - mb[1], bz = b[i][2] - mb[2];
				ab += ( c * ax - sn * ay ) * bx + ( sn * ax + c * ay ) * by + az * bz;
			}
			s    = resize && aa > 0.0 ? ab / aa : 1.0;
			t[0] = mb[0] - s * ( c * ma[0] - sn * ma[1] );
			t[1] = mb[1] - s * ( sn * ma[0] + c * ma[1] );
			t[2] = mb[2] - s * ma[2];
		}

		//! a footprint on a grid: which cells are taken
		struct Mask
		{
			double               ox = 0.0, oy = 0.0, cell = 1.0;
			int                  nx = 0, ny = 0;
			std::vector<uint8_t> on;
			size_t               count = 0;
			bool                 at( int64_t x, int64_t y ) const { return x >= 0 && y >= 0 && x < nx && y < ny && on[static_cast<size_t>( y * nx + x )]; }
		};

		//! the cells the model's points take when made s times bigger, turned th and centred on (cx, cy) - each once
		std::vector<std::array<int64_t, 2>> modelCells( const std::vector<P2>& pts, double s, double th, double cx, double cy, const Mask& m )
		{
			const double                        c = std::cos( th ) * s, sn = std::sin( th ) * s;
			std::vector<std::array<int64_t, 2>> cells;
			cells.reserve( pts.size() );
			for ( const P2& p : pts )
			{
				const double x = c * p[0] - sn * p[1] + cx, y = sn * p[0] + c * p[1] + cy;
				cells.push_back( { static_cast<int64_t>( std::floor( ( x - m.ox ) / m.cell ) ), static_cast<int64_t>( std::floor( ( y - m.oy ) / m.cell ) ) } );
			}
			std::sort( cells.begin(), cells.end() );
			cells.erase( std::unique( cells.begin(), cells.end() ), cells.end() );
			return cells;
		}

		//! the footprints' overlap (shared / either) with the model's cells moved by (sx, sy) cells
		double overlap( const std::vector<std::array<int64_t, 2>>& cells, const Mask& m, int64_t sx, int64_t sy )
		{
			size_t shared = 0;
			for ( const auto& c : cells ) shared += m.at( c[0] + sx, c[1] + sy ) ? 1 : 0;
			const double either = static_cast<double>( cells.size() + m.count - shared );
			return either > 0.0 ? static_cast<double>( shared ) / either : 0.0;
		}
	}

	static Result FitUpright( const std::vector<P3>& model, const std::vector<P3>& scan, double unit, const Options& options )
	{
		Result r;
		if ( model.size() < 50 )
		{
			r.why = "the model has too few points";
			return r;
		}
		if ( scan.size() < 500 )
		{
			r.why = "the scan has too few points";
			return r;
		}
		const double u = unit > 0.0 ? unit : 1.0;

		// ---- 1. the scan's building: what stands 2 m or more over the ground, the biggest patch of it ----
		double bx0 = std::numeric_limits<double>::max(), by0 = bx0, bx1 = -bx0, by1 = -bx0;
		for ( const P3& p : scan )
		{
			bx0 = std::min( bx0, p[0] );
			by0 = std::min( by0, p[1] );
			bx1 = std::max( bx1, p[0] );
			by1 = std::max( by1, p[1] );
		}
		double cell = 0.5 * u;
		while ( ( ( bx1 - bx0 ) / cell + 1.0 ) * ( ( by1 - by0 ) / cell + 1.0 ) > 6.0e6 ) cell *= 1.25;
		const int          nx = static_cast<int>( ( bx1 - bx0 ) / cell ) + 1, ny = static_cast<int>( ( by1 - by0 ) / cell ) + 1;
		std::vector<float> zmax( static_cast<size_t>( nx ) * ny, -kInf );
		auto               fineOf = [&]( double x, double y ) {
            const int ix = std::min( nx - 1, std::max( 0, static_cast<int>( ( x - bx0 ) / cell ) ) );
            const int iy = std::min( ny - 1, std::max( 0, static_cast<int>( ( y - by0 ) / cell ) ) );
            return static_cast<size_t>( iy ) * nx + ix;
		};
		const double       gcell = std::max( 2.0 * u, cell );
		const int          gx = static_cast<int>( ( bx1 - bx0 ) / gcell ) + 1, gy = static_cast<int>( ( by1 - by0 ) / gcell ) + 1;
		std::vector<float> ground( static_cast<size_t>( gx ) * gy, kInf );
		auto               groundOf = [&]( double x, double y ) {
            const int ix = std::min( gx - 1, std::max( 0, static_cast<int>( ( x - bx0 ) / gcell ) ) );
            const int iy = std::min( gy - 1, std::max( 0, static_cast<int>( ( y - by0 ) / gcell ) ) );
            return static_cast<size_t>( iy ) * gx + ix;
		};
		for ( const P3& p : scan )
		{
			float& top = zmax[fineOf( p[0], p[1] )];
			top        = std::max( top, static_cast<float>( p[2] ) );
			float& low = ground[groundOf( p[0], p[1] )];
			low        = std::min( low, static_cast<float>( p[2] ) );
		}
		// the ground: the lowest points opened over 20 m (taken under a building up to 40 m wide)
		{
			const int rad  = std::max( 1, static_cast<int>( std::lround( 20.0 * u / gcell ) ) );
			auto      pass = [&]( bool takeMin, bool alongX ) {
                std::vector<float> out( ground.size() );
                for ( int y = 0; y < gy; ++y )
                    for ( int x = 0; x < gx; ++x )
                    {
                        float best = takeMin ? kInf : -kInf;
                        for ( int k = -rad; k <= rad; ++k )
                        {
                            const int xx = alongX ? x + k : x, yy = alongX ? y : y + k;
                            if ( xx < 0 || yy < 0 || xx >= gx || yy >= gy ) continue;
                            const float v = ground[static_cast<size_t>( yy ) * gx + xx];
                            if ( !std::isfinite( v ) ) continue;
                            best = takeMin ? std::min( best, v ) : std::max( best, v );
                        }
                        out[static_cast<size_t>( y ) * gx + x] = best;
                    }
                ground.swap( out );
			};
			std::vector<double> lows;
			for ( float v : ground )
				if ( std::isfinite( v ) ) lows.push_back( v );
			const float fallback = static_cast<float>( percentile( lows, 0.05 ) );
			pass( true, true );
			pass( true, false );
			pass( false, true );
			pass( false, false );
			for ( float& v : ground )
				if ( !std::isfinite( v ) ) v = fallback;
		}
		const double         minH = std::max( 0.5, options.minHeight ) * u;
		std::vector<uint8_t> raised( zmax.size(), 0 );
		for ( int y = 0; y < ny; ++y )
			for ( int x = 0; x < nx; ++x )
			{
				const size_t i = static_cast<size_t>( y ) * nx + x;
				if ( !std::isfinite( zmax[i] ) ) continue;
				raised[i] = zmax[i] - ground[groundOf( bx0 + ( x + 0.5 ) * cell, by0 + ( y + 0.5 ) * cell )] >= minH ? 1 : 0;
			}
		// the biggest patch (8 neighbours)
		std::vector<int>    label( raised.size(), -1 );
		std::vector<size_t> best, patch, stack;
		for ( size_t start = 0; start < raised.size(); ++start )
		{
			if ( !raised[start] || label[start] >= 0 ) continue;
			patch.clear();
			stack.assign( 1, start );
			label[start] = 1;
			while ( !stack.empty() )
			{
				const size_t i = stack.back();
				stack.pop_back();
				patch.push_back( i );
				const int x = static_cast<int>( i % nx ), y = static_cast<int>( i / nx );
				for ( int dy = -1; dy <= 1; ++dy )
					for ( int dx = -1; dx <= 1; ++dx )
					{
						const int xx = x + dx, yy = y + dy;
						if ( xx < 0 || yy < 0 || xx >= nx || yy >= ny ) continue;
						const size_t j = static_cast<size_t>( yy ) * nx + xx;
						if ( raised[j] && label[j] < 0 )
						{
							label[j] = 1;
							stack.push_back( j );
						}
					}
			}
			if ( patch.size() > best.size() ) best.swap( patch );
		}
		if ( best.size() * cell * cell < 20.0 * u * u )
		{
			r.why = "no building stands out of the ground in the scan (nothing 2 m or more high over 20 m2 or more)";
			return r;
		}
		Mask fine;
		fine.ox = bx0, fine.oy = by0, fine.cell = cell, fine.nx = nx, fine.ny = ny;
		fine.on.assign( raised.size(), 0 );
		std::vector<P2>     centres;
		std::vector<double> heights;
		double              ex0 = std::numeric_limits<double>::max(), ey0 = ex0, ex1 = -ex0, ey1 = -ex0;
		for ( size_t i : best )
		{
			fine.on[i] = 1;
			const double x = bx0 + ( static_cast<double>( i % nx ) + 0.5 ) * cell, y = by0 + ( static_cast<double>( i / nx ) + 0.5 ) * cell;
			centres.push_back( { x, y } );
			heights.push_back( zmax[i] - ground[groundOf( x, y )] );
			ex0 = std::min( ex0, x ), ey0 = std::min( ey0, y ), ex1 = std::max( ex1, x ), ey1 = std::max( ey1, y );
		}
		fine.count          = best.size();
		const Pca2   refPca = pcaOf( centres );
		const double refArea = static_cast<double>( best.size() ) * cell * cell;
		r.buildingArea      = refArea / ( u * u );
		r.scanHeight        = percentile( heights, 0.95 ) / u;

		// ---- 2. the model's footprint, its size and turn tried against the building's ----
		std::vector<P2>     plan;
		std::vector<double> zs;
		plan.reserve( model.size() );
		zs.reserve( model.size() );
		double mx0 = std::numeric_limits<double>::max(), my0 = mx0, mx1 = -mx0, my1 = -mx0;
		for ( const P3& p : model )
		{
			plan.push_back( { p[0], p[1] } );
			zs.push_back( p[2] );
			mx0 = std::min( mx0, p[0] ), my0 = std::min( my0, p[1] ), mx1 = std::max( mx1, p[0] ), my1 = std::max( my1, p[1] );
		}
		const Pca2   modPca = pcaOf( plan );
		const double zm0 = percentile( zs, 0.005 ), zm1 = percentile( zs, 0.995 );
		double       modArea = 0.0;
		{
			Mask m;
			m.cell = std::sqrt( std::max( 1e-12, ( mx1 - mx0 ) * ( my1 - my0 ) ) ) / 150.0;
			m.ox = mx0, m.oy = my0;
			modArea = static_cast<double>( modelCells( plan, 1.0, 0.0, 0.0, 0.0, m ).size() ) * m.cell * m.cell;
		}
		if ( modArea <= 0.0 )
		{
			r.why = "the model is flat or empty seen from above";
			return r;
		}
		// the points round the model's centre (plan), at most 20,000 of them for the search
		std::vector<P2> few;
		{
			const size_t step = std::max<size_t>( 1, plan.size() / 20000 );
			for ( size_t i = 0; i < plan.size(); i += step ) few.push_back( { plan[i][0] - modPca.cx, plan[i][1] - modPca.cy } );
		}
		const double s0 = options.resize ? std::sqrt( refArea / modArea ) : u;
		double       bestS = s0, bestTh = 0.0, bestFit = -1.0;
		int64_t      bestSx = 0, bestSy = 0;
		// coarse: a 1 m grid
		Mask coarse;
		coarse.cell = std::max( 1.0 * u, cell );
		coarse.ox = bx0, coarse.oy = by0;
		coarse.nx = static_cast<int>( ( bx1 - bx0 ) / coarse.cell ) + 1, coarse.ny = static_cast<int>( ( by1 - by0 ) / coarse.cell ) + 1;
		coarse.on.assign( static_cast<size_t>( coarse.nx ) * coarse.ny, 0 );
		for ( const P2& c : centres )
		{
			uint8_t& on = coarse.on[static_cast<size_t>( ( c[1] - by0 ) / coarse.cell ) * coarse.nx + static_cast<size_t>( ( c[0] - bx0 ) / coarse.cell )];
			if ( !on ) ++coarse.count;
			on = 1;
		}
		{
			const int64_t reach = static_cast<int64_t>( std::ceil( 6.0 * u / coarse.cell ) );
			for ( int f = options.resize ? -4 : 0; f <= ( options.resize ? 4 : 0 ); ++f )
				for ( int k = 0; k < 4; ++k )
					for ( int d = -2; d <= 2; ++d )
					{
						const double s  = s0 * ( 1.0 + 0.05 * f );
						const double th = refPca.angle - modPca.angle + k * kPi / 2.0 + d * 4.0 * kPi / 180.0;
						const auto   cells = modelCells( few, s, th, refPca.cx, refPca.cy, coarse );
						for ( int64_t sy = -reach; sy <= reach; ++sy )
							for ( int64_t sx = -reach; sx <= reach; ++sx )
							{
								const double fit = overlap( cells, coarse, sx, sy );
								if ( fit > bestFit ) bestFit = fit, bestS = s, bestTh = th, bestSx = sx, bestSy = sy;
							}
					}
		}
		// fine: the 0.5 m grid round the best one
		double cx = refPca.cx + static_cast<double>( bestSx ) * coarse.cell, cy = refPca.cy + static_cast<double>( bestSy ) * coarse.cell;
		{
			const double s1 = bestS, th1 = bestTh, cx1 = cx, cy1 = cy;
			bestFit           = -1.0;
			const int64_t reach = static_cast<int64_t>( std::ceil( 1.0 * u / cell ) );
			for ( int f = options.resize ? -3 : 0; f <= ( options.resize ? 3 : 0 ); ++f )
				for ( int d = -3; d <= 3; ++d )
				{
					const double s     = s1 * ( 1.0 + 0.0125 * f );
					const double th    = th1 + d * 0.5 * kPi / 180.0;
					const auto   cells = modelCells( few, s, th, cx1, cy1, fine );
					for ( int64_t sy = -reach; sy <= reach; ++sy )
						for ( int64_t sx = -reach; sx <= reach; ++sx )
						{
							const double fit = overlap( cells, fine, sx, sy );
							if ( fit > bestFit )
							{
								bestFit = fit, bestS = s, bestTh = th;
								cx = cx1 + static_cast<double>( sx ) * cell, cy = cy1 + static_cast<double>( sy ) * cell;
							}
						}
				}
		}

		// ---- 3. its base on the ground under it ----
		double tz = 0.0;
		{
			std::vector<double> under;
			const double        c = std::cos( bestTh ) * bestS, sn = std::sin( bestTh ) * bestS;
			for ( const P2& p : few ) under.push_back( ground[groundOf( c * p[0] - sn * p[1] + cx, sn * p[0] + c * p[1] + cy )] );
			tz = percentile( under, 0.5 ) - bestS * zm0;
		}
		// the whole move so far: p' = s R (p - centre) + (cx, cy, tz)
		double s = bestS, th = bestTh;
		P3     t = { cx - s * ( std::cos( th ) * modPca.cx - std::sin( th ) * modPca.cy ), cy - s * ( std::sin( th ) * modPca.cx + std::cos( th ) * modPca.cy ), tz };
		auto   move = [&]( const P3& p, double ss, double tt, const P3& mv ) -> P3 {
            const double c = std::cos( tt ) * ss, sn = std::sin( tt ) * ss;
            return { c * p[0] - sn * p[1] + mv[0], sn * p[0] + c * p[1] + mv[1], ss * p[2] + mv[2] };
		};

		// ---- 4. the 3D fit ----
		// the scan round the building (3 m more each side), from 1 m under the ground up, one point per 15 cm
		std::vector<P3> target;
		{
			const double                       margin = 3.0 * u, vox = 0.15 * u;
			std::unordered_map<uint64_t, char> taken;
			for ( const P3& p : scan )
			{
				if ( p[0] < ex0 - margin || p[0] > ex1 + margin || p[1] < ey0 - margin || p[1] > ey1 + margin ) continue;
				if ( p[2] < ground[groundOf( p[0], p[1] )] - 1.0 * u ) continue;
				const uint64_t k = ( ( static_cast<uint64_t>( static_cast<int64_t>( std::floor( p[0] / vox ) ) ) & 0x1FFFFFull ) << 42 )
				                   | ( ( static_cast<uint64_t>( static_cast<int64_t>( std::floor( p[1] / vox ) ) ) & 0x1FFFFFull ) << 21 )
				                   | ( static_cast<uint64_t>( static_cast<int64_t>( std::floor( p[2] / vox ) ) ) & 0x1FFFFFull );
				if ( taken.emplace( k, 1 ).second ) target.push_back( p );
			}
		}
		std::vector<P3> source;
		{
			const size_t step = std::max<size_t>( 1, model.size() / 30000 );
			for ( size_t i = 0; i < model.size(); i += step ) source.push_back( model[i] );
		}
		const double s1 = s, th1 = th;
		double       rms = 0.0;
		if ( target.size() >= 200 )
		{
			double                 radius = 0.0;
			std::unique_ptr<Hash3> hash;
			std::vector<P3>        a, b;
			std::vector<std::pair<double, size_t>> d;
			for ( int it = 0; it < 30; ++it )
			{
				const double want = ( it < 5 ? 2.0 : it < 12 ? 1.0 : 0.5 ) * u;
				if ( want != radius )
				{
					radius = want;
					hash.reset( new Hash3( target, radius ) );
				}
				a.clear(), b.clear(), d.clear();
				for ( const P3& p : source )
				{
					const P3 q = move( p, s, th, t );
					uint32_t j = 0;
					const double d2 = hash->nearest( q, &j );
					if ( d2 < 0.0 ) continue;
					d.push_back( { d2, a.size() } );
					a.push_back( q );
					b.push_back( target[j] );
				}
				if ( d.size() < 100 ) break;
				std::sort( d.begin(), d.end() );
				const size_t    keep = d.size() * 7 / 10;
				std::vector<P3> ka, kb;
				double          sum = 0.0;
				for ( size_t k = 0; k < keep; ++k )
				{
					ka.push_back( a[d[k].second] );
					kb.push_back( b[d[k].second] );
					sum += d[k].first;
				}
				rms = std::sqrt( sum / static_cast<double>( keep ) ) / u;
				double ds = 1.0, dth = 0.0;
				P3     dt = { 0, 0, 0 };
				similarityZ( ka, kb, options.resize, ds, dth, dt );
				const double ns = s * ds, nth = th + dth;
				if ( ns < s1 * 0.85 || ns > s1 * 1.15 || std::fabs( nth - th1 ) > 15.0 * kPi / 180.0 ) break; // no wild jumps
				// the step after the move so far: q' = ds R(dth) q + dt
				const P3 nt = move( t, ds, dth, dt );
				s = ns, th = nth, t = nt;
				r.iterations = it + 1;
				if ( std::fabs( dth ) < 1e-5 && std::fabs( ds - 1.0 ) < 1e-6 && std::fabs( dt[0] ) + std::fabs( dt[1] ) + std::fabs( dt[2] ) < 1e-3 * u ) break;
			}
		}

		// ---- 5. stretched (Aniq, 30 Nov 2026: the overlap fit - his St Peter GLB, made by Leica City Builder, is not built to the
		// church's proportions: one size for all left the footprints overlapping 77 %): the model's length, width (along its own
		// long side) and height each sized on their own, 0.75 to 1.33 times the size found so far. First the footprint (every
		// length and width 0.8-1.25 times, 2 degrees either side, 1.5 m round), then the 3D fit with the three sizes free. Kept
		// only when it fits better than one size for all ----
		// a pose: q = R(turn) D a + move, a = the model point in its own frame (round its centre, its long side along x)
		struct Pose
		{
			double turn = 0.0;
			double d[3] = { 1.0, 1.0, 1.0 };
			P3     mv   = { 0.0, 0.0, 0.0 };
		};
		const double ca = std::cos( -modPca.angle ), sa = std::sin( -modPca.angle );
		auto ownFrame = [&]( const P3& p ) -> P3 {
			const double x = p[0] - modPca.cx, y = p[1] - modPca.cy;
			return { ca * x - sa * y, sa * x + ca * y, p[2] };
		};
		auto place = [&]( const Pose& q, const P3& a ) -> P3 {
			const double x = q.d[0] * a[0], y = q.d[1] * a[1], c = std::cos( q.turn ), sn = std::sin( q.turn );
			return { c * x - sn * y + q.mv[0], sn * x + c * y + q.mv[1], q.d[2] * a[2] + q.mv[2] };
		};
		Pose one;
		one.turn = th + modPca.angle;
		one.d[0] = one.d[1] = one.d[2] = s;
		one.mv   = { t[0] + s * ( std::cos( th ) * modPca.cx - std::sin( th ) * modPca.cy ), t[1] + s * ( std::sin( th ) * modPca.cx + std::cos( th ) * modPca.cy ), t[2] };
		std::vector<P3> own;
		own.reserve( model.size() );
		for ( const P3& p : model ) own.push_back( ownFrame( p ) );

		// how well a pose fits: the footprints' overlap, the model within 0.5 m of the scan, the building's scan points within 0.5 m
		// of the model, and the typical gap (the closest 70 %)
		struct Score
		{
			double footprint = 0.0, within = 0.0, covered = 0.0, rms = 0.0;
			size_t scanPoints = 0;
			double sum() const { return footprint + within + covered; }
		};
		const Hash3 nearScan( target.empty() ? scan : target, 0.5 * u );
		auto score = [&]( const Pose& q ) -> Score {
			Score           sc;
			std::vector<P3> moved;
			moved.reserve( own.size() );
			for ( const P3& a : own ) moved.push_back( place( q, a ) );
			{
				size_t              close = 0, n = 0;
				std::vector<double> gaps;
				const size_t        step = std::max<size_t>( 1, moved.size() / 100000 );
				for ( size_t i = 0; i < moved.size(); i += step, ++n )
				{
					const double d2 = nearScan.nearest( moved[i] );
					if ( d2 >= 0.0 )
					{
						++close;
						gaps.push_back( std::sqrt( d2 ) );
					}
				}
				sc.within = n ? static_cast<double>( close ) / static_cast<double>( n ) : 0.0;
				sc.rms    = percentile( gaps, 0.5 ) / u;
			}
			{
				const Hash3 near( moved, 0.5 * u );
				size_t      close = 0, n = 0;
				for ( const P3& p : target )
				{
					if ( !fine.on[fineOf( p[0], p[1] )] || p[2] < ground[groundOf( p[0], p[1] )] + minH ) continue; // the building's own points
					++n;
					close += near.nearest( p ) >= 0.0 ? 1 : 0;
				}
				sc.scanPoints = n;
				sc.covered    = n ? static_cast<double>( close ) / static_cast<double>( n ) : 0.0;
			}
			{
				std::vector<P2> all;
				const size_t    step = std::max<size_t>( 1, moved.size() / 100000 );
				for ( size_t i = 0; i < moved.size(); i += step ) all.push_back( { moved[i][0], moved[i][1] } );
				sc.footprint = overlap( modelCells( all, 1.0, 0.0, 0.0, 0.0, fine ), fine, 0, 0 );
			}
			return sc;
		};
		const Score oneScore = score( one );
		Pose        bestPose      = one;
		Score       bestScore = oneScore;
		if ( options.resize && options.stretch && target.size() >= 200 )
		{
			Pose q = one;
			// (a) the footprint: length and width on their own
			{
				std::vector<P2> fewOwn;
				const size_t    step = std::max<size_t>( 1, own.size() / 20000 );
				for ( size_t i = 0; i < own.size(); i += step ) fewOwn.push_back( { own[i][0], own[i][1] } );
				auto cellsOf = [&]( double dx, double dy, double turn, double mx, double my ) {
					const double                        c = std::cos( turn ), sn = std::sin( turn );
					std::vector<std::array<int64_t, 2>> cells;
					cells.reserve( fewOwn.size() );
					for ( const P2& a : fewOwn )
					{
						const double x = c * dx * a[0] - sn * dy * a[1] + mx, y = sn * dx * a[0] + c * dy * a[1] + my;
						cells.push_back( { static_cast<int64_t>( std::floor( ( x - fine.ox ) / fine.cell ) ), static_cast<int64_t>( std::floor( ( y - fine.oy ) / fine.cell ) ) } );
					}
					std::sort( cells.begin(), cells.end() );
					cells.erase( std::unique( cells.begin(), cells.end() ), cells.end() );
					return cells;
				};
				double        bestFp = overlap( cellsOf( q.d[0], q.d[1], q.turn, q.mv[0], q.mv[1] ), fine, 0, 0 );
				Pose          fp     = q;
				const int64_t reach  = static_cast<int64_t>( std::ceil( 1.5 * u / cell ) );
				for ( int fx = 0; fx < 10; ++fx )
					for ( int fy = 0; fy < 10; ++fy )
						for ( int dd = -2; dd <= 2; dd += 2 )
						{
							const double dx = one.d[0] * ( 0.8 + 0.05 * fx ), dy = one.d[1] * ( 0.8 + 0.05 * fy ), turn = q.turn + dd * kPi / 180.0;
							const auto   cells = cellsOf( dx, dy, turn, q.mv[0], q.mv[1] );
							for ( int64_t sy = -reach; sy <= reach; ++sy )
								for ( int64_t sx = -reach; sx <= reach; ++sx )
								{
									const double f = overlap( cells, fine, sx, sy );
									if ( f > bestFp + 1e-9 )
									{
										bestFp = f;
										fp     = q;
										fp.d[0] = dx, fp.d[1] = dy, fp.turn = turn;
										fp.mv[0] = q.mv[0] + static_cast<double>( sx ) * cell, fp.mv[1] = q.mv[1] + static_cast<double>( sy ) * cell;
									}
								}
						}
				q = fp;
			}
			// (b) the 3D fit, the three sizes free: turn and move from the pairs, then each size from the pairs in the model's frame
			{
				std::vector<P3> src;
				const size_t    step = std::max<size_t>( 1, own.size() / 30000 );
				for ( size_t i = 0; i < own.size(); i += step ) src.push_back( own[i] );
				double                 radius = 0.0;
				std::unique_ptr<Hash3> hash;
				for ( int it = 0; it < 30; ++it )
				{
					const double want = ( it < 8 ? 1.0 : 0.5 ) * u;
					if ( want != radius )
					{
						radius = want;
						hash.reset( new Hash3( target, radius ) );
					}
					std::vector<std::pair<double, size_t>> d;
					std::vector<P3>                        b( src.size() );
					for ( size_t i = 0; i < src.size(); ++i )
					{
						uint32_t     j  = 0;
						const double d2 = hash->nearest( place( q, src[i] ), &j );
						if ( d2 < 0.0 ) continue;
						d.push_back( { d2, i } );
						b[i] = target[j];
					}
					if ( d.size() < 100 ) break;
					std::sort( d.begin(), d.end() );
					const size_t    keep = d.size() * 7 / 10;
					std::vector<P3> sa_, sb;
					for ( size_t k = 0; k < keep; ++k )
					{
						const P3& a = src[d[k].second];
						sa_.push_back( { q.d[0] * a[0], q.d[1] * a[1], q.d[2] * a[2] } );
						sb.push_back( b[d[k].second] );
					}
					// turn and move (sizes held)
					double ds = 1.0, turn = 0.0;
					P3     mv = { 0, 0, 0 };
					similarityZ( sa_, sb, false, ds, turn, mv );
					Pose n = q;
					n.turn = turn;
					n.mv   = mv;
					// each size (turn and move held): the pairs brought back into the model's frame
					{
						const double c = std::cos( -turn ), sn = std::sin( -turn );
						double       ma[3] = { 0, 0, 0 }, mc[3] = { 0, 0, 0 };
						std::vector<std::array<double, 6>> ac;
						for ( size_t k = 0; k < keep; ++k )
						{
							const P3&    a  = src[d[k].second];
							const P3&    bb = b[d[k].second];
							const double x = bb[0] - mv[0], y = bb[1] - mv[1];
							ac.push_back( { a[0], a[1], a[2], c * x - sn * y, sn * x + c * y, bb[2] - mv[2] } );
							for ( int e = 0; e < 3; ++e )
							{
								ma[e] += a[e] / keep;
								mc[e] += ac.back()[3 + e] / keep;
							}
						}
						for ( int e = 0; e < 3; ++e )
						{
							double sxy = 0.0, sxx = 0.0;
							for ( const auto& v : ac )
							{
								sxy += ( v[e] - ma[e] ) * ( v[3 + e] - mc[e] );
								sxx += ( v[e] - ma[e] ) * ( v[e] - ma[e] );
							}
							if ( sxx <= 0.0 ) continue;
							n.d[e] = std::max( one.d[e] * 0.75, std::min( one.d[e] * 1.33, sxy / sxx ) );
						}
						// the move for the new sizes: the pairs' middles brought together
						const double cc = std::cos( turn ), ss = std::sin( turn );
						double       mb[3] = { 0, 0, 0 };
						for ( size_t k = 0; k < keep; ++k )
							for ( int e = 0; e < 3; ++e ) mb[e] += b[d[k].second][e] / keep;
						const double x = n.d[0] * ma[0], y = n.d[1] * ma[1];
						n.mv = { mb[0] - ( cc * x - ss * y ), mb[1] - ( ss * x + cc * y ), mb[2] - n.d[2] * ma[2] };
					}
					const bool small = std::fabs( n.turn - q.turn ) < 1e-5 && std::fabs( n.d[0] - q.d[0] ) + std::fabs( n.d[1] - q.d[1] ) + std::fabs( n.d[2] - q.d[2] ) < 1e-6 * u;
					q = n;
					if ( small ) break;
				}
			}
			const Score stretched = score( q );
			if ( stretched.sum() > oneScore.sum() + 0.01 )
			{
				bestPose      = q;
				bestScore = stretched;
				r.stretched = true;
			}
		}

		// ---- 6. the result ----
		r.oneSizeFootprint = oneScore.footprint;
		r.oneSizeWithin    = oneScore.within;
		r.oneSizeCovered   = oneScore.covered;
		r.footprintFit     = bestScore.footprint;
		r.within05         = bestScore.within;
		r.scanCovered      = bestScore.covered;
		r.scanPoints       = bestScore.scanPoints;
		r.rms              = bestScore.rms;
		(void)rms;
		r.sizeLength = bestPose.d[0] / u, r.sizeWidth = bestPose.d[1] / u, r.sizeHeight = bestPose.d[2] / u;
		r.scale      = std::cbrt( bestPose.d[0] * bestPose.d[1] * bestPose.d[2] ) / u;
		double deg   = std::fmod( ( bestPose.turn - modPca.angle ) * 180.0 / kPi, 360.0 );
		if ( deg > 180.0 ) deg -= 360.0;
		if ( deg <= -180.0 ) deg += 360.0;
		r.turnDeg     = deg;
		r.modelHeight = bestPose.d[2] * ( zm1 - zm0 ) / u;
		// the matrix on the model's own coordinates: q = R(turn) D R(-own angle) (p - centre) + move
		{
			const double c = std::cos( bestPose.turn ), sn = std::sin( bestPose.turn );
			// R(turn) D R(-angle): the plan block
			const double a00 = c * bestPose.d[0] * ca - sn * bestPose.d[1] * sa, a01 = -c * bestPose.d[0] * sa - sn * bestPose.d[1] * ca;
			const double a10 = sn * bestPose.d[0] * ca + c * bestPose.d[1] * sa, a11 = -sn * bestPose.d[0] * sa + c * bestPose.d[1] * ca;
			const double tx = bestPose.mv[0] - ( a00 * modPca.cx + a01 * modPca.cy ), ty = bestPose.mv[1] - ( a10 * modPca.cx + a11 * modPca.cy );
			const double m[12] = { a00, a01, 0.0, tx, a10, a11, 0.0, ty, 0.0, 0.0, bestPose.d[2], bestPose.mv[2] };
			std::copy( m, m + 12, r.m );
		}
		// ---- 7. the comparison: each scan point of the building, its distance to the model laid on it (up to 3 m) ----
		{
			std::vector<P3> moved;
			moved.reserve( own.size() );
			for ( const P3& a : own ) moved.push_back( place( bestPose, a ) );
			std::vector<P3> sparse;
			const size_t    step = std::max<size_t>( 1, moved.size() / 60000 );
			for ( size_t i = 0; i < moved.size(); i += step ) sparse.push_back( moved[i] );
			const Hash3 nearFine( moved, 0.3 * u ), nearFar( sparse, 3.0 * u );
			size_t      n03 = 0, n1 = 0, n = 0;
			for ( const P3& p : target )
			{
				if ( !fine.on[fineOf( p[0], p[1] )] || p[2] < ground[groundOf( p[0], p[1] )] + 0.5 * u ) continue; // the building, not the ground round it
				double d2 = nearFine.nearest( p );
				double d  = d2 >= 0.0 ? std::sqrt( d2 ) / u : -1.0;
				if ( d < 0.0 )
				{
					d2 = nearFar.nearest( p );
					d  = d2 >= 0.0 ? std::max( 0.3, std::sqrt( d2 ) / u ) : 3.0;
				}
				r.comparePoints.push_back( p );
				r.compareDist.push_back( static_cast<float>( d ) );
				++n;
				if ( d <= 0.3 ) ++n03;
				else if ( d <= 1.0 ) ++n1;
			}
			if ( n )
			{
				r.compareClose = static_cast<double>( n03 ) / n;
				r.compareNear  = static_cast<double>( n1 ) / n;
				r.compareFar   = 1.0 - r.compareClose - r.compareNear;
			}
		}
		r.ok = true;
		return r;
	}

	Result Fit( const std::vector<P3>& model, const std::vector<P3>& scan, double unit, const Options& options )
	{
		// the model as it is (Z up), and stood up from Y up (glTF, FBX, COLLADA, Blender's OBJ: x, y, z -> x, -z, y) - the one
		// that fits the scan better is kept (30 Nov 2026, Aniq: "i want every model format can be overlap like want to compare")
		const int ways = options.upright ? 2 : 1;
		Result    best;
		double    bestSum = -1.0;
		for ( int way = 0; way < ways; ++way )
		{
			std::vector<P3> turned;
			const std::vector<P3>* use = &model;
			if ( way == 1 )
			{
				turned.reserve( model.size() );
				for ( const P3& p : model ) turned.push_back( { p[0], -p[2], p[1] } );
				use = &turned;
			}
			Result r = FitUpright( *use, scan, unit, options );
			if ( !r.ok )
			{
				if ( bestSum < 0.0 && best.why.empty() ) best.why = r.why;
				continue;
			}
			if ( way == 1 )
			{
				// the matrix on the model as it came: M * U, U = (x, y, z) -> (x, -z, y)
				double m[12];
				std::copy( r.m, r.m + 12, m );
				for ( int row = 0; row < 3; ++row )
				{
					r.m[row * 4 + 0] = m[row * 4 + 0];
					r.m[row * 4 + 1] = m[row * 4 + 2];
					r.m[row * 4 + 2] = -m[row * 4 + 1];
				}
				r.stoodUp = true;
			}
			const double sum = r.footprintFit + r.within05 + r.scanCovered;
			if ( sum > bestSum )
			{
				bestSum = sum;
				best    = std::move( r );
			}
		}
		if ( bestSum < 0.0 ) best.ok = false;
		return best;
	}
}
