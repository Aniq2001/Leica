//##########################################################################
//#                                                                        #
//#                 LEICA CLOUD MAPPER PLUGIN: qAniqAI                     #
//#                                                                        #
//##########################################################################

#include "ccModelTools.h"

#include <algorithm>
#include <atomic>
#include <cfloat>
#include <cstdlib>
#include <cmath>
#include <cstdint>
#include <cstring>
#if defined( _MSC_VER )
#include <execution>
#endif
#include <functional>
#include <limits>
#include <numeric>
#include <queue>
#include <future>
#include <memory>
#include <thread>
#include <unordered_map>
#include <utility>

#ifdef LCM_WITH_POISSON
#include <PoissonReconLib.h>
#endif

namespace
{
	const int64_t kAxisCells = int64_t( 1 ) << 21; //!< cells per axis a key can hold

	//! 3D grid cells packed in 63 bits (21 per axis, about 2 million cells across)
	struct CellKeys
	{
		double x0 = 0, y0 = 0, z0 = 0, cell = 1;
		uint64_t key( double x, double y, double z ) const
		{
			auto c = [&]( double v, double o ) { return static_cast<uint64_t>( std::min<double>( static_cast<double>( kAxisCells - 1 ), std::max( 0.0, std::floor( ( v - o ) / cell ) ) ) ); };
			return ( c( x, x0 ) << 42 ) | ( c( y, y0 ) << 21 ) | c( z, z0 );
		}
		uint64_t key( int64_t ix, int64_t iy, int64_t iz ) const
		{
			return ( static_cast<uint64_t>( ix ) << 42 ) | ( static_cast<uint64_t>( iy ) << 21 ) | static_cast<uint64_t>( iz );
		}
		void index( double x, double y, double z, int64_t& ix, int64_t& iy, int64_t& iz ) const
		{
			ix = static_cast<int64_t>( std::floor( ( x - x0 ) / cell ) );
			iy = static_cast<int64_t>( std::floor( ( y - y0 ) / cell ) );
			iz = static_cast<int64_t>( std::floor( ( z - z0 ) / cell ) );
		}
	};

	//! The lowest x, y and z of the points (a grid's cells start a few cells below them)
	struct Lowest
	{
		double x = std::numeric_limits<double>::max(), y = std::numeric_limits<double>::max(), z = std::numeric_limits<double>::max();
	};

	Lowest lowestOf( const float* xyz, size_t n )
	{
		Lowest low;
		for ( size_t i = 0; i < n; ++i )
		{
			low.x = std::min( low.x, static_cast<double>( xyz[3 * i] ) );
			low.y = std::min( low.y, static_cast<double>( xyz[3 * i + 1] ) );
			low.z = std::min( low.z, static_cast<double>( xyz[3 * i + 2] ) );
		}
		return low;
	}

	CellKeys keysFor( const Lowest& low, double cell )
	{
		CellKeys k;
		k.cell = cell;
		// spare cells below, so a neighbour search never has to go under zero
		k.x0 = low.x - 4 * cell;
		k.y0 = low.y - 4 * cell;
		k.z0 = low.z - 4 * cell;
		return k;
	}

	CellKeys keysFor( const float* xyz, size_t n, double cell )
	{
		return keysFor( lowestOf( xyz, n ), cell );
	}

	//! Runs body( begin, end ) over [0, n) split between threads
	void parallelFor( size_t n, unsigned threads, const std::function<void( size_t, size_t )>& body )
	{
		threads = std::max( 1u, std::min( threads, 64u ) );
		if ( n < 20000 || threads == 1 )
		{
			body( 0, n );
			return;
		}
		std::vector<std::thread> pool;
		const size_t chunk = ( n + threads - 1 ) / threads;
		for ( unsigned t = 0; t < threads; ++t )
		{
			const size_t begin = t * chunk, end = std::min( n, begin + chunk );
			if ( begin < end ) pool.emplace_back( [&body, begin, end]() { body( begin, end ); } );
		}
		for ( std::thread& th : pool ) th.join();
	}

	//! Every core of the PC (for the cell keys and the sorts below, which have no threads setting of their own)
	unsigned allCores()
	{
		return std::max( 1u, std::thread::hardware_concurrency() );
	}

	//! std::sort on every core (16 Nov 2026, "can you improve performance on leica": the 3D model job sorted the whole scan
	//! up to 25 times on one core). MSVC's parallel sort sorts in place as std::sort does: no extra memory. Only for plain
	//! numbers and pairs of them, where two values that compare equal are the same value: their sorted array is the only
	//! one there is, so it comes out the very same whatever the number of cores and however the work is shared out
	template <class It>
	void sortOnAllCores( It first, It last )
	{
#if defined( _MSC_VER )
		std::sort( std::execution::par, first, last );
#else
		std::sort( first, last );
#endif
	}

	//! How many cells of that size hold points. keys: room for the points' keys, kept from one count to the next
	//! (ThinningCell counts up to 20 times)
	size_t countCells( const float* xyz, size_t n, const Lowest& low, double cell, std::vector<uint64_t>& keys )
	{
		const CellKeys k = keysFor( low, cell );
		keys.resize( n );
		const unsigned threads = allCores();
		parallelFor( n, threads, [&]( size_t begin, size_t end )
		{
			for ( size_t i = begin; i < end; ++i ) keys[i] = k.key( xyz[3 * i], xyz[3 * i + 1], xyz[3 * i + 2] );
		} );
		sortOnAllCores( keys.begin(), keys.end() );
		// the distinct keys (what std::unique would leave): the first of each run of equal keys, counted on every core
		std::atomic<size_t> distinct{ 0 };
		parallelFor( n, threads, [&]( size_t begin, size_t end )
		{
			size_t here = 0;
			for ( size_t i = begin; i < end; ++i )
				if ( i == 0 || keys[i] != keys[i - 1] ) ++here;
			distinct += here;
		} );
		return distinct;
	}

	//! Points sorted into grid cells, to answer "which points are near here"
	class PointGrid
	{
	  public:
		PointGrid( const float* xyz, size_t n, double cell ) : m_xyz( xyz )
		{
			m_keys = keysFor( xyz, n, cell );
			std::vector<std::pair<uint64_t, uint32_t>> order( n );
			parallelFor( n, allCores(), [&]( size_t begin, size_t end )
			{
				for ( size_t i = begin; i < end; ++i ) order[i] = { m_keys.key( xyz[3 * i], xyz[3 * i + 1], xyz[3 * i + 2] ), static_cast<uint32_t>( i ) };
			} );
			sortOnAllCores( order.begin(), order.end() ); // (each point's own index in its pair: no two the same)
			m_order.resize( n );
			for ( size_t i = 0; i < n; ++i )
			{
				m_order[i] = order[i].second;
				if ( i == 0 || order[i].first != order[i - 1].first )
				{
					m_cellKey.push_back( order[i].first );
					m_start.push_back( static_cast<uint32_t>( i ) );
				}
			}
			m_start.push_back( static_cast<uint32_t>( n ) );
		}

		//! Calls f( index, squared distance ) for every point within radius of (x, y, z)
		template <class F>
		void forEachWithin( double x, double y, double z, double radius, F&& f ) const
		{
			int64_t ix, iy, iz;
			m_keys.index( x, y, z, ix, iy, iz );
			const int64_t reach = std::max<int64_t>( 1, static_cast<int64_t>( std::ceil( radius / m_keys.cell - 1e-9 ) ) );
			const double r2 = radius * radius;
			for ( int64_t a = ix - reach; a <= ix + reach; ++a )
			{
				if ( a < 0 || a >= kAxisCells ) continue;
				for ( int64_t b = iy - reach; b <= iy + reach; ++b )
				{
					if ( b < 0 || b >= kAxisCells ) continue;
					// the cells along z are consecutive keys: one search for the whole column
					const int64_t c0 = std::max<int64_t>( 0, iz - reach ), c1 = std::min<int64_t>( kAxisCells - 1, iz + reach );
					if ( c1 < c0 ) continue; // entirely below or above the points
					auto it = std::lower_bound( m_cellKey.begin(), m_cellKey.end(), m_keys.key( a, b, c0 ) );
					const uint64_t last = m_keys.key( a, b, c1 );
					for ( ; it != m_cellKey.end() && *it <= last; ++it )
					{
						const size_t cellIndex = static_cast<size_t>( it - m_cellKey.begin() );
						for ( uint32_t j = m_start[cellIndex]; j < m_start[cellIndex + 1]; ++j )
						{
							const uint32_t p = m_order[j];
							const double ex = m_xyz[3 * p] - x, ey = m_xyz[3 * p + 1] - y, ez = m_xyz[3 * p + 2] - z;
							const double d2 = ex * ex + ey * ey + ez * ez;
							if ( d2 <= r2 ) f( p, d2 );
						}
					}
				}
			}
		}

		//! Whether any point is within radius of (x, y, z)
		bool any( double x, double y, double z, double radius ) const
		{
			bool found = false;
			// (the search does not stop early, but the cells are small)
			forEachWithin( x, y, z, radius, [&]( uint32_t, double ) { found = true; } );
			return found;
		}

	  private:
		const float*          m_xyz;
		CellKeys              m_keys;
		std::vector<uint64_t> m_cellKey;
		std::vector<uint32_t> m_start;
		std::vector<uint32_t> m_order;
	};

	//! Eigen decomposition of a symmetric 3x3 matrix (Jacobi rotations); columns of v are the vectors
	void symmetricEigen( double a[3][3], double w[3], double v[3][3] )
	{
		for ( int i = 0; i < 3; ++i )
		{
			for ( int j = 0; j < 3; ++j ) v[i][j] = ( i == j ) ? 1.0 : 0.0;
		}
		for ( int sweep = 0; sweep < 32; ++sweep )
		{
			const double off = a[0][1] * a[0][1] + a[0][2] * a[0][2] + a[1][2] * a[1][2];
			if ( off < 1e-30 ) break;
			for ( int p = 0; p < 2; ++p )
			{
				for ( int q = p + 1; q < 3; ++q )
				{
					if ( std::fabs( a[p][q] ) < 1e-300 ) continue;
					const double theta = ( a[q][q] - a[p][p] ) / ( 2.0 * a[p][q] );
					const double t     = ( theta >= 0 ? 1.0 : -1.0 ) / ( std::fabs( theta ) + std::sqrt( theta * theta + 1.0 ) );
					const double c = 1.0 / std::sqrt( t * t + 1.0 ), s = t * c;
					for ( int k = 0; k < 3; ++k )
					{
						const double akp = a[k][p], akq = a[k][q];
						a[k][p] = c * akp - s * akq;
						a[k][q] = s * akp + c * akq;
					}
					for ( int k = 0; k < 3; ++k )
					{
						const double apk = a[p][k], aqk = a[q][k];
						a[p][k] = c * apk - s * aqk;
						a[q][k] = s * apk + c * aqk;
					}
					for ( int k = 0; k < 3; ++k )
					{
						const double vkp = v[k][p], vkq = v[k][q];
						v[k][p] = c * vkp - s * vkq;
						v[k][q] = s * vkp + c * vkq;
					}
				}
			}
		}
		for ( int i = 0; i < 3; ++i ) w[i] = a[i][i];
	}

	//! Per-vertex normals of a mesh (area-weighted face normals), unit length
	std::vector<float> vertexNormals( const ModelTools::Mesh& mesh )
	{
		std::vector<float> n( mesh.xyz.size(), 0.0f );
		for ( size_t t = 0; t < mesh.triangleCount(); ++t )
		{
			const unsigned* v = &mesh.triangles[3 * t];
			const float* A = &mesh.xyz[3 * v[0]];
			const float* B = &mesh.xyz[3 * v[1]];
			const float* C = &mesh.xyz[3 * v[2]];
			const float e1[3] = { B[0] - A[0], B[1] - A[1], B[2] - A[2] }, e2[3] = { C[0] - A[0], C[1] - A[1], C[2] - A[2] };
			const float f[3] = { e1[1] * e2[2] - e1[2] * e2[1], e1[2] * e2[0] - e1[0] * e2[2], e1[0] * e2[1] - e1[1] * e2[0] };
			for ( int j = 0; j < 3; ++j )
			{
				for ( int d = 0; d < 3; ++d ) n[3 * v[j] + d] += f[d];
			}
		}
		for ( size_t i = 0; i < mesh.vertexCount(); ++i )
		{
			const float len = std::sqrt( n[3 * i] * n[3 * i] + n[3 * i + 1] * n[3 * i + 1] + n[3 * i + 2] * n[3 * i + 2] );
			if ( len > 0.0f )
			{
				for ( int d = 0; d < 3; ++d ) n[3 * i + d] /= len;
			}
		}
		return n;
	}

	//! Keeps the triangles flagged and the vertices they use (renumbered)
	void keepTriangles( ModelTools::Mesh& mesh, const std::vector<unsigned char>& keep )
	{
		std::vector<int64_t> remap( mesh.vertexCount(), -1 );
		ModelTools::Mesh out;
		for ( size_t t = 0; t < mesh.triangleCount(); ++t )
		{
			if ( !keep[t] ) continue;
			for ( int j = 0; j < 3; ++j )
			{
				const unsigned v = mesh.triangles[3 * t + j];
				if ( remap[v] < 0 )
				{
					remap[v] = static_cast<int64_t>( out.vertexCount() );
					out.xyz.insert( out.xyz.end(), mesh.xyz.begin() + 3 * v, mesh.xyz.begin() + 3 * v + 3 );
					if ( !mesh.rgb.empty() ) out.rgb.insert( out.rgb.end(), mesh.rgb.begin() + 3 * v, mesh.rgb.begin() + 3 * v + 3 );
				}
				out.triangles.push_back( static_cast<unsigned>( remap[v] ) );
			}
		}
		mesh = std::move( out );
	}

#ifdef LCM_WITH_POISSON
	//! The points, as PoissonRecon reads them
	class CloudIn : public PoissonReconLib::ICloud<float>
	{
	  public:
		explicit CloudIn( const ModelTools::Points& p ) : m_p( p ) {}
		size_t size() const override { return m_p.size(); }
		bool hasNormals() const override { return !m_p.normal.empty(); }
		bool hasColors() const override { return !m_p.rgb.empty(); }
		void getPoint( size_t i, float* c ) const override { c[0] = m_p.xyz[3 * i]; c[1] = m_p.xyz[3 * i + 1]; c[2] = m_p.xyz[3 * i + 2]; }
		void getNormal( size_t i, float* c ) const override { c[0] = m_p.normal[3 * i]; c[1] = m_p.normal[3 * i + 1]; c[2] = m_p.normal[3 * i + 2]; }
		void getColor( size_t i, float* c ) const override { c[0] = m_p.rgb[3 * i]; c[1] = m_p.rgb[3 * i + 1]; c[2] = m_p.rgb[3 * i + 2]; }

	  private:
		const ModelTools::Points& m_p;
	};

	//! The surface, as PoissonRecon writes it
	class MeshOut : public PoissonReconLib::IMesh<float>
	{
	  public:
		explicit MeshOut( ModelTools::Mesh& m ) : m_m( m ) {}
		void addVertex( const float* c ) override { m_m.xyz.insert( m_m.xyz.end(), c, c + 3 ); }
		void addNormal( const float* ) override {}
		void addColor( const float* c ) override
		{
			for ( int k = 0; k < 3; ++k ) m_m.rgb.push_back( std::min( 255.0f, std::max( 0.0f, c[k] ) ) );
		}
		void addDensity( double ) override {}
		void addTriangle( size_t a, size_t b, size_t c ) override
		{
			m_m.triangles.push_back( static_cast<unsigned>( a ) );
			m_m.triangles.push_back( static_cast<unsigned>( b ) );
			m_m.triangles.push_back( static_cast<unsigned>( c ) );
		}

	  private:
		ModelTools::Mesh& m_m;
	};
#endif
}

namespace ModelTools
{
	bool Available()
	{
#ifdef LCM_WITH_POISSON
		return true;
#else
		return false;
#endif
	}

	double ThinningCell( const float* xyz, size_t n, size_t maxPoints, double minCell )
	{
		// (the lowest corner found once, and one array for the keys of every count: the counts themselves on every core)
		const Lowest          low = lowestOf( xyz, n );
		std::vector<uint64_t> keys;
		double cell  = std::max( 1e-4, minCell );
		size_t count = countCells( xyz, n, low, cell, keys );
		int    steps = 0;
		for ( ; steps < 16 && count > maxPoints; ++steps )
		{
			cell *= 1.25;
			count = countCells( xyz, n, low, cell, keys );
		}
		if ( steps > 0 && count <= maxPoints && count < maxPoints - maxPoints / 5 )
		{
			// the last 25 % step can leave up to a third fewer points than the limit allows (the office scan: 270,046
			// of 408,735): three halvings of that step bring it within about 6 % of the limit, for the finest model
			// (three more counts - a few seconds on tens of millions of points - only when it is 20 % or more short)
			double tooFine = cell / 1.25, fits = cell;
			for ( int k = 0; k < 3; ++k )
			{
				const double mid = std::sqrt( tooFine * fits );
				if ( countCells( xyz, n, low, mid, keys ) > maxPoints ) tooFine = mid;
				else fits = mid;
			}
			cell = fits;
		}
		return cell;
	}

	double TypicalSpacing( const float* xyz, size_t n, double radius )
	{
		if ( n < 50 || radius <= 0.0 ) return 0.0;
		const PointGrid grid( xyz, n, radius );
		const size_t samples = std::min<size_t>( n, 20000 );
		// the distinct fine cells round each sample, the samples shared out between the cores (16 Nov 2026: 4.5 s of the 3D
		// model's first step on one core, on a 4.4 M point scan); the spacings then made from those counts in the samples'
		// order, as before
		std::vector<size_t> found( samples, 0 );
		const double fine = radius / 64.0;
		parallelFor( samples, allCores(), [&]( size_t begin, size_t end )
		{
			std::vector<uint64_t> distinct;
			for ( size_t s = begin; s < end; ++s )
			{
				const size_t i = s * n / samples;
				distinct.clear();
				grid.forEachWithin( xyz[3 * i], xyz[3 * i + 1], xyz[3 * i + 2], radius, [&]( uint32_t j, double )
				{
					const uint64_t a = static_cast<uint64_t>( std::floor( xyz[3 * j] / fine ) ) & 0x1fffff;
					const uint64_t b = static_cast<uint64_t>( std::floor( xyz[3 * j + 1] / fine ) ) & 0x1fffff;
					const uint64_t c = static_cast<uint64_t>( std::floor( xyz[3 * j + 2] / fine ) ) & 0x1fffff;
					distinct.push_back( ( a << 42 ) | ( b << 21 ) | c );
				} );
				std::sort( distinct.begin(), distinct.end() );
				found[s] = static_cast<size_t>( std::unique( distinct.begin(), distinct.end() ) - distinct.begin() );
			}
		} );
		std::vector<double> spacing;
		spacing.reserve( samples );
		for ( size_t s = 0; s < samples; ++s )
		{
			const size_t k = found[s];
			if ( k >= 4 ) spacing.push_back( std::sqrt( 3.14159265358979 * radius * radius / static_cast<double>( k ) ) );
		}
		if ( spacing.empty() ) return 0.0;
		std::nth_element( spacing.begin(), spacing.begin() + static_cast<long>( spacing.size() / 2 ), spacing.end() );
		return spacing[spacing.size() / 2];
	}

