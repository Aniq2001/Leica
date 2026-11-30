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

	Result Fit( const std::vector<P3>& model, const std::vector<P3>& scan, double unit, const Options& options )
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

		// ---- 5. how well it fits ----
		std::vector<P3> moved;
		moved.reserve( model.size() );
		for ( const P3& p : model ) moved.push_back( move( p, s, th, t ) );
		{
			const Hash3 near( target.empty() ? scan : target, 0.5 * u );
			size_t      close = 0, n = 0;
			const size_t step = std::max<size_t>( 1, moved.size() / 100000 );
			for ( size_t i = 0; i < moved.size(); i += step, ++n ) close += near.nearest( moved[i] ) >= 0.0 ? 1 : 0;
			r.within05 = n ? static_cast<double>( close ) / static_cast<double>( n ) : 0.0;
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
			r.scanPoints  = n;
			r.scanCovered = n ? static_cast<double>( close ) / static_cast<double>( n ) : 0.0;
		}
		{
			std::vector<P2> all;
			const size_t    step = std::max<size_t>( 1, model.size() / 100000 );
			for ( size_t i = 0; i < moved.size(); i += step ) all.push_back( { moved[i][0], moved[i][1] } );
			r.footprintFit = overlap( modelCells( all, 1.0, 0.0, 0.0, 0.0, fine ), fine, 0, 0 );
		}
		r.rms         = rms;
		r.scale       = s / u;
		double deg    = std::fmod( th * 180.0 / kPi, 360.0 );
		if ( deg > 180.0 ) deg -= 360.0;
		if ( deg <= -180.0 ) deg += 360.0;
		r.turnDeg     = deg;
		r.modelHeight = s * ( zm1 - zm0 ) / u;
		const double c = std::cos( th ) * s, sn = std::sin( th ) * s;
		const double m[12] = { c, -sn, 0.0, t[0], sn, c, 0.0, t[1], 0.0, 0.0, s, t[2] };
		std::copy( m, m + 12, r.m );
		r.ok = true;
		return r;
	}
}
