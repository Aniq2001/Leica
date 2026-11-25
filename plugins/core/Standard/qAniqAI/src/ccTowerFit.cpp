//##########################################################################
//#                                                                        #
//#                 LEICA CLOUD MAPPER PLUGIN: qAniqAI                     #
//#                                                                        #
//##########################################################################

#include "ccTowerFit.h"

#include <algorithm>
#include <cmath>
#include <numeric>

namespace TowerFit
{
	namespace
	{
		double percentile( std::vector<double>& v, double q )
		{
			if ( v.empty() ) return 0.0;
			const size_t i = std::min( v.size() - 1, static_cast<size_t>( q * ( v.size() - 1 ) + 0.5 ) );
			std::nth_element( v.begin(), v.begin() + static_cast<std::ptrdiff_t>( i ), v.end() );
			return v[i];
		}
	}

	Result Fit( const std::vector<double>& xyz, const BuildingOutlines::Ring& box, double foot, double top, bool spire,
	            double apexX, double apexY, double apexZ, double unit )
	{
		Result r;
		r.box = box;
		if ( box.size() != 4 || unit <= 0.0 || xyz.size() < 3 * 200 ) return r;
		const BuildingOutlines::Point& c0 = box[0];
		double Lu = std::hypot( box[1].x - c0.x, box[1].y - c0.y ), Lv = std::hypot( box[3].x - c0.x, box[3].y - c0.y );
		if ( Lu < 0.5 * unit || Lv < 0.5 * unit ) return r;
		const double ux = ( box[1].x - c0.x ) / Lu, uy = ( box[1].y - c0.y ) / Lu;
		const double vx = ( box[3].x - c0.x ) / Lv, vy = ( box[3].y - c0.y ) / Lv;
		if ( std::fabs( ux * vx + uy * vy ) > 0.05 ) return r; // not a rectangle
		const size_t n = xyz.size() / 3;

		// ---- 1. the box: each side onto its wall ----
		const double H = top - foot;
		const double z0 = foot + std::max( 1.0 * unit, H / 3.0 ), z1 = top - 0.3 * unit;
		double u0 = 0.0, u1 = Lu, v0 = 0.0, v1 = Lv;
		if ( z1 - z0 >= 2.0 * unit )
		{
			const double out = 1.0 * unit, in = 1.5 * unit, bin = 0.1 * unit;
			const int bins = static_cast<int>( std::lround( ( out + in ) / bin ) );
			std::vector<std::vector<unsigned>> hist( 4, std::vector<unsigned>( static_cast<size_t>( bins ), 0 ) );
			for ( size_t i = 0; i < n; ++i )
			{
				const double z = xyz[3 * i + 2];
				if ( z < z0 || z > z1 ) continue;
				const double dx = xyz[3 * i] - c0.x, dy = xyz[3 * i + 1] - c0.y;
				const double u = dx * ux + dy * uy, v = dx * vx + dy * vy;
				// side 0: corner 0 to 1 (v = 0), side 1: 1 to 2 (u = Lu), side 2: 2 to 3 (v = Lv), side 3: 3 to 0 (u = 0)
				const double inward[4] = { v, Lu - u, Lv - v, u };
				const bool   middle[4] = { u > 0.2 * Lu && u < 0.8 * Lu, v > 0.2 * Lv && v < 0.8 * Lv, u > 0.2 * Lu && u < 0.8 * Lu, v > 0.2 * Lv && v < 0.8 * Lv };
				for ( int s = 0; s < 4; ++s )
				{
					if ( !middle[s] || inward[s] <= -out || inward[s] >= in ) continue;
					const int b = std::min( bins - 1, static_cast<int>( ( inward[s] + out ) / bin ) );
					++hist[static_cast<size_t>( s )][static_cast<size_t>( b )];
				}
			}
			double shift[4] = { 0.0, 0.0, 0.0, 0.0 };
			bool   any = false;
			for ( int s = 0; s < 4; ++s )
			{
				const std::vector<unsigned>& h = hist[static_cast<size_t>( s )];
				const size_t peak = static_cast<size_t>( std::max_element( h.begin(), h.end() ) - h.begin() );
				const double mean = std::accumulate( h.begin(), h.end(), 0.0 ) / h.size();
				if ( h[peak] < 30 || h[peak] < 1.5 * mean ) continue;
				shift[s] = -out + ( peak + 0.5 ) * bin;
				any = true;
			}
			const double nu0 = shift[3], nu1 = Lu - shift[1], nv0 = shift[0], nv1 = Lv - shift[2];
			if ( any && nu1 - nu0 >= 1.5 * unit && nv1 - nv0 >= 1.5 * unit )
			{
				u0 = nu0; u1 = nu1; v0 = nv0; v1 = nv1;
				for ( int s = 0; s < 4; ++s ) r.moved[s] = shift[s] / unit;
				r.boxFitted = true;
				r.box.clear();
				for ( const auto& uv : { std::make_pair( u0, v0 ), std::make_pair( u1, v0 ), std::make_pair( u1, v1 ), std::make_pair( u0, v1 ) } )
					r.box.push_back( { c0.x + uv.first * ux + uv.second * vx, c0.y + uv.first * uy + uv.second * vy } );
			}
		}

		// ---- 2. the spire ----
		if ( !spire || apexZ - top < 2.0 * unit ) return r;
		const int    dirs  = 16;
		const double slice = 0.5 * unit, pi = 3.14159265358979323846;
		const int    slices = static_cast<int>( ( apexZ - top ) / slice );
		const double halfDiag = 0.5 * std::hypot( u1 - u0, v1 - v0 );
		const double au = ( apexX - c0.x ) * ux + ( apexY - c0.y ) * uy, av = ( apexX - c0.x ) * vx + ( apexY - c0.y ) * vy;
		std::vector<std::vector<std::vector<double>>> dist( static_cast<size_t>( slices ), std::vector<std::vector<double>>( dirs ) );
		for ( size_t i = 0; i < n; ++i )
		{
			const double z = xyz[3 * i + 2];
			if ( z <= top + 0.25 * unit || z >= apexZ ) continue;
			const int sl = static_cast<int>( ( z - top ) / slice );
			if ( sl < 0 || sl >= slices ) continue;
			const double dx = xyz[3 * i] - c0.x, dy = xyz[3 * i + 1] - c0.y;
			const double u = dx * ux + dy * uy, v = dx * vx + dy * vy;
			if ( u < u0 - 0.5 * unit || u > u1 + 0.5 * unit || v < v0 - 0.5 * unit || v > v1 + 0.5 * unit ) continue;
			const double du = u - au, dv = v - av, d = std::hypot( du, dv );
			if ( d > halfDiag + 0.5 * unit ) continue;
			double a = std::atan2( dv, du ) / ( 2.0 * pi ) * dirs + 0.5;
			a -= std::floor( a / dirs ) * dirs;
			dist[static_cast<size_t>( sl )][static_cast<size_t>( std::min( dirs - 1, static_cast<int>( a ) ) )].push_back( d );
		}
		std::vector<double> slope( dirs, -1.0 );
		for ( int j = 0; j < dirs; ++j )
		{
			std::vector<double> k;
			for ( int sl = 0; sl < slices; ++sl )
			{
				std::vector<double>& d = dist[static_cast<size_t>( sl )][static_cast<size_t>( j )];
				const double rise = apexZ - ( top + ( sl + 0.5 ) * slice );
				if ( d.size() < 4 || rise < 1.0 * unit ) continue;
				k.push_back( percentile( d, 0.9 ) / rise );
			}
			if ( k.size() >= 3 ) slope[static_cast<size_t>( j )] = percentile( k, 0.5 );
		}
		for ( double k : slope ) if ( k < 0.0 ) return r; // a direction with too few points: left as found
		auto meanOf = [&]( int first, int step )
		{
			double s = 0.0;
			int    m = 0;
			for ( int j = first; j < dirs; j += step ) { s += slope[static_cast<size_t>( j )]; ++m; }
			return m ? s / m : 0.0;
		};
		const double rise = apexZ - top;
		const double faces = meanOf( 0, 4 ), diagonals = meanOf( 2, 4 );
		if ( faces > 0.0 && diagonals > 1.2 * faces )
		{
			// a pyramid: its corners on the box's diagonals
			r.spireSides = 4;
			for ( int j = 2; j < dirs; j += 4 )
			{
				const double a = 2.0 * pi * j / dirs, d = std::min( halfDiag, slope[static_cast<size_t>( j )] * rise );
				r.spireFoot.push_back( { 0.0, 0.0 } );
				r.spireFoot.back().x = apexX + d * ( std::cos( a ) * ux + std::sin( a ) * vx );
				r.spireFoot.back().y = apexY + d * ( std::cos( a ) * uy + std::sin( a ) * vy );
				r.spireRadius += d / 4.0;
			}
		}
		else
		{
			// eight sides: the corners on whichever eight of the sixteen directions reach further (faces square to the box's, or not)
			r.spireSides = 8;
			const int    first = meanOf( 1, 2 ) > meanOf( 0, 2 ) ? 1 : 0;
			const double d = std::min( 0.5 * std::min( u1 - u0, v1 - v0 ) / std::cos( pi / 8.0 ), 0.5 * ( meanOf( 0, 2 ) + meanOf( 1, 2 ) ) * rise );
			for ( int j = first; j < dirs; j += 2 )
			{
				const double a = 2.0 * pi * j / dirs;
				r.spireFoot.push_back( { apexX + d * ( std::cos( a ) * ux + std::sin( a ) * vx ), apexY + d * ( std::cos( a ) * uy + std::sin( a ) * vy ) } );
			}
			r.spireRadius = d;
		}
		r.spireRadius /= unit;
		return r;
	}
}