	Points Thin( const float* xyz, const unsigned char* rgb, const float* normals, size_t n, double cell )
	{
		Points out;
		if ( n == 0 ) return out;
		const CellKeys k = keysFor( xyz, n, cell );
		std::vector<std::pair<uint64_t, uint32_t>> order( n );
		parallelFor( n, allCores(), [&]( size_t begin, size_t end )
		{
			for ( size_t i = begin; i < end; ++i ) order[i] = { k.key( xyz[3 * i], xyz[3 * i + 1], xyz[3 * i + 2] ), static_cast<uint32_t>( i ) };
		} );
		sortOnAllCores( order.begin(), order.end() ); // (each point's own index in its pair: no two the same)
		for ( size_t a = 0; a < n; )
		{
			size_t b = a;
			double s[3] = { 0, 0, 0 }, c[3] = { 0, 0, 0 }, nn[3] = { 0, 0, 0 };
			while ( b < n && order[b].first == order[a].first )
			{
				const size_t i = order[b].second;
				for ( int d = 0; d < 3; ++d )
				{
					s[d] += xyz[3 * i + d];
					if ( rgb ) c[d] += rgb[3 * i + d];
					if ( normals ) nn[d] += normals[3 * i + d];
				}
				++b;
			}
			const double m = static_cast<double>( b - a );
			for ( int d = 0; d < 3; ++d ) out.xyz.push_back( static_cast<float>( s[d] / m ) );
			if ( rgb )
			{
				for ( int d = 0; d < 3; ++d ) out.rgb.push_back( static_cast<float>( c[d] / m ) );
			}
			if ( normals )
			{
				double len = std::sqrt( nn[0] * nn[0] + nn[1] * nn[1] + nn[2] * nn[2] );
				if ( len < 1e-9 ) { nn[0] = 0; nn[1] = 0; nn[2] = 1; len = 1; }
				for ( int d = 0; d < 3; ++d ) out.normal.push_back( static_cast<float>( nn[d] / len ) );
			}
			a = b;
		}
		return out;
	}

	bool EstimateNormals( Points& points, double radius, int maxNeighbours, unsigned threads )
	{
		const size_t n = points.size();
		if ( n < 10 || radius <= 0.0 ) return false;
		const PointGrid grid( points.xyz.data(), n, radius );
		const int links = 8; // neighbours linked for the orientation
		std::vector<uint32_t> link( n * links, std::numeric_limits<uint32_t>::max() );
		points.normal.assign( 3 * n, 0.0f );
		const size_t keep = static_cast<size_t>( std::max( links + 1, maxNeighbours ) );

		// ---- 1. a plane through the neighbours of each point ----
		parallelFor( n, threads, [&]( size_t begin, size_t end )
		{
			std::vector<std::pair<double, uint32_t>> around;
			for ( size_t i = begin; i < end; ++i )
			{
				const double x = points.xyz[3 * i], y = points.xyz[3 * i + 1], z = points.xyz[3 * i + 2];
				around.clear();
				grid.forEachWithin( x, y, z, radius, [&]( uint32_t j, double d2 ) { around.emplace_back( d2, j ); } );
				if ( around.size() > keep )
				{
					std::nth_element( around.begin(), around.begin() + static_cast<long>( keep ), around.end() );
					around.resize( keep );
				}
				float* nrm = &points.normal[3 * i];
				if ( around.size() < 3 )
				{
					nrm[2] = 1.0f;
				}
				else
				{
					double m[3] = { 0, 0, 0 };
					for ( const auto& q : around )
					{
						for ( int d = 0; d < 3; ++d ) m[d] += points.xyz[3 * q.second + d];
					}
					for ( double& v : m ) v /= static_cast<double>( around.size() );
					double cov[3][3] = { { 0, 0, 0 }, { 0, 0, 0 }, { 0, 0, 0 } };
					for ( const auto& q : around )
					{
						const double e[3] = { points.xyz[3 * q.second] - m[0], points.xyz[3 * q.second + 1] - m[1], points.xyz[3 * q.second + 2] - m[2] };
						for ( int r = 0; r < 3; ++r )
						{
							for ( int c = 0; c < 3; ++c ) cov[r][c] += e[r] * e[c];
						}
					}
					double w[3], vec[3][3];
					symmetricEigen( cov, w, vec );
					int smallest = 0;
					for ( int k = 1; k < 3; ++k ) if ( w[k] < w[smallest] ) smallest = k;
					for ( int d = 0; d < 3; ++d ) nrm[d] = static_cast<float>( vec[d][smallest] );
				}
				// the nearest few, for the orientation
				const size_t count = std::min( around.size(), static_cast<size_t>( links + 1 ) );
				std::partial_sort( around.begin(), around.begin() + static_cast<long>( count ), around.end() );
				int l = 0;
				for ( size_t q = 0; q < count && l < links; ++q )
				{
					if ( around[q].second != i ) link[i * links + static_cast<size_t>( l++ )] = around[q].second;
				}
			}
		} );

		// ---- 2. the same way round as their neighbours: a minimum spanning tree over the links
		//         (both ways), grown from the most upward-facing point not reached yet, facing up ----
		std::vector<uint32_t> degree( n + 1, 0 );
		for ( size_t i = 0; i < n; ++i )
		{
			for ( int l = 0; l < links; ++l )
			{
				const uint32_t j = link[i * links + static_cast<size_t>( l )];
				if ( j == std::numeric_limits<uint32_t>::max() ) continue;
				++degree[i + 1];
				++degree[j + 1];
			}
		}
		for ( size_t i = 0; i < n; ++i ) degree[i + 1] += degree[i];
		std::vector<uint32_t> adjacency( degree[n] );
		{
			std::vector<uint32_t> fill( degree.begin(), degree.end() - 1 );
			for ( size_t i = 0; i < n; ++i )
			{
				for ( int l = 0; l < links; ++l )
				{
					const uint32_t j = link[i * links + static_cast<size_t>( l )];
					if ( j == std::numeric_limits<uint32_t>::max() ) continue;
					adjacency[fill[i]++] = j;
					adjacency[fill[j]++] = static_cast<uint32_t>( i );
				}
			}
		}
		std::vector<uint32_t>().swap( link );
		std::vector<uint32_t> seeds( n );
		std::iota( seeds.begin(), seeds.end(), 0u );
		// the most upward- or downward-facing first, ties in the points' order. Sorted on every core as plain numbers (16 Nov
		// 2026): the bits of |nz| turned round (a positive float's bits grow with it), the point's index under them - the very
		// order of the stable sort by |nz|. Not with a NaN normal (it has no place in that order: then the stable sort as before)
		bool plain = true;
		for ( size_t i = 0; i < n && plain; ++i ) plain = !std::isnan( points.normal[3 * i + 2] );
		if ( plain )
		{
			std::vector<uint64_t> byUp( n );
			parallelFor( n, threads, [&]( size_t begin, size_t end )
			{
				for ( size_t i = begin; i < end; ++i )
				{
					const float up = std::fabs( points.normal[3 * i + 2] );
					uint32_t    bits;
					std::memcpy( &bits, &up, sizeof( bits ) );
					byUp[i] = ( static_cast<uint64_t>( 0xffffffffu - bits ) << 32 ) | static_cast<uint64_t>( i );
				}
			} );
			sortOnAllCores( byUp.begin(), byUp.end() );
			for ( size_t i = 0; i < n; ++i ) seeds[i] = static_cast<uint32_t>( byUp[i] & 0xffffffffu );
		}
		else std::stable_sort( seeds.begin(), seeds.end(), [&]( uint32_t a, uint32_t b ) { return std::fabs( points.normal[3 * a + 2] ) > std::fabs( points.normal[3 * b + 2] ); } );
		std::vector<int32_t> piece( n, -1 );
		int32_t pieces = 0;
		using Edge = std::pair<float, uint64_t>; // weight, (from << 32) | to
		std::priority_queue<Edge, std::vector<Edge>, std::greater<Edge>> queue;
		auto flip = [&]( size_t i ) { for ( int d = 0; d < 3; ++d ) points.normal[3 * i + d] = -points.normal[3 * i + d]; };
		auto dot = [&]( size_t a, size_t b ) { return points.normal[3 * a] * points.normal[3 * b] + points.normal[3 * a + 1] * points.normal[3 * b + 1] + points.normal[3 * a + 2] * points.normal[3 * b + 2]; };
		auto pushEdges = [&]( uint32_t from )
		{
			for ( uint32_t e = degree[from]; e < degree[from + 1]; ++e )
			{
				const uint32_t to = adjacency[e];
				if ( piece[to] >= 0 ) continue;
				queue.emplace( 1.0f - std::fabs( dot( from, to ) ), ( static_cast<uint64_t>( from ) << 32 ) | to );
			}
		};
		for ( uint32_t seed : seeds )
		{
			if ( piece[seed] >= 0 ) continue;
			if ( points.normal[3 * seed + 2] < 0.0f ) flip( seed );
			piece[seed] = pieces;
			pushEdges( seed );
			while ( !queue.empty() )
			{
				const uint64_t edge = queue.top().second;
				queue.pop();
				const uint32_t from = static_cast<uint32_t>( edge >> 32 ), to = static_cast<uint32_t>( edge & 0xffffffffu );
				if ( piece[to] >= 0 ) continue;
				if ( dot( from, to ) < 0.0f ) flip( to );
				piece[to] = pieces;
				pushEdges( to );
			}
			++pieces;
		}

		// ---- 3. each piece on its own vote: its clearly horizontal surfaces should face up ----
		std::vector<int64_t> vote( static_cast<size_t>( pieces ), 0 );
		for ( size_t i = 0; i < n; ++i )
		{
			const float nz = points.normal[3 * i + 2];
			if ( nz > 0.8f ) ++vote[static_cast<size_t>( piece[i] )];
			else if ( nz < -0.8f ) --vote[static_cast<size_t>( piece[i] )];
		}
		for ( size_t i = 0; i < n; ++i )
		{
			if ( vote[static_cast<size_t>( piece[i] )] < 0 ) flip( i );
		}
		return true;
	}

	bool FaceUp( Points& points )
	{
		if ( points.normal.empty() ) return false;
		size_t up = 0, down = 0;
		for ( size_t i = 0; i < points.size(); ++i )
		{
			const float nz = points.normal[3 * i + 2];
			if ( nz > 0.8f ) ++up;
			else if ( nz < -0.8f ) ++down;
		}
		if ( down <= up ) return false;
		for ( float& v : points.normal ) v = -v;
		return true;
	}

	size_t FaceUpByPieces( Points& points, double linkDistance )
	{
		const size_t n = points.size();
		if ( n == 0 || points.normal.size() != points.xyz.size() || linkDistance <= 0.0 ) return 0;
		// occupied cells of linkDistance, joined to their 26 neighbours (union-find)
		const CellKeys k = keysFor( points.xyz.data(), n, linkDistance );
		std::vector<uint64_t> pointKey( n );
		for ( size_t i = 0; i < n; ++i ) pointKey[i] = k.key( points.xyz[3 * i], points.xyz[3 * i + 1], points.xyz[3 * i + 2] );
		std::vector<uint64_t> cells( pointKey );
		std::sort( cells.begin(), cells.end() );
		cells.erase( std::unique( cells.begin(), cells.end() ), cells.end() );
		std::vector<size_t> parent( cells.size() );
		std::iota( parent.begin(), parent.end(), size_t( 0 ) );
		auto root = [&]( size_t a ) { while ( parent[a] != a ) { parent[a] = parent[parent[a]]; a = parent[a]; } return a; };
		const uint64_t mask = static_cast<uint64_t>( kAxisCells - 1 );
		for ( size_t c = 0; c < cells.size(); ++c )
		{
			const int64_t ix = static_cast<int64_t>( cells[c] >> 42 ), iy = static_cast<int64_t>( ( cells[c] >> 21 ) & mask ), iz = static_cast<int64_t>( cells[c] & mask );
			for ( int64_t dx = -1; dx <= 1; ++dx )
			{
				for ( int64_t dy = -1; dy <= 1; ++dy )
				{
					for ( int64_t dz = -1; dz <= 1; ++dz )
					{
						const int64_t a = ix + dx, b = iy + dy, z = iz + dz;
						if ( a < 0 || b < 0 || z < 0 || a >= kAxisCells || b >= kAxisCells || z >= kAxisCells ) continue;
						const uint64_t key = k.key( a, b, z );
						if ( key <= cells[c] ) continue; // each pair once
						const auto it = std::lower_bound( cells.begin(), cells.end(), key );
						if ( it == cells.end() || *it != key ) continue;
						const size_t ra = root( c ), rb = root( static_cast<size_t>( it - cells.begin() ) );
						if ( ra != rb ) parent[ra] = rb;
					}
				}
			}
		}
		// the vote in each piece: surfaces facing clearly up against those facing clearly down
		std::vector<int64_t> vote( cells.size(), 0 );
		std::vector<size_t>  pieceOf( n );
		for ( size_t i = 0; i < n; ++i )
		{
			const size_t cell = static_cast<size_t>( std::lower_bound( cells.begin(), cells.end(), pointKey[i] ) - cells.begin() );
			pieceOf[i] = root( cell );
			const float nz = points.normal[3 * i + 2];
			if ( nz > 0.8f ) ++vote[pieceOf[i]];
			else if ( nz < -0.8f ) --vote[pieceOf[i]];
		}
		size_t turned = 0;
		for ( size_t c = 0; c < cells.size(); ++c ) if ( root( c ) == c && vote[c] < 0 ) ++turned;
		for ( size_t i = 0; i < n; ++i )
		{
			if ( vote[pieceOf[i]] < 0 )
			{
				for ( int d = 0; d < 3; ++d ) points.normal[3 * i + d] = -points.normal[3 * i + d];
			}
		}
		return turned;
	}

	namespace
	{
		double reconstructionExtent( const Points& points )
		{
			float lo[3] = { std::numeric_limits<float>::max(), std::numeric_limits<float>::max(), std::numeric_limits<float>::max() };
			float hi[3] = { -lo[0], -lo[0], -lo[0] };
			for ( size_t i = 0; i < points.size(); ++i )
			{
				for ( int d = 0; d < 3; ++d )
				{
					lo[d] = std::min( lo[d], points.xyz[3 * i + d] );
					hi[d] = std::max( hi[d], points.xyz[3 * i + d] );
				}
			}
			return 1.1 * std::max( { hi[0] - lo[0], hi[1] - lo[1], hi[2] - lo[2] } ); // the reconstruction's cube (scale 1.1)
		}
	}

	double CellSizeAt( const Points& points, int depth )
	{
		if ( points.size() == 0 ) return 0.0;
		return reconstructionExtent( points ) / std::ldexp( 1.0, depth );
	}

	int DepthFor( const Points& points, double cell )
	{
		if ( points.size() == 0 || cell <= 0.0 ) return 10;
		const double extent = reconstructionExtent( points );
		const int depth = static_cast<int>( std::lround( std::log2( std::max( 1.0, extent / cell ) ) ) );
		return std::max( 8, std::min( 12, depth ) );
	}

	bool Reconstruct( const Points& points, const SurfaceSettings& settings, Mesh& mesh, std::string& error )
	{
		mesh = Mesh();
#ifdef LCM_WITH_POISSON
		if ( points.size() < 100 || points.normal.size() != points.xyz.size() )
		{
			error = "Not enough points with normals to build a surface.";
			return false;
		}
		PoissonReconLib::Parameters params;
		params.depth          = settings.depth;
		params.withColors     = !points.rgb.empty();
		params.density        = false;
		params.samplesPerNode = settings.samplesPerNode;
		params.pointWeight    = settings.pointWeight;
		params.threads        = static_cast<int>( std::max( 1u, settings.threads ) );
		CloudIn in( points );
		MeshOut out( mesh );
		if ( !PoissonReconLib::Reconstruct( params, in, out ) || mesh.triangleCount() == 0 )
		{
			error = "The surface reconstruction failed.";
			mesh = Mesh();
			return false;
		}
		if ( mesh.rgb.size() != mesh.xyz.size() ) mesh.rgb.clear();
		return true;
#else
		(void)points;
		(void)settings;
		error = "Building a 3D model needs the Poisson reconstruction library (turn on PLUGIN_STANDARD_QPOISSON_RECON and rebuild).";
		return false;
#endif
	}

	bool Reconstruct( const Points& points, int depth, unsigned threads, Mesh& mesh, std::string& error )
	{
		SurfaceSettings settings;
		settings.depth          = depth;
		settings.threads        = threads;
		settings.samplesPerNode = 2.0f;
		return Reconstruct( points, settings, mesh, error );
	}

	size_t Trim( Mesh& mesh, const Points& points, double maxDistance )
	{
		const size_t n = points.size(), t = mesh.triangleCount();
		if ( n == 0 || t == 0 || maxDistance <= 0.0 ) return 0;
		const PointGrid grid( points.xyz.data(), n, maxDistance );
		std::vector<unsigned char> keep( t, 0 );
		for ( size_t f = 0; f < t; ++f )
		{
			const unsigned* v = &mesh.triangles[3 * f];
			double c[3] = { 0, 0, 0 };
			for ( int j = 0; j < 3; ++j )
			{
				for ( int d = 0; d < 3; ++d ) c[d] += mesh.xyz[3 * v[j] + d] / 3.0;
			}
			keep[f] = grid.any( c[0], c[1], c[2], maxDistance ) ? 1 : 0;
		}
		keepTriangles( mesh, keep );
		return t - mesh.triangleCount();
	}

	//! The trimmed-away triangles put back in the small holes they leave: pieces of the removed triangles (joined by their
	//! corners) of at most maxArea and maxSpan across, with at least three corners on the surface kept - the smooth patch the
	//! surface drew over a spot the scanner did not see (ground under a tree, a bit of wall) instead of a hole. The big
	//! pieces (the closed surface round the whole site) stay out, and so do bubbles with no corner on the kept surface.
	//! Whether a point is inside the counting square (none given: everywhere)
	static bool inCountBox( const double* box, double x, double y )
	{
		return !box || box[2] < box[0] || ( x >= box[0] && x < box[2] && y >= box[1] && y < box[3] );
	}

	static size_t restoreSmallHoles( const Mesh& mesh, std::vector<unsigned char>& keep, double maxArea, double maxSpan, const double* countBox )
	{
		const size_t t = mesh.triangleCount(), nv = mesh.vertexCount();
		if ( maxArea <= 0.0 ) return 0;
		std::vector<unsigned char> onKept( nv, 0 );
		for ( size_t f = 0; f < t; ++f )
			if ( keep[f] ) for ( int j = 0; j < 3; ++j ) onKept[mesh.triangles[3 * f + j]] = 1;
		// pieces of removed triangles: their corners joined
		std::vector<size_t> parent( nv );
		std::iota( parent.begin(), parent.end(), size_t( 0 ) );
		auto root = [&]( size_t a ) { while ( parent[a] != a ) { parent[a] = parent[parent[a]]; a = parent[a]; } return a; };
		for ( size_t f = 0; f < t; ++f )
		{
			if ( keep[f] ) continue;
			const unsigned* v = &mesh.triangles[3 * f];
			for ( int j = 1; j < 3; ++j )
			{
				const size_t a = root( v[0] ), b = root( v[j] );
				if ( a != b ) parent[a] = b;
			}
		}
		struct Piece { double area = 0.0; float lo[3] = { FLT_MAX, FLT_MAX, FLT_MAX }, hi[3] = { -FLT_MAX, -FLT_MAX, -FLT_MAX }; size_t onKept = 0; };
		std::unordered_map<size_t, Piece> pieces;
		std::vector<unsigned char> counted( nv, 0 );
		for ( size_t f = 0; f < t; ++f )
		{
			if ( keep[f] ) continue;
			const unsigned* v = &mesh.triangles[3 * f];
			Piece& p = pieces[root( v[0] )];
			const float* a = &mesh.xyz[3 * v[0]];
			const float* b = &mesh.xyz[3 * v[1]];
			const float* c = &mesh.xyz[3 * v[2]];
			const double ux = b[0] - a[0], uy = b[1] - a[1], uz = b[2] - a[2], wx = c[0] - a[0], wy = c[1] - a[1], wz = c[2] - a[2];
			p.area += 0.5 * std::sqrt( ( uy * wz - uz * wy ) * ( uy * wz - uz * wy ) + ( uz * wx - ux * wz ) * ( uz * wx - ux * wz ) + ( ux * wy - uy * wx ) * ( ux * wy - uy * wx ) );
			for ( int j = 0; j < 3; ++j )
			{
				const float* q = &mesh.xyz[3 * v[j]];
				for ( int d = 0; d < 3; ++d ) { p.lo[d] = std::min( p.lo[d], q[d] ); p.hi[d] = std::max( p.hi[d], q[d] ); }
				if ( onKept[v[j]] && !counted[v[j]] ) { counted[v[j]] = 1; ++p.onKept; }
			}
		}
		auto small = [&]( const Piece& p )
		{
			const double span = std::sqrt( double( p.hi[0] - p.lo[0] ) * ( p.hi[0] - p.lo[0] ) + double( p.hi[1] - p.lo[1] ) * ( p.hi[1] - p.lo[1] )
			                               + double( p.hi[2] - p.lo[2] ) * ( p.hi[2] - p.lo[2] ) );
			return p.area <= maxArea && span <= maxSpan && p.onKept >= 3;
		};
		for ( size_t f = 0; f < t; ++f )
			if ( !keep[f] && small( pieces[root( mesh.triangles[3 * f] )] ) ) keep[f] = 1;
		size_t restored = 0;
		for ( const auto& piece : pieces )
			if ( small( piece.second ) && inCountBox( countBox, 0.5 * ( piece.second.lo[0] + piece.second.hi[0] ), 0.5 * ( piece.second.lo[1] + piece.second.hi[1] ) ) )
				++restored;
		return restored;
	}

	size_t TrimToScan( Mesh& mesh, const float* xyz, size_t n, double maxDistance, unsigned threads, double holeArea, double holeSpan, size_t* holesClosed,
	                   const double* countBox )
	{
		const size_t t = mesh.triangleCount();
		if ( holesClosed ) *holesClosed = 0;
		if ( n == 0 || t == 0 || maxDistance <= 0.0 ) return 0;
		const PointGrid grid( xyz, n, maxDistance );
		// a vertex is near the scan or not, once
		std::vector<unsigned char> nearVertex( mesh.vertexCount(), 0 );
		parallelFor( mesh.vertexCount(), threads, [&]( size_t begin, size_t end )
		{
			for ( size_t i = begin; i < end; ++i ) nearVertex[i] = grid.any( mesh.xyz[3 * i], mesh.xyz[3 * i + 1], mesh.xyz[3 * i + 2], maxDistance ) ? 1 : 0;
		} );
		std::vector<unsigned char> keep( t, 0 );
		parallelFor( t, threads, [&]( size_t begin, size_t end )
		{
			for ( size_t f = begin; f < end; ++f )
			{
				const unsigned* v = &mesh.triangles[3 * f];
				if ( !nearVertex[v[0]] || !nearVertex[v[1]] || !nearVertex[v[2]] ) continue;
				double c[3] = { 0, 0, 0 };
				for ( int j = 0; j < 3; ++j )
				{
					for ( int d = 0; d < 3; ++d ) c[d] += mesh.xyz[3 * v[j] + d] / 3.0;
				}
				keep[f] = grid.any( c[0], c[1], c[2], maxDistance ) ? 1 : 0;
			}
		} );
		const size_t closed = restoreSmallHoles( mesh, keep, holeArea, holeSpan, countBox );
		if ( holesClosed ) *holesClosed = closed;
		keepTriangles( mesh, keep );
		return t - mesh.triangleCount();
	}

	size_t RemoveSmallPieces( Mesh& mesh, size_t minTriangles )
	{
		const size_t t = mesh.triangleCount();
		if ( t == 0 || minTriangles <= 1 ) return 0;
		std::vector<size_t> parent( mesh.vertexCount() );
		std::iota( parent.begin(), parent.end(), size_t( 0 ) );
		auto root = [&]( size_t a ) { while ( parent[a] != a ) { parent[a] = parent[parent[a]]; a = parent[a]; } return a; };
		for ( size_t f = 0; f < t; ++f )
		{
			const size_t a = root( mesh.triangles[3 * f] ), b = root( mesh.triangles[3 * f + 1] ), c = root( mesh.triangles[3 * f + 2] );
			if ( a != b ) parent[a] = b;
			const size_t b2 = root( b );
			if ( root( c ) != b2 ) parent[root( c )] = b2;
		}
		std::vector<size_t> count( mesh.vertexCount(), 0 );
		for ( size_t f = 0; f < t; ++f ) ++count[root( mesh.triangles[3 * f] )];
		std::vector<unsigned char> keep( t, 0 );
		for ( size_t f = 0; f < t; ++f ) keep[f] = count[root( mesh.triangles[3 * f] )] >= minTriangles ? 1 : 0;
		keepTriangles( mesh, keep );
		return t - mesh.triangleCount();
	}

	//! One hole closed: 'loop' its open edge, in the order its triangles go round it. Rings drawn in from the edge to its
	//! middle when every bit of the edge can be seen from there (the heights between relaxed into a smooth surface, the
	//! colours blended in from the edge's), otherwise the outline cut into triangles. False (nothing added) when it is
	//! more than maxSpan across or too twisted to lay a surface over.
	static bool fillHole( Mesh& mesh, const std::vector<unsigned>& loop, double maxSpan, bool colours )
	{
		const size_t n = loop.size();
		double lo[3] = { DBL_MAX, DBL_MAX, DBL_MAX }, hi[3] = { -DBL_MAX, -DBL_MAX, -DBL_MAX }, c[3] = { 0, 0, 0 }, col[3] = { 0, 0, 0 }, length = 0.0;
		for ( size_t i = 0; i < n; ++i )
		{
			const float* p = &mesh.xyz[3 * loop[i]];
			const float* q = &mesh.xyz[3 * loop[( i + 1 ) % n]];
			for ( int d = 0; d < 3; ++d )
			{
				lo[d] = std::min( lo[d], double( p[d] ) );
				hi[d] = std::max( hi[d], double( p[d] ) );
				c[d] += p[d] / double( n );
				if ( colours ) col[d] += mesh.rgb[3 * loop[i] + d] / double( n );
			}
			length += std::sqrt( double( q[0] - p[0] ) * ( q[0] - p[0] ) + double( q[1] - p[1] ) * ( q[1] - p[1] ) + double( q[2] - p[2] ) * ( q[2] - p[2] ) );
		}
		if ( std::sqrt( ( hi[0] - lo[0] ) * ( hi[0] - lo[0] ) + ( hi[1] - lo[1] ) * ( hi[1] - lo[1] ) + ( hi[2] - lo[2] ) * ( hi[2] - lo[2] ) ) > maxSpan ) return false;
		// the way the hole faces (the edge's own average plane), and two directions across it
		double N[3] = { 0, 0, 0 };
		for ( size_t i = 0; i < n; ++i )
		{
			const float* p = &mesh.xyz[3 * loop[i]];
			const float* q = &mesh.xyz[3 * loop[( i + 1 ) % n]];
			const double a[3] = { p[0] - c[0], p[1] - c[1], p[2] - c[2] }, b[3] = { q[0] - c[0], q[1] - c[1], q[2] - c[2] };
			N[0] += a[1] * b[2] - a[2] * b[1];
			N[1] += a[2] * b[0] - a[0] * b[2];
			N[2] += a[0] * b[1] - a[1] * b[0];
		}
		const double twiceArea = std::sqrt( N[0] * N[0] + N[1] * N[1] + N[2] * N[2] );
		// a slit with next to no area across it (or an edge folded over itself): left open
		if ( twiceArea < 1e-12 || 4.0 * 3.14159265 * 0.5 * twiceArea < 0.01 * length * length ) return false;
		for ( double& v : N ) v /= twiceArea;
		double U[3] = { 0, 0, 0 };
		U[std::fabs( N[0] ) < 0.6 ? 0 : 1] = 1.0;
		const double along = U[0] * N[0] + U[1] * N[1] + U[2] * N[2];
		for ( int d = 0; d < 3; ++d ) U[d] -= along * N[d];
		const double ul = std::sqrt( U[0] * U[0] + U[1] * U[1] + U[2] * U[2] );
		for ( double& v : U ) v /= ul;
		const double V[3] = { N[1] * U[2] - N[2] * U[1], N[2] * U[0] - N[0] * U[2], N[0] * U[1] - N[1] * U[0] };
		std::vector<double> u( n ), v( n ), h( n );
		for ( size_t i = 0; i < n; ++i )
		{
			const float* p = &mesh.xyz[3 * loop[i]];
			const double d[3] = { p[0] - c[0], p[1] - c[1], p[2] - c[2] };
			u[i] = d[0] * U[0] + d[1] * U[1] + d[2] * U[2];
			v[i] = d[0] * V[0] + d[1] * V[1] + d[2] * V[2];
			h[i] = d[0] * N[0] + d[1] * N[1] + d[2] * N[2];
		}
		auto addVertex = [&]( double pu, double pv, double ph, const double* rgb ) -> unsigned
		{
			for ( int d = 0; d < 3; ++d ) mesh.xyz.push_back( static_cast<float>( c[d] + pu * U[d] + pv * V[d] + ph * N[d] ) );
			if ( colours ) for ( int d = 0; d < 3; ++d ) mesh.rgb.push_back( static_cast<float>( rgb[d] ) );
			return static_cast<unsigned>( mesh.xyz.size() / 3 - 1 );
		};
		// (the new triangles go round each edge the other way from the triangle already on it)
		bool seenFromMiddle = true;
		for ( size_t i = 0; i < n && seenFromMiddle; ++i )
		{
			const size_t j = ( i + 1 ) % n;
			seenFromMiddle = ( u[i] * v[j] - u[j] * v[i] ) > 1e-9 * twiceArea;
		}
		if ( seenFromMiddle )
		{
			// about one ring per edge length from the edge to the middle
			double radius = 0.0;
			for ( size_t i = 0; i < n; ++i ) radius += std::sqrt( u[i] * u[i] + v[i] * v[i] ) / double( n );
			const int rings = std::max( 1, std::min( 60, static_cast<int>( std::lround( radius / ( length / double( n ) ) ) ) ) );
			// heights on the rings (ring 0 the edge itself, the last one the middle point), relaxed from a cone into a smooth surface
			std::vector<double> H( static_cast<size_t>( rings ) * n + 1, 0.0 );
			for ( int r = 0; r < rings; ++r )
				for ( size_t i = 0; i < n; ++i ) H[r * n + i] = ( 1.0 - double( r ) / rings ) * h[i];
			const size_t middle = static_cast<size_t>( rings ) * n;
			for ( int it = 0; it < std::min( 300, 4 * rings * rings ); ++it )
			{
				double m = 0.0;
				for ( size_t i = 0; i < n; ++i ) m += H[( rings - 1 ) * n + i];
				H[middle] = m / n;
				for ( int r = 1; r < rings; ++r )
					for ( size_t i = 0; i < n; ++i )
					{
						const double inner = ( r + 1 < rings ) ? H[( r + 1 ) * n + i] : H[middle];
						H[r * n + i] = 0.25 * ( H[r * n + ( i + n - 1 ) % n] + H[r * n + ( i + 1 ) % n] + H[( r - 1 ) * n + i] + inner );
					}
			}
			std::vector<unsigned> index( middle + 1 );
			for ( size_t i = 0; i < n; ++i ) index[i] = loop[i];
			for ( int r = 1; r < rings; ++r )
			{
				const double s = 1.0 - double( r ) / rings;
				for ( size_t i = 0; i < n; ++i )
				{
					double rgb[3];
					for ( int d = 0; d < 3; ++d ) rgb[d] = colours ? s * mesh.rgb[3 * loop[i] + d] + ( 1.0 - s ) * col[d] : 0.0;
					index[r * n + i] = addVertex( s * u[i], s * v[i], H[r * n + i], rgb );
				}
			}
			index[middle] = addVertex( 0.0, 0.0, H[middle], col );
			auto tri = [&]( unsigned a, unsigned b, unsigned d ) { mesh.triangles.push_back( a ); mesh.triangles.push_back( b ); mesh.triangles.push_back( d ); };
			for ( int r = 0; r < rings; ++r )
				for ( size_t i = 0; i < n; ++i )
				{
					const size_t j = ( i + 1 ) % n;
					const unsigned oi = index[r * n + i], oj = index[r * n + j];
					if ( r + 1 == rings )
					{
						tri( oj, oi, index[middle] );
						continue;
					}
					const unsigned ii = index[( r + 1 ) * n + i], ij = index[( r + 1 ) * n + j];
					tri( oj, oi, ii );
					tri( oj, ii, ij );
				}
			return true;
		}
		// the outline cut into triangles, an ear at a time (a corner whose triangle has no other corner of the outline in it)
		if ( n > 400 ) return false;
		std::vector<size_t> left( n );
		std::iota( left.begin(), left.end(), size_t( 0 ) );
		std::vector<unsigned> made;
		auto cross = []( double ax, double ay, double bx, double by, double cx, double cy ) { return ( bx - ax ) * ( cy - ay ) - ( by - ay ) * ( cx - ax ); };
		while ( left.size() > 3 )
		{
			const size_t m = left.size();
			bool cut = false;
			for ( size_t k = 0; k < m && !cut; ++k )
			{
				const size_t a = left[( k + m - 1 ) % m], b = left[k], d = left[( k + 1 ) % m];
				if ( cross( u[a], v[a], u[b], v[b], u[d], v[d] ) <= 0.0 ) continue; // a corner pointing in
				bool empty = true;
				for ( size_t q = 0; q < m && empty; ++q )
				{
					const size_t p = left[q];
					if ( p == a || p == b || p == d ) continue;
					empty = !( cross( u[a], v[a], u[b], v[b], u[p], v[p] ) >= 0.0 && cross( u[b], v[b], u[d], v[d], u[p], v[p] ) >= 0.0
					           && cross( u[d], v[d], u[a], v[a], u[p], v[p] ) >= 0.0 );
				}
				if ( !empty ) continue;
				made.insert( made.end(), { loop[d], loop[b], loop[a] } );
				left.erase( left.begin() + k );
				cut = true;
			}
			if ( !cut ) return false; // the outline crosses itself seen from any side
		}
		made.insert( made.end(), { loop[left[2]], loop[left[1]], loop[left[0]] } );
		mesh.triangles.insert( mesh.triangles.end(), made.begin(), made.end() );
		return true;
	}

	size_t FillSmallHoles( Mesh& mesh, double maxSpan, size_t maxEdges, const double* countBox )
	{
		const size_t t = mesh.triangleCount();
		if ( t == 0 || maxSpan <= 0.0 ) return 0;
		const bool colours = ( mesh.rgb.size() == mesh.xyz.size() );
		auto edgeKey = [&]( size_t f, int j ) -> uint64_t
		{
			const uint64_t a = mesh.triangles[3 * f + j], b = mesh.triangles[3 * f + ( j + 1 ) % 3];
			return a < b ? ( a << 32 ) | b : ( b << 32 ) | a;
		};
		// the open edges: on one triangle only
		std::vector<uint64_t> open;
		{
			std::vector<uint64_t> all( 3 * t );
			for ( size_t f = 0; f < t; ++f )
				for ( int j = 0; j < 3; ++j ) all[3 * f + j] = edgeKey( f, j );
			sortOnAllCores( all.begin(), all.end() );
			for ( size_t i = 0; i < all.size(); )
			{
				size_t j = i + 1;
				while ( j < all.size() && all[j] == all[i] ) ++j;
				if ( j == i + 1 ) open.push_back( all[i] );
				i = j;
			}
		}
		if ( open.empty() ) return 0;
		// each one the way its triangle goes round it
		std::unordered_map<unsigned, unsigned> next;
		std::unordered_map<unsigned, int> leaving;
		next.reserve( 2 * open.size() );
		for ( size_t f = 0; f < t; ++f )
			for ( int j = 0; j < 3; ++j )
			{
				if ( !std::binary_search( open.begin(), open.end(), edgeKey( f, j ) ) ) continue;
				const unsigned a = mesh.triangles[3 * f + j];
				next[a] = mesh.triangles[3 * f + ( j + 1 ) % 3];
				++leaving[a];
			}
		// round each hole from a corner of it, closing the small ones (not where two holes meet at a corner)
		std::unordered_map<unsigned, char> seen;
		seen.reserve( 2 * next.size() );
		std::vector<std::vector<unsigned>> holes;
		for ( const auto& edge : next )
		{
			if ( seen.count( edge.first ) ) continue;
			std::vector<unsigned> loop;
			unsigned v = edge.first;
			bool ok = true;
			while ( true )
			{
				seen[v] = 1;
				if ( leaving[v] != 1 ) ok = false;
				loop.push_back( v );
				const auto it = next.find( v );
				if ( it == next.end() ) { ok = false; break; }
				v = it->second;
				if ( v == edge.first ) break;
				if ( seen.count( v ) || loop.size() > maxEdges ) { ok = false; break; }
			}
			if ( ok && loop.size() >= 3 ) holes.push_back( std::move( loop ) );
		}
		// the edge round a whole small piece (a flat shed roof whose walls were cut away, a sign) is not a hole: the middle of
		// a hole is open, the middle of that edge is the piece itself - a patch there lay over it in the same plane, facing the
		// other way, and flickered. Open = no vertex near the middle in the hole's plane (within half the distance to its edge)
		std::vector<char>   covered( holes.size(), 0 );
		std::vector<double> middles( 2 * holes.size(), 0.0 );
		{
			const PointGrid grid( mesh.xyz.data(), mesh.vertexCount(), std::max( 1e-6, maxSpan / 16.0 ) ); // (before any vertex is added)
			for ( size_t h = 0; h < holes.size(); ++h )
			{
				const std::vector<unsigned>& loop = holes[h];
				const size_t n = loop.size();
				double c[3] = { 0, 0, 0 }, N[3] = { 0, 0, 0 };
				for ( unsigned v : loop )
					for ( int d = 0; d < 3; ++d ) c[d] += mesh.xyz[3 * v + d] / double( n );
				middles[2 * h] = c[0];
				middles[2 * h + 1] = c[1];
				double nearest = DBL_MAX;
				for ( size_t i = 0; i < n; ++i )
				{
					const float* p = &mesh.xyz[3 * loop[i]];
					const float* q = &mesh.xyz[3 * loop[( i + 1 ) % n]];
					const double a[3] = { p[0] - c[0], p[1] - c[1], p[2] - c[2] }, b[3] = { q[0] - c[0], q[1] - c[1], q[2] - c[2] };
					N[0] += a[1] * b[2] - a[2] * b[1];
					N[1] += a[2] * b[0] - a[0] * b[2];
					N[2] += a[0] * b[1] - a[1] * b[0];
					nearest = std::min( nearest, std::sqrt( a[0] * a[0] + a[1] * a[1] + a[2] * a[2] ) );
				}
				const double len = std::sqrt( N[0] * N[0] + N[1] * N[1] + N[2] * N[2] );
				const double r   = 0.5 * nearest;
				if ( len < 1e-12 || r <= 0.0 ) continue;
				bool hit = false;
				grid.forEachWithin( c[0], c[1], c[2], r, [&]( uint32_t j, double )
				{
					if ( hit ) return;
					const float* p = &mesh.xyz[3 * j];
					const double off = ( ( p[0] - c[0] ) * N[0] + ( p[1] - c[1] ) * N[1] + ( p[2] - c[2] ) * N[2] ) / len;
					hit = std::fabs( off ) < 0.5 * r;
				} );
				covered[h] = hit ? 1 : 0;
			}
		}
		size_t closed = 0;
		for ( size_t h = 0; h < holes.size(); ++h )
			if ( !covered[h] && fillHole( mesh, holes[h], maxSpan, colours ) && inCountBox( countBox, middles[2 * h], middles[2 * h + 1] ) ) ++closed;
		return closed;
	}

	double SnapToScan( Mesh& mesh, const Points& points, double radius, double maxMove, unsigned threads )
	{
		const size_t nv = mesh.vertexCount();
		if ( nv == 0 || points.size() == 0 || points.normal.size() != points.xyz.size() || radius <= 0.0 ) return 0.0;
		const PointGrid grid( points.xyz.data(), points.size(), radius );
		const std::vector<float> vn = vertexNormals( mesh );
		std::vector<float> moved( mesh.xyz );
		const double sigma2 = 0.25 * radius * radius;
		parallelFor( nv, threads, [&]( size_t begin, size_t end )
		{
			for ( size_t i = begin; i < end; ++i )
			{
				const double x = mesh.xyz[3 * i], y = mesh.xyz[3 * i + 1], z = mesh.xyz[3 * i + 2];
				const float* nv3 = &vn[3 * i];
				double w = 0.0, c[3] = { 0, 0, 0 }, nn[3] = { 0, 0, 0 };
				grid.forEachWithin( x, y, z, radius, [&]( uint32_t j, double d2 )
				{
					const float* pn = &points.normal[3 * j];
					const double agree = pn[0] * nv3[0] + pn[1] * nv3[1] + pn[2] * nv3[2];
					if ( agree < 0.8 ) return; // the other face of a corner, or the back of a thin wall
					const double wj = std::exp( -d2 / sigma2 );
					for ( int d = 0; d < 3; ++d )
					{
						c[d]  += wj * points.xyz[3 * j + d];
						nn[d] += wj * pn[d];
					}
					w += wj;
				} );
				if ( w < 1e-6 ) continue;
				const double len = std::sqrt( nn[0] * nn[0] + nn[1] * nn[1] + nn[2] * nn[2] );
				if ( len < 1e-9 ) continue;
				double off = 0.0;
				for ( int d = 0; d < 3; ++d ) off += ( c[d] / w - mesh.xyz[3 * i + d] ) * ( nn[d] / len );
				off = std::max( -maxMove, std::min( maxMove, off ) );
				for ( int d = 0; d < 3; ++d ) moved[3 * i + d] = static_cast<float>( mesh.xyz[3 * i + d] + off * nn[d] / len );
			}
		} );
		double total = 0.0;
		for ( size_t i = 0; i < nv; ++i )
		{
			const double dx = moved[3 * i] - mesh.xyz[3 * i], dy = moved[3 * i + 1] - mesh.xyz[3 * i + 1], dz = moved[3 * i + 2] - mesh.xyz[3 * i + 2];
			total += std::sqrt( dx * dx + dy * dy + dz * dz );
		}
		mesh.xyz.swap( moved );
		return total / static_cast<double>( nv );
	}

	void SmoothNoise( Mesh& mesh, double radius, double noise, int iterations, unsigned threads )
	{
		const size_t nv = mesh.vertexCount();
		if ( nv == 0 || radius <= 0.0 || noise <= 0.0 ) return;
		const double sc2 = 2.0 * ( 0.5 * radius ) * ( 0.5 * radius ), ss2 = 2.0 * noise * noise;
		for ( int it = 0; it < iterations; ++it )
		{
			const std::vector<float> vn = vertexNormals( mesh );
			const PointGrid grid( mesh.xyz.data(), nv, radius );
			std::vector<float> out( mesh.xyz );
			parallelFor( nv, threads, [&]( size_t begin, size_t end )
			{
				for ( size_t i = begin; i < end; ++i )
				{
					const double x = mesh.xyz[3 * i], y = mesh.xyz[3 * i + 1], z = mesh.xyz[3 * i + 2];
					const double n0 = vn[3 * i], n1 = vn[3 * i + 1], n2 = vn[3 * i + 2];
					if ( n0 * n0 + n1 * n1 + n2 * n2 < 0.5 ) continue;
					double sw = 0.0, sh = 0.0;
					grid.forEachWithin( x, y, z, radius, [&]( uint32_t j, double d2 )
					{
						if ( j == i ) return;
						// only the same side of a thin wall
						if ( vn[3 * j] * n0 + vn[3 * j + 1] * n1 + vn[3 * j + 2] * n2 < 0.5 ) return;
						const double h = ( mesh.xyz[3 * j] - x ) * n0 + ( mesh.xyz[3 * j + 1] - y ) * n1 + ( mesh.xyz[3 * j + 2] - z ) * n2;
						const double w = std::exp( -d2 / sc2 - h * h / ss2 );
						sw += w;
						sh += w * h;
					} );
					if ( sw < 1e-9 ) continue;
					const double move = sh / sw;
					out[3 * i]     = static_cast<float>( x + move * n0 );
					out[3 * i + 1] = static_cast<float>( y + move * n1 );
					out[3 * i + 2] = static_cast<float>( z + move * n2 );
				}
			} );
			mesh.xyz.swap( out );
		}
	}

	Deviation MeasureDeviation( const Mesh& mesh, const float* xyz, size_t n, size_t samples, double searchRadius, double nearDistance, unsigned threads )
	{
		Deviation result;
		const size_t t = mesh.triangleCount();
		if ( t == 0 || n == 0 || searchRadius <= 0.0 ) return result;
		// the triangles by their centres, and the longest edge so no nearby triangle is missed
		std::vector<float> centre( 3 * t );
		double longest = 0.0;
		for ( size_t f = 0; f < t; ++f )
		{
			const unsigned* v = &mesh.triangles[3 * f];
			for ( int d = 0; d < 3; ++d ) centre[3 * f + d] = ( mesh.xyz[3 * v[0] + d] + mesh.xyz[3 * v[1] + d] + mesh.xyz[3 * v[2] + d] ) / 3.0f;
			for ( int j = 0; j < 3; ++j )
			{
				const float* a = &mesh.xyz[3 * v[j]];
				const float* b = &mesh.xyz[3 * v[( j + 1 ) % 3]];
				longest = std::max( longest, static_cast<double>( ( a[0] - b[0] ) * ( a[0] - b[0] ) + ( a[1] - b[1] ) * ( a[1] - b[1] ) + ( a[2] - b[2] ) * ( a[2] - b[2] ) ) );
			}
		}
		longest = std::sqrt( longest );
		const double reach = searchRadius + longest;
		const PointGrid grid( centre.data(), t, reach );
		samples = std::min( samples, n );
		std::vector<double> dist( samples, searchRadius );
		// closest point on a triangle (Ericson, Real-Time Collision Detection 5.1.5), squared distance
		auto toTriangle = [&]( const double p[3], size_t f ) -> double
		{
			const unsigned* v = &mesh.triangles[3 * f];
			double a[3], b[3], c[3];
			for ( int d = 0; d < 3; ++d ) { a[d] = mesh.xyz[3 * v[0] + d]; b[d] = mesh.xyz[3 * v[1] + d]; c[d] = mesh.xyz[3 * v[2] + d]; }
			auto dot3 = []( const double* x, const double* y ) { return x[0] * y[0] + x[1] * y[1] + x[2] * y[2]; };
			double ab[3], ac[3], ap[3], q[3];
			for ( int d = 0; d < 3; ++d ) { ab[d] = b[d] - a[d]; ac[d] = c[d] - a[d]; ap[d] = p[d] - a[d]; }
			const double d1 = dot3( ab, ap ), d2 = dot3( ac, ap );
			auto sq = [&]( const double* r ) { const double e[3] = { p[0] - r[0], p[1] - r[1], p[2] - r[2] }; return dot3( e, e ); };
			if ( d1 <= 0.0 && d2 <= 0.0 ) return sq( a );
			double bp[3];
			for ( int d = 0; d < 3; ++d ) bp[d] = p[d] - b[d];
			const double d3 = dot3( ab, bp ), d4 = dot3( ac, bp );
			if ( d3 >= 0.0 && d4 <= d3 ) return sq( b );
			const double vc = d1 * d4 - d3 * d2;
			if ( vc <= 0.0 && d1 >= 0.0 && d3 <= 0.0 )
			{
				const double w = d1 / ( d1 - d3 );
				for ( int d = 0; d < 3; ++d ) q[d] = a[d] + w * ab[d];
				return sq( q );
			}
			double cp[3];
			for ( int d = 0; d < 3; ++d ) cp[d] = p[d] - c[d];
			const double d5 = dot3( ab, cp ), d6 = dot3( ac, cp );
			if ( d6 >= 0.0 && d5 <= d6 ) return sq( c );
			const double vb = d5 * d2 - d1 * d6;
			if ( vb <= 0.0 && d2 >= 0.0 && d6 <= 0.0 )
			{
				const double w = d2 / ( d2 - d6 );
				for ( int d = 0; d < 3; ++d ) q[d] = a[d] + w * ac[d];
				return sq( q );
			}
			const double va = d3 * d6 - d5 * d4;
			if ( va <= 0.0 && ( d4 - d3 ) >= 0.0 && ( d5 - d6 ) >= 0.0 )
			{
				const double w = ( d4 - d3 ) / ( ( d4 - d3 ) + ( d5 - d6 ) );
				for ( int d = 0; d < 3; ++d ) q[d] = b[d] + w * ( c[d] - b[d] );
				return sq( q );
			}
			const double denom = 1.0 / ( va + vb + vc );
			const double v2 = vb * denom, w2 = vc * denom;
			for ( int d = 0; d < 3; ++d ) q[d] = a[d] + ab[d] * v2 + ac[d] * w2;
			return sq( q );
		};
		parallelFor( samples, threads, [&]( size_t begin, size_t end )
		{
			for ( size_t s = begin; s < end; ++s )
			{
				const size_t i = s * n / samples;
				const double p[3] = { xyz[3 * i], xyz[3 * i + 1], xyz[3 * i + 2] };
				double best = searchRadius * searchRadius;
				grid.forEachWithin( p[0], p[1], p[2], reach, [&]( uint32_t f, double ) { best = std::min( best, toTriangle( p, f ) ); } );
				dist[s] = std::sqrt( best );
			}
		} );
		std::sort( dist.begin(), dist.end() );
		auto at = [&]( double q ) { return dist[std::min( dist.size() - 1, static_cast<size_t>( q * static_cast<double>( dist.size() ) ) )]; };
		result.sampled    = dist.size();
		result.median     = at( 0.5 );
		result.p90        = at( 0.9 );
		result.p99        = at( 0.99 );
		result.withinNear = static_cast<double>( std::upper_bound( dist.begin(), dist.end(), nearDistance ) - dist.begin() ) / static_cast<double>( dist.size() );
		return result;
	}

	void ColourFromScan( Mesh& mesh, const float* xyz, const unsigned char* rgb, size_t n, double radius, unsigned threads )
	{
		const size_t nv = mesh.vertexCount();
		if ( nv == 0 || n == 0 || !rgb || radius <= 0.0 ) return;
		if ( mesh.rgb.size() != mesh.xyz.size() ) mesh.rgb.assign( mesh.xyz.size(), 200.0f );
		const PointGrid grid( xyz, n, radius );
		const double sigma2 = 0.25 * radius * radius;
		parallelFor( nv, threads, [&]( size_t begin, size_t end )
		{
			for ( size_t i = begin; i < end; ++i )
			{
				double w = 0.0, c[3] = { 0, 0, 0 };
				grid.forEachWithin( mesh.xyz[3 * i], mesh.xyz[3 * i + 1], mesh.xyz[3 * i + 2], radius, [&]( uint32_t j, double d2 )
				{
					const double wj = std::exp( -d2 / sigma2 );
					for ( int d = 0; d < 3; ++d ) c[d] += wj * rgb[3 * j + d];
					w += wj;
				} );
				if ( w < 1e-9 ) continue;
				for ( int d = 0; d < 3; ++d ) mesh.rgb[3 * i + d] = static_cast<float>( c[d] / w );
			}
		} );
	}

	bool BakeTexture( const Mesh& mesh, const float* xyz, const unsigned char* rgb, size_t n, double radius, int maxSize, Texture& texture,
	                  unsigned threads, bool plainWalls )
	{
		texture = Texture();
		const size_t nt = mesh.triangleCount();
		if ( nt == 0 || !rgb || n == 0 || radius <= 0.0 || maxSize < 64 ) return false;

		// ---- the layout: two triangles of about the same size to a square, each square as many texels across as its
		// triangles' size asks for (the same texels per square metre everywhere, so a big flat road or roof is as sharp as
		// a small detail - one size for all smeared the big ones into streaks), squares of 4, 8, 16... 256 texels packed
		// in rows (largest first), the density as high as the picture allows ----
		std::vector<double> area( nt );
		for ( size_t t = 0; t < nt; ++t )
		{
			const float* A = &mesh.xyz[3 * mesh.triangles[3 * t]];
			const float* B = &mesh.xyz[3 * mesh.triangles[3 * t + 1]];
			const float* C = &mesh.xyz[3 * mesh.triangles[3 * t + 2]];
			const double u[3] = { B[0] - A[0], B[1] - A[1], B[2] - A[2] }, v[3] = { C[0] - A[0], C[1] - A[1], C[2] - A[2] };
			const double cx = u[1] * v[2] - u[2] * v[1], cy = u[2] * v[0] - u[0] * v[2], cz = u[0] * v[1] - u[1] * v[0];
			area[t] = 0.5 * std::sqrt( cx * cx + cy * cy + cz * cz );
		}
		std::vector<unsigned> byArea( nt );
		for ( size_t t = 0; t < nt; ++t ) byArea[t] = static_cast<unsigned>( t );
		std::sort( byArea.begin(), byArea.end(), [&]( unsigned a, unsigned b ) { return area[a] > area[b]; } );
		const size_t squares = ( nt + 1 ) / 2; // square q holds byArea[2q] (the upper half) and byArea[2q + 1]
		auto sideFor = [&]( size_t q, double density ) -> int
		{
			// a triangle covers about half its square: side^2 / 2 texels for area x density texels, plus a texel of border
			const double want = std::sqrt( 2.0 * area[byArea[2 * q]] * density ) + 3.0;
			int s = 4;
			while ( s < want && s < 256 ) s *= 2;
			return s;
		};
		const int width = maxSize;
		auto heightFor = [&]( double density ) -> long long
		{
			long long y = 0;
			int x = 0, shelf = 0;
			for ( size_t q = 0; q < squares; ++q )
			{
				const int s = std::min( sideFor( q, density ), width );
				if ( x + s > width ) { y += shelf; x = 0; shelf = 0; }
				if ( shelf == 0 ) shelf = s;
				x += s;
			}
			return y + shelf;
		};
		double totalArea = 0.0;
		for ( double a : area ) totalArea += a;
		// texels per unit of area: from "everything at 4 texels" up, the largest that fits (halving the search)
		double lo = 0.0, hi = std::max( 1e-9, 4.0 * static_cast<double>( width ) * maxSize / std::max( 1e-12, totalArea ) );
		for ( int i = 0; i < 40; ++i )
		{
			const double mid = 0.5 * ( lo + hi );
			if ( heightFor( mid ) <= maxSize ) lo = mid; else hi = mid;
		}
		const double density = lo;
		std::vector<int> squareX( squares ), squareY( squares ), squareSide( squares );
		{
			int x = 0, y = 0, shelf = 0;
			for ( size_t q = 0; q < squares; ++q )
			{
				const int s = std::min( sideFor( q, density ), width );
				if ( x + s > width ) { y += shelf; x = 0; shelf = 0; }
				if ( shelf == 0 ) shelf = s;
				squareX[q] = x; squareY[q] = y; squareSide[q] = s;
				x += s;
			}
			texture.width  = width;
			texture.height = std::max( 4, ( ( y + shelf ) + 3 ) / 4 * 4 );
		}
		if ( texture.height > maxSize ) return false; // (too many triangles for the picture even at 4 texels each)
		std::vector<unsigned> slotOf( nt ); // the square of each triangle, times 2, + 1 for the lower half
		for ( size_t i = 0; i < nt; ++i ) slotOf[byArea[i]] = static_cast<unsigned>( i );
		texture.rgb.assign( static_cast<size_t>( texture.width ) * texture.height * 3, 128 );
		texture.uv.assign( nt * 6, 0.0f );
		const bool   modelColours = mesh.rgb.size() == mesh.xyz.size();
		const PointGrid grid( xyz, n, radius );
		const double sigma2 = 0.25 * radius * radius;
		const double W = texture.width, H = texture.height;

		parallelFor( nt, threads, [&]( size_t begin, size_t end )
		{
			for ( size_t t = begin; t < end; ++t )
			{
				// the square and which half of it (texel space: x to the right, y down, a texel's centre at +0.5)
				const size_t sq    = slotOf[t] / 2;
				const bool   upper = ( slotOf[t] % 2 ) == 0;
				const int    s     = squareSide[sq];
				const double X0 = squareX[sq], Y0 = squareY[sq];
				// the corners: the upper-left half takes the top-left corner, the lower-right half the bottom-right one,
				// a texel in from the square's sides and away from the diagonal
				double P[3][2];
				if ( upper )
				{
					P[0][0] = X0 + 1.0;     P[0][1] = Y0 + 1.0;
					P[1][0] = X0 + s - 2.0; P[1][1] = Y0 + 1.0;
					P[2][0] = X0 + 1.0;     P[2][1] = Y0 + s - 2.0;
				}
				else
				{
					P[0][0] = X0 + s - 1.0; P[0][1] = Y0 + s - 1.0;
					P[1][0] = X0 + 2.0;     P[1][1] = Y0 + s - 1.0;
					P[2][0] = X0 + s - 1.0; P[2][1] = Y0 + 2.0;
				}
				for ( int k = 0; k < 3; ++k )
				{
					texture.uv[6 * t + 2 * k]     = static_cast<float>( P[k][0] / W );
					texture.uv[6 * t + 2 * k + 1] = static_cast<float>( 1.0 - P[k][1] / H );
				}
				const unsigned* T = &mesh.triangles[3 * t];
				const float* V[3] = { &mesh.xyz[3 * T[0]], &mesh.xyz[3 * T[1]], &mesh.xyz[3 * T[2]] };
				// (plainWalls: a wall - steeper than about 65 degrees - keeps the model's own colours, not the scan's nearby points)
				bool wall = false;
				if ( plainWalls && modelColours )
				{
					const double ux = V[1][0] - V[0][0], uy = V[1][1] - V[0][1], uz = V[1][2] - V[0][2];
					const double vx = V[2][0] - V[0][0], vy = V[2][1] - V[0][1], vz = V[2][2] - V[0][2];
					const double nz = ux * vy - uy * vx, len = std::sqrt( ( uy * vz - uz * vy ) * ( uy * vz - uz * vy ) + ( uz * vx - ux * vz ) * ( uz * vx - ux * vz ) + nz * nz );
					wall = len > 0.0 && std::fabs( nz ) < 0.42 * len;
				}
				const double det = ( P[1][1] - P[2][1] ) * ( P[0][0] - P[2][0] ) + ( P[2][0] - P[1][0] ) * ( P[0][1] - P[2][1] );
				if ( std::fabs( det ) < 1e-12 ) continue;
				// the square's texels on this half's side of the diagonal (every texel of the square is one half's, so the
				// border around the triangle - read by smooth sampling and by the smaller pictures of a far view - has
				// the colour of the triangle's nearest edge too)
				const int ix0 = static_cast<int>( X0 ), iy0 = static_cast<int>( Y0 );
				for ( int y = iy0; y < iy0 + s; ++y )
				{
					for ( int x = ix0; x < ix0 + s; ++x )
					{
						const bool mine = ( ( x - ix0 ) + ( y - iy0 ) < s - 1 ) == upper;
						if ( !mine ) continue;
						const double cx = x + 0.5, cy = y + 0.5;
						double b0 = ( ( P[1][1] - P[2][1] ) * ( cx - P[2][0] ) + ( P[2][0] - P[1][0] ) * ( cy - P[2][1] ) ) / det;
						double b1 = ( ( P[2][1] - P[0][1] ) * ( cx - P[2][0] ) + ( P[0][0] - P[2][0] ) * ( cy - P[2][1] ) ) / det;
						double b2 = 1.0 - b0 - b1;
						// outside the triangle: its nearest point (the weights clipped)
						b0 = std::max( 0.0, b0 ); b1 = std::max( 0.0, b1 ); b2 = std::max( 0.0, b2 );
						const double sum = b0 + b1 + b2;
						b0 /= sum; b1 /= sum; b2 /= sum;
						const double px = b0 * V[0][0] + b1 * V[1][0] + b2 * V[2][0];
						const double py = b0 * V[0][1] + b1 * V[1][1] + b2 * V[2][1];
						const double pz = b0 * V[0][2] + b1 * V[1][2] + b2 * V[2][2];
						double w = 0.0, c[3] = { 0, 0, 0 };
						for ( double reach : { radius, 2.0 * radius } )
						{
							if ( wall ) break;
							grid.forEachWithin( px, py, pz, reach, [&]( uint32_t j, double d2 )
							{
								const double wj = std::exp( -d2 / sigma2 );
								for ( int d = 0; d < 3; ++d ) c[d] += wj * rgb[3 * j + d];
								w += wj;
							} );
							if ( w > 1e-12 ) break;
						}
						unsigned char* out = &texture.rgb[( static_cast<size_t>( y ) * texture.width + x ) * 3];
						if ( w > 1e-12 )
						{
							for ( int d = 0; d < 3; ++d ) out[d] = static_cast<unsigned char>( std::min( 255.0, c[d] / w + 0.5 ) );
						}
						else if ( modelColours )
						{
							for ( int d = 0; d < 3; ++d )
								out[d] = static_cast<unsigned char>( std::min( 255.0, b0 * mesh.rgb[3 * T[0] + d] + b1 * mesh.rgb[3 * T[1] + d] + b2 * mesh.rgb[3 * T[2] + d] + 0.5 ) );
						}
					}
				}
			}
		} );
		return true;
	}

	size_t Simplify( Mesh& mesh, double maxError, double maxEdge, double maxColour, size_t targetTriangles )
	{
		const size_t nv = mesh.vertexCount(), nt = mesh.triangleCount();
		if ( nv < 4 || nt < 2 || maxError <= 0.0 )
		{
			return 0;
		}
		const bool haveColours = ( mesh.rgb.size() == mesh.xyz.size() );
		std::vector<double> pos( nv * 3 );
		for ( size_t i = 0; i < nv * 3; ++i ) pos[i] = mesh.xyz[i];
		std::vector<unsigned>& tri = mesh.triangles;

		// ---- the error measure: a quadric per vertex (Garland & Heckbert), the planes of the
		// triangles around it weighted by their area, so cost / weight is the mean squared distance
		// from the planes the vertex stood on. Border edges add a plane square to the surface
		// through the edge, heavily weighted, so the edge of the model keeps its shape ----
		struct Quadric
		{
			double a[10] = { 0 }; // xx xy xz xd yy yz yd zz zd dd
			double w = 0.0;
			void addPlane( double nx, double ny, double nz, double d, double weight )
			{
				a[0] += weight * nx * nx; a[1] += weight * nx * ny; a[2] += weight * nx * nz; a[3] += weight * nx * d;
				a[4] += weight * ny * ny; a[5] += weight * ny * nz; a[6] += weight * ny * d;
				a[7] += weight * nz * nz; a[8] += weight * nz * d; a[9] += weight * d * d;
				w += weight;
			}
			void add( const Quadric& q ) { for ( int k = 0; k < 10; ++k ) a[k] += q.a[k]; w += q.w; }
			double at( const double* p ) const
			{
				const double x = p[0], y = p[1], z = p[2];
				return a[0] * x * x + 2 * a[1] * x * y + 2 * a[2] * x * z + 2 * a[3] * x + a[4] * y * y + 2 * a[5] * y * z + 2 * a[6] * y
				       + a[7] * z * z + 2 * a[8] * z + a[9];
			}
		};
		std::vector<Quadric> Q( nv );
		auto normalOf = [&]( size_t t, double* nrm, double& area ) -> bool
		{
			const double* A = &pos[3 * tri[3 * t]];
			const double* B = &pos[3 * tri[3 * t + 1]];
			const double* C = &pos[3 * tri[3 * t + 2]];
			const double u[3] = { B[0] - A[0], B[1] - A[1], B[2] - A[2] }, v[3] = { C[0] - A[0], C[1] - A[1], C[2] - A[2] };
			nrm[0] = u[1] * v[2] - u[2] * v[1]; nrm[1] = u[2] * v[0] - u[0] * v[2]; nrm[2] = u[0] * v[1] - u[1] * v[0];
			const double len = std::sqrt( nrm[0] * nrm[0] + nrm[1] * nrm[1] + nrm[2] * nrm[2] );
			area = 0.5 * len;
			if ( len <= 0.0 ) return false;
			nrm[0] /= len; nrm[1] /= len; nrm[2] /= len;
			return true;
		};
		// edges: (low, high, triangle), sorted, to find the border ones
		std::vector<std::pair<uint64_t, unsigned>> edges;
		edges.reserve( nt * 3 );
		for ( size_t t = 0; t < nt; ++t )
		{
			double nrm[3], area;
			if ( normalOf( t, nrm, area ) )
			{
				const double* A = &pos[3 * tri[3 * t]];
				const double  d = -( nrm[0] * A[0] + nrm[1] * A[1] + nrm[2] * A[2] );
				for ( int k = 0; k < 3; ++k ) Q[tri[3 * t + k]].addPlane( nrm[0], nrm[1], nrm[2], d, area );
			}
			for ( int k = 0; k < 3; ++k )
			{
				const uint64_t a = tri[3 * t + k], b = tri[3 * t + ( k + 1 ) % 3];
				edges.push_back( { std::min( a, b ) << 32 | std::max( a, b ), static_cast<unsigned>( t ) } );
			}
		}
		sortOnAllCores( edges.begin(), edges.end() ); // (pairs of plain numbers: one sorted order)
		std::vector<unsigned char> border( nv, 0 );
		for ( size_t i = 0; i < edges.size(); )
		{
			size_t j = i + 1;
			while ( j < edges.size() && edges[j].first == edges[i].first ) ++j;
			if ( j - i == 1 )
			{
				// a border edge: a plane through it, square to its triangle
				const unsigned a = static_cast<unsigned>( edges[i].first >> 32 ), b = static_cast<unsigned>( edges[i].first & 0xffffffffu );
				double nrm[3], area;
				if ( normalOf( edges[i].second, nrm, area ) )
				{
					const double* A = &pos[3 * a];
					const double* B = &pos[3 * b];
					double e[3] = { B[0] - A[0], B[1] - A[1], B[2] - A[2] };
					double p[3] = { e[1] * nrm[2] - e[2] * nrm[1], e[2] * nrm[0] - e[0] * nrm[2], e[0] * nrm[1] - e[1] * nrm[0] };
					const double len = std::sqrt( p[0] * p[0] + p[1] * p[1] + p[2] * p[2] );
					if ( len > 0.0 )
					{
						p[0] /= len; p[1] /= len; p[2] /= len;
						const double d = -( p[0] * A[0] + p[1] * A[1] + p[2] * A[2] );
						const double weight = 10.0 * ( e[0] * e[0] + e[1] * e[1] + e[2] * e[2] );
						Q[a].addPlane( p[0], p[1], p[2], d, weight );
						Q[b].addPlane( p[0], p[1], p[2], d, weight );
					}
				}
				border[a] = border[b] = 1;
			}
			i = j;
		}

		// ---- the triangles around each vertex ----
		std::vector<std::vector<unsigned>> around( nv );
		for ( size_t t = 0; t < nt; ++t )
			for ( int k = 0; k < 3; ++k ) around[tri[3 * t + k]].push_back( static_cast<unsigned>( t ) );
		std::vector<unsigned char> triGone( nt, 0 ), vertGone( nv, 0 );
		std::vector<unsigned>      version( nv, 0 );

		// ---- where the two ends of an edge would meet, and what it costs ----
		const double maxEdge2 = ( maxEdge > 0.0 ) ? maxEdge * maxEdge : std::numeric_limits<double>::max();
		auto place = [&]( unsigned a, unsigned b, double* p ) -> double
		{
			Quadric q = Q[a];
			q.add( Q[b] );
			// minimise: solve the 3 x 3 system; when it is (nearly) singular - a flat piece, a straight
			// crease - take the best of the ends and the middle
			const double m[3][3] = { { q.a[0], q.a[1], q.a[2] }, { q.a[1], q.a[4], q.a[5] }, { q.a[2], q.a[5], q.a[7] } };
			const double r[3] = { -q.a[3], -q.a[6], -q.a[8] };
			const double det = m[0][0] * ( m[1][1] * m[2][2] - m[1][2] * m[2][1] ) - m[0][1] * ( m[1][0] * m[2][2] - m[1][2] * m[2][0] )
			                   + m[0][2] * ( m[1][0] * m[2][1] - m[1][1] * m[2][0] );
			const double scale = std::fabs( m[0][0] * m[1][1] * m[2][2] ) + 1e-300;
			const double* A = &pos[3 * a];
			const double* B = &pos[3 * b];
			double best = std::numeric_limits<double>::max();
			if ( std::fabs( det ) > 1e-9 * scale )
			{
				double s[3];
				s[0] = ( r[0] * ( m[1][1] * m[2][2] - m[1][2] * m[2][1] ) - m[0][1] * ( r[1] * m[2][2] - m[1][2] * r[2] ) + m[0][2] * ( r[1] * m[2][1] - m[1][1] * r[2] ) ) / det;
				s[1] = ( m[0][0] * ( r[1] * m[2][2] - m[1][2] * r[2] ) - r[0] * ( m[1][0] * m[2][2] - m[1][2] * m[2][0] ) + m[0][2] * ( m[1][0] * r[2] - r[1] * m[2][0] ) ) / det;
				s[2] = ( m[0][0] * ( m[1][1] * r[2] - r[1] * m[2][1] ) - m[0][1] * ( m[1][0] * r[2] - r[1] * m[2][0] ) + r[0] * ( m[1][0] * m[2][1] - m[1][1] * m[2][0] ) ) / det;
				// only near the edge: far off it the solution is an artefact of a nearly flat quadric
				const double e2 = ( B[0] - A[0] ) * ( B[0] - A[0] ) + ( B[1] - A[1] ) * ( B[1] - A[1] ) + ( B[2] - A[2] ) * ( B[2] - A[2] );
				const double mid[3] = { ( A[0] + B[0] ) / 2, ( A[1] + B[1] ) / 2, ( A[2] + B[2] ) / 2 };
				const double off = ( s[0] - mid[0] ) * ( s[0] - mid[0] ) + ( s[1] - mid[1] ) * ( s[1] - mid[1] ) + ( s[2] - mid[2] ) * ( s[2] - mid[2] );
				if ( off <= e2 )
				{
					best = q.at( s );
					p[0] = s[0]; p[1] = s[1]; p[2] = s[2];
				}
			}
			const double mid[3] = { ( A[0] + B[0] ) / 2, ( A[1] + B[1] ) / 2, ( A[2] + B[2] ) / 2 };
			const double* ends[3] = { A, B, mid };
			for ( const double* c : ends )
			{
				const double v = q.at( c );
				if ( v < best ) { best = v; p[0] = c[0]; p[1] = c[1]; p[2] = c[2]; }
			}
			return std::max( 0.0, best ) / std::max( 1e-300, q.w );
		};
		struct Candidate
		{
			double   cost;
			unsigned a, b, va, vb;
			bool operator<( const Candidate& o ) const { return cost > o.cost; } // smallest first
		};
		std::priority_queue<Candidate> heap;
		const double limit = maxError * maxError;
		auto consider = [&]( unsigned a, unsigned b )
		{
			const double* A = &pos[3 * a];
			const double* B = &pos[3 * b];
			const double e2 = ( B[0] - A[0] ) * ( B[0] - A[0] ) + ( B[1] - A[1] ) * ( B[1] - A[1] ) + ( B[2] - A[2] ) * ( B[2] - A[2] );
			if ( e2 > maxEdge2 ) return;
			if ( haveColours && maxColour > 0.0 )
			{
				// colour detail stays: only ends of (nearly) the same colour meet
				const float* ca = &mesh.rgb[3 * a];
				const float* cb = &mesh.rgb[3 * b];
				if ( std::fabs( ca[0] - cb[0] ) + std::fabs( ca[1] - cb[1] ) + std::fabs( ca[2] - cb[2] ) > 3.0 * maxColour ) return;
			}
			double p[3];
			const double cost = place( a, b, p );
			if ( cost <= limit ) heap.push( { cost, a, b, version[a], version[b] } );
		};
		// every edge's cost at the start, worked out on all the cores (millions of edges on a big tile: most of this step
		// was here), then queued one by one in the same order as before - the same queue, the same model (28 Oct 2026)
		{
			std::vector<uint64_t> unique;
			unique.reserve( edges.size() / 2 + 1 );
			for ( size_t i = 0; i < edges.size(); )
			{
				size_t j = i + 1;
				while ( j < edges.size() && edges[j].first == edges[i].first ) ++j;
				unique.push_back( edges[i].first );
				i = j;
			}
			edges.clear();
			edges.shrink_to_fit();
			std::vector<double> costs( unique.size(), -1.0 ); // (-1: not a candidate)
			auto cost = [&]( size_t from, size_t to )
			{
				for ( size_t i = from; i < to; ++i )
				{
					const unsigned a = static_cast<unsigned>( unique[i] >> 32 ), b = static_cast<unsigned>( unique[i] & 0xffffffffu );
					const double* A = &pos[3 * a];
					const double* B = &pos[3 * b];
					const double e2 = ( B[0] - A[0] ) * ( B[0] - A[0] ) + ( B[1] - A[1] ) * ( B[1] - A[1] ) + ( B[2] - A[2] ) * ( B[2] - A[2] );
					if ( e2 > maxEdge2 ) continue;
					if ( haveColours && maxColour > 0.0 )
					{
						const float* ca = &mesh.rgb[3 * a];
						const float* cb = &mesh.rgb[3 * b];
						if ( std::fabs( ca[0] - cb[0] ) + std::fabs( ca[1] - cb[1] ) + std::fabs( ca[2] - cb[2] ) > 3.0 * maxColour ) continue;
					}
					double p[3];
					costs[i] = place( a, b, p );
				}
			};
			const unsigned threads = std::max( 1u, std::min( 16u, std::thread::hardware_concurrency() ) );
			if ( threads == 1 || unique.size() < 100000 ) cost( 0, unique.size() );
			else
			{
				std::vector<std::thread> workers;
				const size_t chunk = ( unique.size() + threads - 1 ) / threads;
				for ( unsigned w = 0; w < threads; ++w )
				{
					const size_t from = w * chunk, to = std::min( unique.size(), from + chunk );
					if ( from < to ) workers.emplace_back( cost, from, to );
				}
				for ( std::thread& w : workers ) w.join();
			}
			for ( size_t i = 0; i < unique.size(); ++i )
				if ( costs[i] >= 0.0 && costs[i] <= limit )
				{
					const unsigned a = static_cast<unsigned>( unique[i] >> 32 ), b = static_cast<unsigned>( unique[i] & 0xffffffffu );
					heap.push( { costs[i], a, b, version[a], version[b] } );
				}
		}

		// ---- collapse the cheapest edges first ----
		std::vector<unsigned> ringA, ringB;
		auto neighbours = [&]( unsigned v, std::vector<unsigned>& out )
		{
			out.clear();
			for ( unsigned t : around[v] )
			{
				if ( triGone[t] ) continue;
				for ( int k = 0; k < 3; ++k )
				{
					const unsigned w = tri[3 * t + k];
					if ( w != v ) out.push_back( w );
				}
			}
			std::sort( out.begin(), out.end() );
			out.erase( std::unique( out.begin(), out.end() ), out.end() );
		};
		size_t removed = 0;
		while ( !heap.empty() )
		{
			if ( targetTriangles > 0 && nt - removed <= targetTriangles ) break; // light enough
			const Candidate c = heap.top();
			heap.pop();
			if ( vertGone[c.a] || vertGone[c.b] || version[c.a] != c.va || version[c.b] != c.vb ) continue;
			const unsigned a = c.a, b = c.b;
			// a border vertex only moves along the border: two border ends must share a border edge
			// (checked below by the link condition); a border and an inner vertex meet at the border one
			double p[3];
			const double cost = place( a, b, p );
			if ( cost > limit ) continue;
			// the link condition: the two ends share exactly the neighbours opposite the edge, so the
			// surface stays a clean sheet (no pinches, no folded fins)
			neighbours( a, ringA );
			neighbours( b, ringB );
			size_t shared = 0, edgeTris = 0;
			{
				size_t i = 0, j = 0;
				while ( i < ringA.size() && j < ringB.size() )
				{
					if ( ringA[i] < ringB[j] ) ++i;
					else if ( ringB[j] < ringA[i] ) ++j;
					else { ++shared; ++i; ++j; }
				}
			}
			for ( unsigned t : around[a] )
			{
				if ( triGone[t] ) continue;
				const unsigned* T = &tri[3 * t];
				if ( T[0] == b || T[1] == b || T[2] == b ) ++edgeTris;
			}
			if ( edgeTris == 0 || shared != edgeTris ) continue;
			if ( border[a] && border[b] && edgeTris != 1 ) continue; // two borders joined across the inside
			if ( border[a] != border[b] )
			{
				// keep the border where it is
				const unsigned keep = border[a] ? a : b;
				p[0] = pos[3 * keep]; p[1] = pos[3 * keep + 1]; p[2] = pos[3 * keep + 2];
				Quadric q = Q[a]; q.add( Q[b] );
				if ( q.at( p ) / std::max( 1e-300, q.w ) > limit ) continue;
			}
			// no triangle may turn over or collapse to a sliver
			bool ok = true;
			for ( unsigned v : { a, b } )
			{
				for ( unsigned t : around[v] )
				{
					if ( triGone[t] || !ok ) continue;
					const unsigned* T = &tri[3 * t];
					if ( ( T[0] == a || T[1] == a || T[2] == a ) && ( T[0] == b || T[1] == b || T[2] == b ) ) continue; // goes away
					double before[3], after[3], area0, area1;
					if ( !normalOf( t, before, area0 ) ) continue;
					double saved[3] = { pos[3 * v], pos[3 * v + 1], pos[3 * v + 2] };
					pos[3 * v] = p[0]; pos[3 * v + 1] = p[1]; pos[3 * v + 2] = p[2];
					const bool fine = normalOf( t, after, area1 );
					pos[3 * v] = saved[0]; pos[3 * v + 1] = saved[1]; pos[3 * v + 2] = saved[2];
					if ( !fine || before[0] * after[0] + before[1] * after[1] + before[2] * after[2] < 0.5 ) ok = false;
				}
			}
			if ( !ok ) continue;

			// collapse b into a
			pos[3 * a] = p[0]; pos[3 * a + 1] = p[1]; pos[3 * a + 2] = p[2];
			Q[a].add( Q[b] );
			border[a] = border[a] | border[b];
			if ( haveColours )
				for ( int k = 0; k < 3; ++k ) mesh.rgb[3 * a + k] = 0.5f * ( mesh.rgb[3 * a + k] + mesh.rgb[3 * b + k] );
			for ( unsigned t : around[b] )
			{
				if ( triGone[t] ) continue;
				unsigned* T = &tri[3 * t];
				if ( T[0] == a || T[1] == a || T[2] == a ) { triGone[t] = 1; ++removed; continue; }
				for ( int k = 0; k < 3; ++k ) if ( T[k] == b ) T[k] = a;
				around[a].push_back( t );
			}
			{
				std::vector<unsigned> kept;
				for ( unsigned t : around[a] ) if ( !triGone[t] ) kept.push_back( t );
				std::sort( kept.begin(), kept.end() );
				kept.erase( std::unique( kept.begin(), kept.end() ), kept.end() );
				around[a].swap( kept );
			}
			std::vector<unsigned>().swap( around[b] );
			vertGone[b] = 1;
			// only the edges at the moved vertex change cost (the others keep their ends and
			// quadrics; whether they would fold a triangle is checked when they come up)
			++version[a];
			neighbours( a, ringA );
			for ( unsigned w : ringA ) consider( a, w );
		}

		// ---- the mesh without the removed triangles and vertices ----
		std::vector<unsigned> newIndex( nv, std::numeric_limits<unsigned>::max() );
		Mesh out;
		for ( size_t t = 0; t < nt; ++t )
		{
			if ( triGone[t] ) continue;
			for ( int k = 0; k < 3; ++k )
			{
				const unsigned v = tri[3 * t + k];
				if ( newIndex[v] == std::numeric_limits<unsigned>::max() )
				{
					newIndex[v] = static_cast<unsigned>( out.xyz.size() / 3 );
					for ( int c = 0; c < 3; ++c ) out.xyz.push_back( static_cast<float>( pos[3 * v + c] ) );
					if ( haveColours ) for ( int c = 0; c < 3; ++c ) out.rgb.push_back( mesh.rgb[3 * v + c] );
				}
				out.triangles.push_back( newIndex[v] );
			}
		}
		mesh = std::move( out );
		return removed;
	}

	bool BuildModel( const float* xyz, const unsigned char* rgb, const float* normals, size_t n, const BuildOptions& options,
	                 Mesh& model, BuildReport& report, std::string& error, const std::function<void( int )>& stage )
	{
		model  = Mesh();
		report = BuildReport();
		auto step = [&]( int k ) { if ( stage ) stage( k ); };
		if ( n < 100 )
		{
			error = "Too few points to make a model from.";
			return false;
		}
		const double metre = ( options.metre > 0.0 ) ? options.metre : 1.0;
		// the settings of each detail level (tested on BUILDING_ROOF_3D and a Paris street scan)
		// (update 45: medium goes a level finer - on the Paris scan 97.6% of the points within 2 cm of
		// the model instead of 93% - and the flat, evenly coloured parts are then made lighter, so it
		// ends with no more triangles than before)
		size_t maxPoints       = 2500000;
		double cellsPerSpacing = 1.0;   // the surface's finest cells, in scan spacings
		int    maxDepth        = 12;
		double lighter         = 0.003; // metres: how far flat parts may move when made lighter (0 = not)
		double colourStep      = 2.0;   // and how much the colours of two merged corners may differ (0..255)
		if ( options.detail <= 0 ) { maxPoints = 1000000; cellsPerSpacing = 1.5; maxDepth = 10; lighter = 0.005; colourStep = 6.0; }
		else if ( options.detail >= 2 ) { maxPoints = 5000000; maxDepth = 12; lighter = 0.0; } // every triangle kept
		if ( options.maxPoints > 0 ) maxPoints = std::min( maxPoints, std::max<size_t>( 100000, options.maxPoints ) );
		report.pointLimit = maxPoints;

		// 1. the scan's own spacing (repeated points counted once), then one averaged point per
		//    small cube. Every distance below is in 'unit': that cube or the scan's spacing,
		//    whichever is larger
		step( 1 );
		report.spacing = TypicalSpacing( xyz, n, 0.25 * metre );
		if ( report.spacing <= 0.0 ) report.spacing = TypicalSpacing( xyz, n, 2.5 * metre ); // a sparse (airborne) scan
		const double finestCell = std::max( 0.02 * metre, 0.5 * report.spacing );
		// (a cube given from outside - the tiled build's - is kept unless this tile is too dense for the point limit)
		report.cell = ThinningCell( xyz, n, maxPoints, options.cell > 0.0 ? std::max( options.cell, finestCell ) : finestCell );
		report.limited = report.cell > 1.0001 * finestCell; // the point limit made the cubes larger
		report.unit = std::max( report.cell, report.spacing );
		Points points = Thin( xyz, rgb, normals, n, report.cell );
		report.thinned     = points.size();
		report.scanNormals = !points.normal.empty();
		// 2. which way each bit of surface faces
		if ( points.normal.empty() )
		{
			step( 2 );
			if ( !EstimateNormals( points, 4.0 * report.unit, 30, options.threads ) )
			{
				error = "Could not work out which way the surfaces face (too few points).";
				return false;
			}
		}
		// 3. the surface, keeping tightly to the points
		step( 3 );
		SurfaceSettings surface;
		surface.depth          = std::min( maxDepth, DepthFor( points, cellsPerSpacing * report.unit ) );
		surface.pointWeight    = 32.0f;
		surface.samplesPerNode = 1.5f;
		surface.threads        = options.threads;
		report.depth           = surface.depth;
		report.surfaceCell     = CellSizeAt( points, surface.depth );
		if ( !Reconstruct( points, surface, model, error ) ) return false;
		// 4. cut back to the scan, specks dropped
		step( 4 );
		report.trimDistance = std::max( 2.0 * report.unit, 0.10 * metre );
		// (small holes - ground under a tree, a bit of wall the scanner did not see - kept closed with the smooth surface drawn
		// there: up to 10 m2 and 8 m across; and loose specks dropped up to 3,000 triangles on a big model)
		report.trimmed      = TrimToScan( model, xyz, n, report.trimDistance, options.threads, options.holeArea * metre * metre, options.holeSpan * metre,
		                                  &report.holesClosed, options.countBox );
		report.specks       = RemoveSmallPieces( model, std::max<size_t>( 100, std::min<size_t>( 3000, model.triangleCount() / 2000 ) ) );
		if ( model.triangleCount() == 0 )
		{
			error = "Nothing was left of the surface after trimming it to the scan.";
			return false;
		}
		// 5. (asked for) the scanner's noise out of flat surfaces
		if ( options.smooth )
		{
			step( 5 );
			SmoothNoise( model, 3.0 * report.unit, 0.008 * metre, 2, options.threads );
		}
		// 6. colours from the scan itself
		if ( rgb )
		{
			step( 6 );
			ColourFromScan( model, xyz, rgb, n, report.unit, options.threads );
		}
		// (the small holes still open - a bit of wall or ground the scanner did not see, gaps in a tree's crown - closed with
		// a smooth patch in the colours round it, up to 8 m across)
		report.holesClosed += FillSmallHoles( model, std::max( 8.0, options.holeSpan ) * metre, options.holeSpan > 8.0 ? 20000 : 3000, options.countBox );
		// 7. flat, evenly coloured parts made lighter: fewer triangles, the shape and colours kept
		step( 7 );
		if ( lighter > 0.0 )
		{
			report.simplifyError = lighter * metre;
			if ( options.simplifyLater )
			{
				report.simplifyEdge   = 25.0 * report.unit;
				report.simplifyColour = rgb ? colourStep : 0.0;
			}
			else report.simplified = Simplify( model, report.simplifyError, 25.0 * report.unit, rgb ? colourStep : 0.0 );
		}
		// 8. how closely it follows the scan
		if ( options.check )
		{
			step( 8 );
			report.deviation = MeasureDeviation( model, xyz, n, 50000, 0.5 * metre, 0.02 * metre, options.threads );
		}
		return true;
	}

	ScanLook LookAtScan( const float* xyz, size_t n, double metre )
	{
		ScanLook look;
		if ( n < 100 || metre <= 0.0 ) return look;
		float lo[3] = { FLT_MAX, FLT_MAX, FLT_MAX }, hi[3] = { -FLT_MAX, -FLT_MAX, -FLT_MAX };
		for ( size_t i = 0; i < n; ++i )
			for ( int d = 0; d < 3; ++d ) { lo[d] = std::min( lo[d], xyz[3 * i + d] ); hi[d] = std::max( hi[d], xyz[3 * i + d] ); }
		// 1 m cells (larger on a huge site: at most about 20 million)
		const double area = std::max( 1e-9, double( hi[0] - lo[0] ) * double( hi[1] - lo[1] ) );
		const double cell = std::max( metre, std::sqrt( area / 2.0e7 ) );
		const int64_t nx = static_cast<int64_t>( ( hi[0] - lo[0] ) / cell ) + 1, ny = static_cast<int64_t>( ( hi[1] - lo[1] ) / cell ) + 1;
		const size_t cells = static_cast<size_t>( nx * ny );
		auto cellOf = [&]( size_t i ) -> size_t
		{
			const int64_t x = std::min<int64_t>( nx - 1, static_cast<int64_t>( ( xyz[3 * i] - lo[0] ) / cell ) );
			const int64_t y = std::min<int64_t>( ny - 1, static_cast<int64_t>( ( xyz[3 * i + 1] - lo[1] ) / cell ) );
			return static_cast<size_t>( y * nx + x );
		};
		// each cell's heights, sorted
		std::vector<uint32_t> start( cells + 1, 0 );
		for ( size_t i = 0; i < n; ++i ) ++start[cellOf( i ) + 1];
		for ( size_t c = 0; c < cells; ++c ) start[c + 1] += start[c];
		std::vector<float> z( n );
		{
			std::vector<uint32_t> at( start.begin(), start.end() - 1 );
			for ( size_t i = 0; i < n; ++i ) z[at[cellOf( i )]++] = xyz[3 * i + 2];
		}
		size_t occupied = 0;
		for ( size_t c = 0; c < cells; ++c )
		{
			if ( start[c + 1] == start[c] ) continue;
			++occupied;
			std::sort( z.begin() + start[c], z.begin() + start[c + 1] );
		}
		look.density = double( n ) / std::max( 1.0, double( occupied ) * cell * cell / ( metre * metre ) );
		// the steps of 3 m or more between neighbouring cells: any point on the wall between them (1 m clear of both ends)?
		const float step = static_cast<float>( 3.0 * metre ), clear = static_cast<float>( metre );
		auto between = [&]( size_t c, float a, float b )
		{
			const auto first = z.begin() + start[c], last = z.begin() + start[c + 1];
			const auto it = std::upper_bound( first, last, a );
			return it != last && *it < b;
		};
		size_t steps = 0, seen = 0;
		for ( int64_t y = 0; y < ny; ++y )
			for ( int64_t x = 0; x < nx; ++x )
			{
				const size_t c = static_cast<size_t>( y * nx + x );
				if ( start[c + 1] == start[c] ) continue;
				for ( int k = 0; k < 2; ++k )
				{
					if ( ( k == 0 && x + 1 >= nx ) || ( k == 1 && y + 1 >= ny ) ) continue;
					const size_t d = k == 0 ? c + 1 : c + static_cast<size_t>( nx );
					if ( start[d + 1] == start[d] ) continue;
					const float tc = z[start[c + 1] - 1], td = z[start[d + 1] - 1];
					const float top = std::max( tc, td ), low = std::min( tc, td );
					if ( top - low < step ) continue;
					++steps;
					if ( between( c, low + clear, top - clear ) || between( d, low + clear, top - clear ) ) ++seen;
				}
			}
		look.steps     = steps;
		look.wallShare = steps ? double( seen ) / double( steps ) : 0.0;
		return look;
	}

	bool BuildSurface25D( const float* xyz, const unsigned char* rgb, const unsigned char* classes, size_t n, const BuildOptions& options,
	                      Mesh& model, BuildReport& report, std::string& error, const std::function<void( int )>& stage )
	{
		model  = Mesh();
		report = BuildReport();
		report.surface25D = true;
		auto stepTo = [&]( int k ) { if ( stage ) stage( k ); };
		if ( n < 100 )
		{
			error = "Too few points to make a model from.";
			return false;
		}
		const double metre = ( options.metre > 0.0 ) ? options.metre : 1.0;
		// the detail: cells of 1.5 scan spacings (low 2.5, high 1), and how far flat parts may move when made lighter
		double perSpacing = 1.5, lighter = 0.003, colourStep = 2.0;
		if ( options.detail <= 0 )      { perSpacing = 2.5; lighter = 0.005; colourStep = 6.0; }
		else if ( options.detail >= 2 ) { perSpacing = 1.0; lighter = 0.0; }

		// 1. the scan's spacing, and the grid
		stepTo( 1 );
		report.spacing = TypicalSpacing( xyz, n, 0.25 * metre );
		if ( report.spacing <= 0.0 ) report.spacing = TypicalSpacing( xyz, n, 2.5 * metre );
		if ( report.spacing <= 0.0 ) report.spacing = 0.5 * metre;
		float lo[3] = { FLT_MAX, FLT_MAX, FLT_MAX }, hi[3] = { -FLT_MAX, -FLT_MAX, -FLT_MAX };
		for ( size_t i = 0; i < n; ++i )
			for ( int d = 0; d < 3; ++d ) { lo[d] = std::min( lo[d], xyz[3 * i + d] ); hi[d] = std::max( hi[d], xyz[3 * i + d] ); }
		const double area = std::max( 1e-9, double( hi[0] - lo[0] ) * double( hi[1] - lo[1] ) );
		const double cell = std::max( { 0.1 * metre, perSpacing * report.spacing, std::sqrt( area / 8.0e6 ) } ); // (at most about 8 M cells)
		report.cell = report.unit = report.surfaceCell = cell;
		const int64_t nx = static_cast<int64_t>( ( hi[0] - lo[0] ) / cell ) + 2, ny = static_cast<int64_t>( ( hi[1] - lo[1] ) / cell ) + 2;
		const size_t cells = static_cast<size_t>( nx * ny );

		// 2. each cell's top, and the colour of the points near the top (the roof's, the ground's, a crown's)
		stepTo( 3 );
		std::vector<float>    top( cells, -FLT_MAX ), bottom( cells, FLT_MAX );
		std::vector<uint32_t> count( cells, 0 );
		auto cellOf = [&]( size_t i ) -> size_t
		{
			const int64_t x = static_cast<int64_t>( ( xyz[3 * i] - lo[0] ) / cell ), y = static_cast<int64_t>( ( xyz[3 * i + 1] - lo[1] ) / cell );
			return static_cast<size_t>( y * nx + x );
		};
		for ( size_t i = 0; i < n; ++i )
		{
			const size_t c = cellOf( i );
			top[c]    = std::max( top[c], xyz[3 * i + 2] );
			bottom[c] = std::min( bottom[c], xyz[3 * i + 2] );
			++count[c];
		}
		// (the laser comes back from the top of a crown and from lower down in it, and the ground under it: points 1.5 m or
		// more apart in a cell - one of the signs of a tree, below)
		std::vector<unsigned char> layered( cells, 0 );
		{
			const float spread = static_cast<float>( 1.5 * metre );
			for ( size_t c = 0; c < cells; ++c ) layered[c] = count[c] > 1 && top[c] - bottom[c] >= spread;
		}
		// the height: the average of the points near the top (the highest alone made roofs and crowns ragged), their colour too
		// (and with the file's classes: how many of them are leaves, how many a building)
		std::vector<float>    colour( rgb ? 3 * cells : 0, 0.0f );
		std::vector<uint32_t> leafy, built;
		{
			const float band = static_cast<float>( std::max( 0.3 * metre, 1.5 * report.spacing ) );
			std::vector<uint32_t> near( cells, 0 );
			std::vector<double>   sumZ( cells, 0.0 );
			if ( classes ) { leafy.assign( cells, 0 ); built.assign( cells, 0 ); }
			for ( size_t i = 0; i < n; ++i )
			{
				const size_t c = cellOf( i );
				if ( xyz[3 * i + 2] < top[c] - band ) continue;
				sumZ[c] += xyz[3 * i + 2];
				if ( classes )
				{
					if ( classes[i] >= 3 && classes[i] <= 5 ) ++leafy[c];
					else if ( classes[i] == 6 )            ++built[c];
				}
				if ( rgb ) for ( int d = 0; d < 3; ++d ) colour[3 * c + d] += rgb[3 * i + d];
				++near[c];
			}
			for ( size_t c = 0; c < cells; ++c )
			{
				if ( !near[c] ) continue;
				top[c] = static_cast<float>( sumZ[c] / near[c] );
				if ( rgb ) for ( int d = 0; d < 3; ++d ) colour[3 * c + d] /= float( near[c] );
			}
		}
		// the trees: a patch of layered cells (most of the nine round a cell - a roof edge is a line of them, not a patch),
		// or a cell 1.5 m or more above the ground near it that is green at the top (a hedge, a crown's edge); then the
		// cells beside them standing above the ground too. Their heights are smoothed into crowns below, and their sides
		// keep the leaves' colours (grey walls round the crowns and along the hedges looked like rocks)
		std::vector<unsigned char> tree( cells, 0 );
		std::vector<float>         ground; // (the ground near each cell, for the crowns' rounded edges too)
		{
			// the ground near each cell: the lowest point within about 5 m (rows, then columns) - the laser reaches the ground
			// under the trees, so a dense group of them has its ground too (with the lowest top, it had none and stayed spiky)
			const int r = std::max( 1, static_cast<int>( std::lround( 5.0 * metre / cell ) ) );
			std::vector<float> rowMin( cells, FLT_MAX );
			ground.assign( cells, FLT_MAX );
			for ( int64_t y = 0; y < ny; ++y )
				for ( int64_t x = 0; x < nx; ++x )
				{
					float m = FLT_MAX;
					for ( int64_t k = std::max<int64_t>( 0, x - r ); k <= std::min<int64_t>( nx - 1, x + r ); ++k )
						m = std::min( m, bottom[static_cast<size_t>( y * nx + k )] );
					rowMin[static_cast<size_t>( y * nx + x )] = m;
				}
			for ( int64_t y = 0; y < ny; ++y )
				for ( int64_t x = 0; x < nx; ++x )
				{
					float m = FLT_MAX;
					for ( int64_t k = std::max<int64_t>( 0, y - r ); k <= std::min<int64_t>( ny - 1, y + r ); ++k ) m = std::min( m, rowMin[static_cast<size_t>( k * nx + x )] );
					ground[static_cast<size_t>( y * nx + x )] = m;
				}
			const float tall = static_cast<float>( 1.5 * metre );
			auto standing = [&]( size_t c ) { return top[c] > -FLT_MAX && ground[c] < FLT_MAX && top[c] - ground[c] >= tall; };
			// (green: clearly - a roof edge with the grass under its eaves mixed in is only a little; greenish: leaves in shade)
			auto green     = [&]( size_t c ) { return rgb && colour[3 * c + 1] > colour[3 * c] + 12.0f && colour[3 * c + 1] > colour[3 * c + 2] + 8.0f; };
			auto greenish  = [&]( size_t c ) { return !rgb || ( colour[3 * c + 1] >= colour[3 * c] && colour[3 * c + 1] >= colour[3 * c + 2] ); };
			const bool byClass = classes && std::any_of( leafy.begin(), leafy.end(), []( uint32_t v ) { return v > 0; } );
			for ( int64_t y = 1; y + 1 < ny; ++y )
				for ( int64_t x = 1; x + 1 < nx; ++x )
				{
					const size_t c = static_cast<size_t>( y * nx + x );
					if ( byClass )
					{
						// the file says: more of the points at the top are leaves than a building's
						tree[c] = ( standing( c ) && leafy[c] > built[c] ) ? 1 : 0;
						continue;
					}
					int k = 0;
					for ( int dy = -1; dy <= 1; ++dy )
						for ( int dx = -1; dx <= 1; ++dx ) k += layered[static_cast<size_t>( ( y + dy ) * nx + x + dx )];
					tree[c] = ( ( k >= 5 && greenish( c ) ) || ( green( c ) && standing( c ) ) ) ? 1 : 0;
				}
			for ( int pass = 0; pass < 2; ++pass )
			{
				std::vector<unsigned char> grown( tree );
				for ( int64_t y = 1; y + 1 < ny; ++y )
					for ( int64_t x = 1; x + 1 < nx; ++x )
					{
						const size_t c = static_cast<size_t>( y * nx + x );
						if ( tree[c] || !standing( c ) || !greenish( c ) || ( byClass && built[c] > leafy[c] ) ) continue; // (not into a roof)
						for ( int dy = -1; dy <= 1 && !grown[c]; ++dy )
							for ( int dx = -1; dx <= 1; ++dx )
								if ( tree[static_cast<size_t>( ( y + dy ) * nx + x + dx )] ) { grown[c] = 1; break; }
					}
				tree.swap( grown );
			}
		}
		auto filled = [&]( int64_t x, int64_t y ) { return x >= 0 && y >= 0 && x < nx && y < ny && top[static_cast<size_t>( y * nx + x )] > -FLT_MAX; };
		for ( size_t c = 0; c < cells; ++c ) report.thinned += count[c] ? 1 : 0;

		// lone spikes - a cell 2 m or more above all its scanned neighbours, from a point or two (a bird, a stray return) -
		// brought down to the highest of them (a mast or a chimney has more points)
		{
			const float rise = static_cast<float>( 2.0 * metre );
			std::vector<float> lowered;
			std::vector<size_t> where;
			for ( int64_t y = 0; y < ny; ++y )
				for ( int64_t x = 0; x < nx; ++x )
				{
					const size_t c = static_cast<size_t>( y * nx + x );
					if ( count[c] == 0 || count[c] > 2 ) continue;
					float highest = -FLT_MAX;
					int   around  = 0;
					for ( int dy = -1; dy <= 1; ++dy )
						for ( int dx = -1; dx <= 1; ++dx )
							if ( ( dx || dy ) && filled( x + dx, y + dy ) ) { highest = std::max( highest, top[static_cast<size_t>( ( y + dy ) * nx + x + dx )] ); ++around; }
					if ( around >= 3 && top[c] > highest + rise ) { where.push_back( c ); lowered.push_back( highest ); }
				}
			for ( size_t k = 0; k < where.size(); ++k ) top[where[k]] = lowered[k];
			report.spikes = where.size();
		}

		// 3. the gaps between scanned cells (a few points missed, under a car...) filled in: an empty cell with scanned
		// cells on both sides along a row, a column or a diagonal, within about 3 m, takes the heights and colours between
		// them; the scan's outer edge is not grown, and a large unscanned area (water) stays open
		{
			const int reach = std::max( 2, static_cast<int>( std::lround( 3.0 * metre / cell ) ) );
			const int dirs[4][2] = { { 1, 0 }, { 0, 1 }, { 1, 1 }, { 1, -1 } };
			std::vector<float> newTop( top );
			std::vector<float> newColour( colour );
			for ( int64_t y = 0; y < ny; ++y )
				for ( int64_t x = 0; x < nx; ++x )
				{
					const size_t c = static_cast<size_t>( y * nx + x );
					if ( top[c] > -FLT_MAX ) continue;
					int best = -1, bestA = 0, bestB = 0;
					for ( int k = 0; k < 4; ++k )
					{
						int a = 0, b = 0;
						for ( int s = 1; s <= reach && !a; ++s ) if ( filled( x - s * dirs[k][0], y - s * dirs[k][1] ) ) a = s;
						for ( int s = 1; s <= reach && !b; ++s ) if ( filled( x + s * dirs[k][0], y + s * dirs[k][1] ) ) b = s;
						if ( a && b && ( best < 0 || a + b < bestA + bestB ) ) { best = k; bestA = a; bestB = b; }
					}
					if ( best < 0 ) continue;
					const size_t ca = static_cast<size_t>( ( y - bestA * dirs[best][1] ) * nx + x - bestA * dirs[best][0] );
					const size_t cb = static_cast<size_t>( ( y + bestB * dirs[best][1] ) * nx + x + bestB * dirs[best][0] );
					const float  t  = float( bestA ) / float( bestA + bestB );
					newTop[c] = ( 1.0f - t ) * top[ca] + t * top[cb];
					if ( rgb ) for ( int d = 0; d < 3; ++d ) newColour[3 * c + d] = ( 1.0f - t ) * colour[3 * ca + d] + t * colour[3 * cb + d];
					++report.cellsFilled;
				}
			top.swap( newTop );
			colour.swap( newColour );
		}

		// a few stray cells on their own (points far from the rest) dropped: groups of fewer than 25 touching cells (on the
		// grid - the walls get corners of their own below, so the model's pieces are not the scan's)
		{
			std::vector<int32_t> group( cells, -1 );
			std::vector<size_t>  stack, members;
			for ( size_t start = 0; start < cells; ++start )
			{
				if ( top[start] <= -FLT_MAX || group[start] >= 0 ) continue;
				members.clear();
				stack.assign( 1, start );
				group[start] = 1;
				while ( !stack.empty() )
				{
					const size_t c = stack.back();
					stack.pop_back();
					members.push_back( c );
					const int64_t x = static_cast<int64_t>( c % static_cast<size_t>( nx ) ), y = static_cast<int64_t>( c / static_cast<size_t>( nx ) );
					for ( int dy = -1; dy <= 1; ++dy )
						for ( int dx = -1; dx <= 1; ++dx )
						{
							if ( !filled( x + dx, y + dy ) ) continue;
							const size_t d = static_cast<size_t>( ( y + dy ) * nx + x + dx );
							if ( group[d] < 0 ) { group[d] = 1; stack.push_back( d ); }
						}
				}
				if ( members.size() < 25 )
				{
					for ( size_t c : members ) top[c] = -FLT_MAX;
					report.specks += members.size();
				}
			}
		}

		// peaks and pits smoothed: a cell more than 50 cm above its second highest neighbour (or below its second lowest)
		// is brought to it - a tree's crown read cell by cell was a field of spikes, often two side by side. A roof's
		// corner or edge, a ridge, a fence or a wall top have neighbours as high as themselves along them, so they stay
		{
			const float bump = static_cast<float>( 0.5 * metre );
			for ( int pass = 0; pass < 3; ++pass )
			{
				std::vector<float> smoothed( top );
				for ( int64_t y = 1; y + 1 < ny; ++y )
					for ( int64_t x = 1; x + 1 < nx; ++x )
					{
						const size_t c = static_cast<size_t>( y * nx + x );
						if ( top[c] <= -FLT_MAX ) continue;
						float around[8];
						int   k = 0;
						for ( int dy = -1; dy <= 1; ++dy )
							for ( int dx = -1; dx <= 1; ++dx )
								if ( ( dx || dy ) && filled( x + dx, y + dy ) ) around[k++] = top[static_cast<size_t>( ( y + dy ) * nx + x + dx )];
						if ( k < 5 ) continue;
						std::sort( around, around + k );
						if ( top[c] > around[k - 2] + bump )  smoothed[c] = around[k - 2];
						else if ( top[c] < around[1] - bump ) smoothed[c] = around[1];
					}
				top.swap( smoothed );
			}
		}
		// the crowns: each tree cell the average of the tree cells within 2 cells of it - a round crown, not a field of
		// spikes; everything else the average of its neighbours within 25 cm of its height - a roof's or the ground's
		// cell-to-cell noise gone (it rippled across a roof), its edges kept (a neighbour across a step is not counted)
		{
			const float flat = static_cast<float>( 0.25 * metre );
			for ( int pass = 0; pass < 2; ++pass )
			{
				std::vector<float> smoothed( top );
				for ( int64_t y = 0; y < ny; ++y )
					for ( int64_t x = 0; x < nx; ++x )
					{
						const size_t c = static_cast<size_t>( y * nx + x );
						if ( top[c] <= -FLT_MAX ) continue;
						const int r = tree[c] ? 2 : 1;
						double sum = 0.0;
						int    k   = 0;
						for ( int dy = -r; dy <= r; ++dy )
							for ( int dx = -r; dx <= r; ++dx )
							{
								if ( !filled( x + dx, y + dy ) ) continue;
								const size_t d = static_cast<size_t>( ( y + dy ) * nx + x + dx );
								if ( tree[c] ? !tree[d] : ( tree[d] || std::fabs( top[d] - top[c] ) > flat ) ) continue;
								sum += top[d];
								++k;
							}
						if ( k > 0 ) smoothed[c] = static_cast<float>( sum / k );
					}
				top.swap( smoothed );
			}
			// the crowns' edges rounded: the outer ring of a crown at about half its height above the ground, the next at
			// four fifths - domes, not columns standing straight up from the ground
			std::vector<unsigned char> ring( cells, 0 ); // 1: beside a cell that is not a tree, 2: one further in
			for ( int r = 1; r <= 2; ++r )
				for ( int64_t y = 1; y + 1 < ny; ++y )
					for ( int64_t x = 1; x + 1 < nx; ++x )
					{
						const size_t c = static_cast<size_t>( y * nx + x );
						if ( !tree[c] || ring[c] ) continue;
						bool edge = false;
						for ( int dy = -1; dy <= 1 && !edge; ++dy )
							for ( int dx = -1; dx <= 1 && !edge; ++dx )
							{
								const size_t d = static_cast<size_t>( ( y + dy ) * nx + x + dx );
								edge = r == 1 ? !tree[d] : ring[d] == 1;
							}
						if ( edge ) ring[c] = static_cast<unsigned char>( r );
					}
			for ( size_t c = 0; c < cells; ++c )
			{
				if ( !ring[c] || top[c] <= -FLT_MAX || ground[c] >= FLT_MAX || top[c] <= ground[c] ) continue;
				const float keep = ring[c] == 1 ? 0.5f : 0.8f;
				top[c] = ground[c] + keep * ( top[c] - ground[c] );
			}
		}

		// (a building cut out of its scan: the empty cells beside it at the ground's height, the walls going down to them)
		if ( options.skirt )
		{
			std::vector<float> rim( top );
			for ( int64_t y = 0; y < ny; ++y )
				for ( int64_t x = 0; x < nx; ++x )
				{
					const size_t c = static_cast<size_t>( y * nx + x );
					if ( top[c] > -FLT_MAX || ground[c] >= FLT_MAX ) continue;
					bool beside = false;
					for ( int dy = -1; dy <= 1 && !beside; ++dy )
						for ( int dx = -1; dx <= 1 && !beside; ++dx ) beside = ( dx || dy ) && filled( x + dx, y + dy );
					if ( !beside ) continue;
					rim[c] = ground[c];
					tree[c] = 0;
					if ( rgb ) for ( int d = 0; d < 3; ++d ) colour[3 * c + d] = 128.0f;
				}
			top.swap( rim );
		}

		// the cells' centres, and the steps along the walls straightened: a cell at the top or the foot of a wall (a
		// neighbour 1.5 m lower, or higher) moves halfway to the middle of its neighbours on the same side of the wall - the
		// cell grid drew every slanting wall as a staircase
		std::vector<float> cx( cells ), cy( cells );
		for ( int64_t y = 0; y < ny; ++y )
			for ( int64_t x = 0; x < nx; ++x )
			{
				cx[static_cast<size_t>( y * nx + x )] = static_cast<float>( lo[0] + ( x + 0.5 ) * cell );
				cy[static_cast<size_t>( y * nx + x )] = static_cast<float>( lo[1] + ( y + 0.5 ) * cell );
			}
		{
			const float wall = static_cast<float>( 1.5 * metre ), same = static_cast<float>( 1.0 * metre );
			std::vector<signed char> side( cells, 0 ); // +1 the top of a wall, -1 its foot
			for ( int64_t y = 0; y < ny; ++y )
				for ( int64_t x = 0; x < nx; ++x )
				{
					const size_t c = static_cast<size_t>( y * nx + x );
					if ( top[c] <= -FLT_MAX || tree[c] ) continue; // (a crown's edge is not a wall)
					for ( int k = 0; k < 4 && !side[c]; ++k )
					{
						const int dx = k == 0 ? 1 : k == 1 ? -1 : 0, dy = k == 2 ? 1 : k == 3 ? -1 : 0;
						if ( !filled( x + dx, y + dy ) ) continue;
						const float other = top[static_cast<size_t>( ( y + dy ) * nx + x + dx )];
						if ( top[c] - other >= wall ) side[c] = 1;
						else if ( other - top[c] >= wall ) side[c] = -1;
					}
				}
			for ( int pass = 0; pass < 2; ++pass )
			{
				std::vector<float> nxs( cx ), nys( cy );
				for ( int64_t y = 1; y + 1 < ny; ++y )
					for ( int64_t x = 1; x + 1 < nx; ++x )
					{
						const size_t c = static_cast<size_t>( y * nx + x );
						if ( !side[c] ) continue;
						double sx = cx[c], sy = cy[c];
						int    k  = 1;
						for ( int dy = -1; dy <= 1; ++dy )
							for ( int dx = -1; dx <= 1; ++dx )
							{
								const size_t d = static_cast<size_t>( ( y + dy ) * nx + x + dx );
								if ( ( !dx && !dy ) || side[d] != side[c] || std::fabs( top[d] - top[c] ) > same ) continue;
								sx += cx[d]; sy += cy[d]; ++k;
							}
						if ( k < 3 ) continue; // (a lone corner stays)
						nxs[c] = static_cast<float>( 0.5 * cx[c] + 0.5 * sx / k );
						nys[c] = static_cast<float>( 0.5 * cy[c] + 0.5 * sy / k );
					}
				cx.swap( nxs );
				cy.swap( nys );
			}
		}

		// 4. the cells' centres joined into triangles: two to each square of four, split along the corner pair of the
		// closer heights (a roof edge stays along the cells instead of zig-zagging across them); three of four make one
		std::vector<uint32_t>      index( cells, UINT32_MAX );
		std::vector<unsigned char> treeCorner; // (per vertex: a crown's - its sides keep the leaves' colours)
		for ( int64_t y = 0; y < ny; ++y )
			for ( int64_t x = 0; x < nx; ++x )
			{
				const size_t c = static_cast<size_t>( y * nx + x );
				if ( top[c] <= -FLT_MAX ) continue;
				index[c] = static_cast<uint32_t>( model.vertexCount() );
				model.xyz.push_back( cx[c] );
				model.xyz.push_back( cy[c] );
				model.xyz.push_back( top[c] );
				if ( rgb ) for ( int d = 0; d < 3; ++d ) model.rgb.push_back( colour[3 * c + d] );
				treeCorner.push_back( tree[c] );
			}
		// the walls (triangles standing steeper than about 65 degrees) get corners of their own in one plain facade colour: the
		// scan from the air has no colours for them, and the roof's colour above and the ground's below drew them as streaks.
		// Their own corners also give a crisp edge where the roof meets the wall
		std::vector<uint32_t> wallIndex( model.vertexCount(), UINT32_MAX );
		auto wallCorner = [&]( uint32_t v ) -> uint32_t
		{
			if ( wallIndex[v] == UINT32_MAX )
			{
				wallIndex[v] = static_cast<uint32_t>( model.vertexCount() );
				for ( int d = 0; d < 3; ++d ) model.xyz.push_back( model.xyz[3 * v + d] );
				if ( rgb ) { model.rgb.push_back( 206.0f ); model.rgb.push_back( 200.0f ); model.rgb.push_back( 190.0f ); }
			}
			return wallIndex[v];
		};
		auto tri = [&]( uint32_t a, uint32_t b, uint32_t c )
		{
			const float* A = &model.xyz[3 * a];
			const float* B = &model.xyz[3 * b];
			const float* C = &model.xyz[3 * c];
			const double ux = B[0] - A[0], uy = B[1] - A[1], uz = B[2] - A[2], vx = C[0] - A[0], vy = C[1] - A[1], vz = C[2] - A[2];
			const double nx3 = uy * vz - uz * vy, ny3 = uz * vx - ux * vz, nz3 = ux * vy - uy * vx;
			const double len = std::sqrt( nx3 * nx3 + ny3 * ny3 + nz3 * nz3 );
			if ( len > 0.0 && std::fabs( nz3 ) < 0.42 * len && !treeCorner[a] && !treeCorner[b] && !treeCorner[c] )
			{
				a = wallCorner( a ); b = wallCorner( b ); c = wallCorner( c );
			}
			model.triangles.push_back( a );
			model.triangles.push_back( b );
			model.triangles.push_back( c );
		};
		for ( int64_t y = 0; y + 1 < ny; ++y )
			for ( int64_t x = 0; x + 1 < nx; ++x )
			{
				const size_t   ca = static_cast<size_t>( y * nx + x ), cb = ca + 1, cc = ca + 1 + static_cast<size_t>( nx ), cd = ca + static_cast<size_t>( nx );
				const uint32_t a = index[ca], b = index[cb], c = index[cc], d = index[cd]; // (anticlockwise seen from above)
				const int      have = ( a != UINT32_MAX ) + ( b != UINT32_MAX ) + ( c != UINT32_MAX ) + ( d != UINT32_MAX );
				if ( have == 4 )
				{
					if ( std::fabs( top[ca] - top[cc] ) <= std::fabs( top[cb] - top[cd] ) ) { tri( a, b, c ); tri( a, c, d ); }
					else                                                                   { tri( a, b, d ); tri( b, c, d ); }
				}
				else if ( have == 3 )
				{
					if ( a == UINT32_MAX )      tri( b, c, d );
					else if ( b == UINT32_MAX ) tri( a, c, d );
					else if ( c == UINT32_MAX ) tri( a, b, d );
					else                        tri( a, b, c );
				}
			}
		if ( model.triangleCount() == 0 )
		{
			error = "Nothing was left of the surface (too few points close together).";
			return false;
		}

		// 5. flat, evenly coloured parts made lighter, as BuildModel does
		stepTo( 7 );
		if ( lighter > 0.0 )
		{
			report.simplifyError = lighter * metre;
			report.simplified    = Simplify( model, report.simplifyError, 25.0 * cell, rgb ? colourStep : 0.0 );
		}
		// 6. how closely it follows the scan
		if ( options.check )
		{
			stepTo( 8 );
			report.deviation = MeasureDeviation( model, xyz, n, 50000, 0.5 * metre, 0.02 * metre, options.threads );
		}
		return true;
	}

	bool BuildModelTiled( const float* xyz, const unsigned char* rgb, const float* normals, size_t n, const BuildOptions& options,
	                      size_t pointBudget, double tile, double overlap, Mesh& model, TiledReport& report, std::string& error,
	                      const std::function<void( int, int, int )>& progress, const std::function<bool()>& stop )
	{
		model  = Mesh();
		report = TiledReport();
		if ( n < 100 )
		{
			error = "Too few points to make a model from.";
			return false;
		}
		const double metre = ( options.metre > 0.0 ) ? options.metre : 1.0;
		// one thinning cube for the whole site, from the budget
		if ( progress ) progress( 0, 0, 1 );
		report.spacing = TypicalSpacing( xyz, n, 0.25 * metre );
		if ( report.spacing <= 0.0 ) report.spacing = TypicalSpacing( xyz, n, 2.5 * metre );
		const double finestCell = std::max( 0.02 * metre, 0.5 * report.spacing );
		report.cell       = ThinningCell( xyz, n, std::max<size_t>( 100000, pointBudget ), finestCell );
		report.limited    = report.cell > 1.0001 * finestCell;
		report.unit       = std::max( report.cell, report.spacing );
		report.pointLimit = pointBudget;
		// the tiles
		float x0 = xyz[0], y0 = xyz[1], x1 = xyz[0], y1 = xyz[1];
		for ( size_t i = 0; i < n; ++i )
		{
			x0 = std::min( x0, xyz[3 * i] ); x1 = std::max( x1, xyz[3 * i] );
			y0 = std::min( y0, xyz[3 * i + 1] ); y1 = std::max( y1, xyz[3 * i + 1] );
		}
		const double extent = std::max( x1 - x0, y1 - y0 );
		if ( tile <= 0.0 )
		{
			// about a single build's worth of thinned points per tile, never under 60 m
			const double perTile = 2500000.0;
			tile = std::max( 60.0 * metre, extent * std::sqrt( perTile / std::max<double>( pointBudget, perTile ) ) );
		}
		overlap = std::max( overlap, 4.0 * report.unit );
		const int cols = std::max( 1, static_cast<int>( std::ceil( ( x1 - x0 ) / tile ) ) ), rows = std::max( 1, static_cast<int>( std::ceil( ( y1 - y0 ) / tile ) ) );
		report.tileSize = tile;
		report.tiles    = cols * rows;
		// every point's tile, so each tile's points (with the overlap) are gathered in one pass over the arrays
		std::vector<std::vector<uint32_t>> inTile( static_cast<size_t>( cols ) * rows );
		for ( size_t i = 0; i < n; ++i )
		{
			const double px = xyz[3 * i], py = xyz[3 * i + 1];
			const int cx0 = std::max( 0, static_cast<int>( std::floor( ( px - overlap - x0 ) / tile ) ) ), cx1 = std::min( cols - 1, static_cast<int>( std::floor( ( px + overlap - x0 ) / tile ) ) );
			const int cy0 = std::max( 0, static_cast<int>( std::floor( ( py - overlap - y0 ) / tile ) ) ), cy1 = std::min( rows - 1, static_cast<int>( std::floor( ( py + overlap - y0 ) / tile ) ) );
			for ( int cy = cy0; cy <= cy1; ++cy )
				for ( int cx = cx0; cx <= cx1; ++cx ) inTile[static_cast<size_t>( cy ) * cols + cx].push_back( static_cast<uint32_t>( i ) );
		}
		BuildOptions tileOptions = options;
		tileOptions.cell  = report.cell;
		tileOptions.check = false;
		// a tile made lighter (step 7, one core) while the next tile's surface is built (all the cores): the same model,
		// sooner (28 Oct 2026: kch_cbd_1 161 s, 31 s of it making the tiles lighter one after the other). At most one tile
		// waits, so the memory is one tile more than before
		tileOptions.simplifyLater = true;
		struct Waiting
		{
			std::shared_ptr<Mesh> piece;
			std::future<size_t>   simplified;
			double                sx0 = 0, sx1 = 0, sy0 = 0, sy1 = 0;
		};
		std::unique_ptr<Waiting> waiting;
		// a tile's piece cut back to its own square (a hair over it, so the seams close rather than gap), then appended
		auto append = [&]( Waiting& w )
		{
			if ( w.simplified.valid() ) report.simplified += w.simplified.get();
			const Mesh& piece = *w.piece;
			std::vector<uint32_t> newIndex( piece.vertexCount(), UINT32_MAX );
			const size_t base = model.vertexCount();
			for ( size_t t = 0; t < piece.triangleCount(); ++t )
			{
				const unsigned a = piece.triangles[3 * t], b = piece.triangles[3 * t + 1], c = piece.triangles[3 * t + 2];
				const double mx = ( piece.xyz[3 * a] + piece.xyz[3 * b] + piece.xyz[3 * c] ) / 3.0, my = ( piece.xyz[3 * a + 1] + piece.xyz[3 * b + 1] + piece.xyz[3 * c + 1] ) / 3.0;
				if ( mx < w.sx0 || mx >= w.sx1 || my < w.sy0 || my >= w.sy1 ) continue;
				for ( unsigned v : { a, b, c } )
				{
					if ( newIndex[v] == UINT32_MAX )
					{
						newIndex[v] = static_cast<uint32_t>( model.vertexCount() );
						for ( int d = 0; d < 3; ++d ) model.xyz.push_back( piece.xyz[3 * v + d] );
						if ( !piece.rgb.empty() ) for ( int d = 0; d < 3; ++d ) model.rgb.push_back( piece.rgb[3 * v + d] );
					}
					model.triangles.push_back( newIndex[v] );
				}
			}
			if ( model.vertexCount() > base ) ++report.built;
		};
		// the biggest tile first: its long make-lighter step then runs beside the other tiles' surfaces, not after them all
		// (kch_cbd_1's last tile was the biggest: 22 s with nothing beside it). The pieces still go in by tile
		std::vector<int> order( static_cast<size_t>( cols ) * rows );
		for ( size_t k = 0; k < order.size(); ++k ) order[k] = static_cast<int>( k );
		std::stable_sort( order.begin(), order.end(), [&]( int a, int b ) { return inTile[static_cast<size_t>( a )].size() > inTile[static_cast<size_t>( b )].size(); } );
		int tileNo = 0;
		for ( int cell : order )
		{
			const int cy = cell / cols, cx = cell % cols;
			{
				++tileNo;
				std::vector<uint32_t>& idx = inTile[static_cast<size_t>( cell )];
				if ( idx.size() < 1000 ) { std::vector<uint32_t>().swap( idx ); continue; }
				if ( stop && stop() )
				{
					if ( waiting && waiting->simplified.valid() ) waiting->simplified.wait();
					error = "Stopped.";
					return false;
				}
				// the tile's points, full resolution, as their own arrays
				std::vector<float>         txyz( idx.size() * 3 );
				std::vector<unsigned char> trgb;
				std::vector<float>         tnormals;
				if ( rgb ) trgb.resize( txyz.size() );
				if ( normals ) tnormals.resize( txyz.size() );
				for ( size_t k = 0; k < idx.size(); ++k )
				{
					const size_t i = idx[k];
					for ( int d = 0; d < 3; ++d )
					{
						txyz[3 * k + d] = xyz[3 * i + d];
						if ( rgb ) trgb[3 * k + d] = rgb[3 * i + d];
						if ( normals ) tnormals[3 * k + d] = normals[3 * i + d];
					}
				}
				std::vector<uint32_t>().swap( idx );
				Mesh        piece;
				BuildReport pieceReport;
				std::string pieceError;
				const int   thisTile = tileNo;
				tileOptions.countBox[0] = x0 + cx * tile; tileOptions.countBox[1] = y0 + cy * tile; // (its own square: the holes it counts)
				tileOptions.countBox[2] = x0 + ( cx + 1 ) * tile; tileOptions.countBox[3] = y0 + ( cy + 1 ) * tile;
				const bool  ok = BuildModel( txyz.data(), rgb ? trgb.data() : nullptr, normals ? tnormals.data() : nullptr, txyz.size() / 3, tileOptions,
				                             piece, pieceReport, pieceError, [&]( int k ) { if ( progress ) progress( thisTile, report.tiles, k ); } );
				std::vector<float>().swap( txyz ); std::vector<unsigned char>().swap( trgb ); std::vector<float>().swap( tnormals );
				if ( !ok ) continue; // an empty tile (nothing left after trimming): the others still make the model
				report.depth       = std::max( report.depth, pieceReport.depth );
				report.surfaceCell = report.surfaceCell > 0.0 ? std::min( report.surfaceCell, pieceReport.surfaceCell ) : pieceReport.surfaceCell;
				report.trimDistance = pieceReport.trimDistance;
				report.thinned     += pieceReport.thinned;
				report.trimmed     += pieceReport.trimmed;
				report.specks      += pieceReport.specks;
				report.holesClosed += pieceReport.holesClosed;
				report.simplified  += pieceReport.simplified;
				report.simplifyError = pieceReport.simplifyError;
				report.scanNormals = pieceReport.scanNormals;
				// the tile before, made lighter meanwhile, goes into the model first (the tiles' order kept); this one is made
				// lighter while the next one is built
				if ( waiting ) { append( *waiting ); waiting.reset(); }
				waiting.reset( new Waiting );
				waiting->piece = std::make_shared<Mesh>( std::move( piece ) );
				waiting->sx0 = x0 + cx * tile - 0.5 * report.unit; waiting->sx1 = x0 + ( cx + 1 ) * tile + 0.5 * report.unit;
				waiting->sy0 = y0 + cy * tile - 0.5 * report.unit; waiting->sy1 = y0 + ( cy + 1 ) * tile + 0.5 * report.unit;
				if ( pieceReport.simplifyError > 0.0 )
				{
					std::shared_ptr<Mesh> p = waiting->piece;
					const double e = pieceReport.simplifyError, edge = pieceReport.simplifyEdge, colour = pieceReport.simplifyColour;
					waiting->simplified = std::async( std::launch::async, [p, e, edge, colour]() { return Simplify( *p, e, edge, colour ); } );
				}
			}
		}
		if ( waiting ) { append( *waiting ); waiting.reset(); }
		if ( model.triangleCount() == 0 )
		{
			error = "Nothing was left of the surface after trimming it to the scan.";
			return false;
		}
		if ( options.check )
		{
			if ( progress ) progress( report.tiles, report.tiles, 8 );
			report.deviation = MeasureDeviation( model, xyz, n, 50000, 0.5 * metre, 0.02 * metre, options.threads );
		}
		return true;
	}
}
