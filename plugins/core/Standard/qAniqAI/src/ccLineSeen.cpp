//##########################################################################
//#                                                                        #
//#                 LEICA CLOUD MAPPER PLUGIN: qAniqAI                     #
//#                                                                        #
//##########################################################################

#include "ccLineSeen.h"

#include <algorithm>
#include <cmath>

namespace LineSeen
{
	std::vector<Piece> Cut( const std::vector<P3>& line, bool closed, double piece )
	{
		std::vector<Piece> pieces;
		const size_t n = line.size();
		if ( n < 2 || piece <= 0.0 ) return pieces;
		const size_t segments = closed && n >= 3 ? n : n - 1;
		for ( size_t s = 0; s < segments; ++s )
		{
			const P3& a = line[s];
			const P3& b = line[( s + 1 ) % n];
			const double L = std::sqrt( ( b[0] - a[0] ) * ( b[0] - a[0] ) + ( b[1] - a[1] ) * ( b[1] - a[1] ) + ( b[2] - a[2] ) * ( b[2] - a[2] ) );
			if ( L <= 0.0 ) continue;
			const size_t k = std::max<size_t>( 1, static_cast<size_t>( std::ceil( L / piece ) ) );
			for ( size_t i = 0; i < k; ++i ) pieces.push_back( { s, static_cast<double>( i ) / k, static_cast<double>( i + 1 ) / k } );
		}
		return pieces;
	}

	P3 At( const std::vector<P3>& line, size_t segment, double t )
	{
		const P3& a = line[segment % line.size()];
		const P3& b = line[( segment + 1 ) % line.size()];
		return { a[0] + ( b[0] - a[0] ) * t, a[1] + ( b[1] - a[1] ) * t, a[2] + ( b[2] - a[2] ) * t };
	}

	std::vector<P3> Points( const std::vector<P3>& line, const std::vector<Piece>& pieces, size_t first, size_t last )
	{
		std::vector<P3> pts;
		if ( first > last || last >= pieces.size() ) return pts;
		pts.push_back( At( line, pieces[first].segment, pieces[first].t0 ) );
		for ( size_t i = first; i <= last; ++i )
		{
			// (a vertex between two pieces on different segments)
			if ( i > first && pieces[i].segment != pieces[i - 1].segment ) pts.push_back( At( line, pieces[i].segment, 0.0 ) );
		}
		pts.push_back( At( line, pieces[last].segment, pieces[last].t1 ) );
		return pts;
	}

	Near::Near( double radius ) : m_radius( radius > 0.0 ? radius : 1.0 ) {}

	int64_t Near::key( int64_t ix, int64_t iy, int64_t iz ) const
	{
		return ( ( ix & 0x1FFFFF ) << 42 ) | ( ( iy & 0x1FFFFF ) << 21 ) | ( iz & 0x1FFFFF );
	}

	size_t Near::want( const P3& p )
	{
		const size_t i = m_places.size();
		m_places.push_back( p );
		m_seen.push_back( 0 );
		const int64_t ix = static_cast<int64_t>( std::floor( p[0] / m_radius ) ), iy = static_cast<int64_t>( std::floor( p[1] / m_radius ) ),
		              iz = static_cast<int64_t>( std::floor( p[2] / m_radius ) );
		for ( int64_t dx = -1; dx <= 1; ++dx )
			for ( int64_t dy = -1; dy <= 1; ++dy )
				for ( int64_t dz = -1; dz <= 1; ++dz ) m_cells[key( ix + dx, iy + dy, iz + dz )].push_back( i );
		return i;
	}

	void Near::offer( double x, double y, double z )
	{
		const auto it = m_cells.find( key( static_cast<int64_t>( std::floor( x / m_radius ) ), static_cast<int64_t>( std::floor( y / m_radius ) ),
		                                   static_cast<int64_t>( std::floor( z / m_radius ) ) ) );
		if ( it == m_cells.end() ) return;
		const double r2 = m_radius * m_radius;
		for ( size_t i : it->second )
		{
			if ( m_seen[i] ) continue;
			const P3& p = m_places[i];
			if ( ( p[0] - x ) * ( p[0] - x ) + ( p[1] - y ) * ( p[1] - y ) + ( p[2] - z ) * ( p[2] - z ) <= r2 ) m_seen[i] = 1;
		}
	}

	void Clean( std::vector<unsigned char>& seen )
	{
		for ( unsigned char kind : { static_cast<unsigned char>( 0 ), static_cast<unsigned char>( 1 ) } )
		{
			const std::vector<Run> runs = Runs( seen );
			for ( size_t r = 0; r < runs.size(); ++r )
			{
				if ( ( runs[r].seen ? 1 : 0 ) != kind || runs[r].first != runs[r].last ) continue;
				const bool before = r > 0, after = r + 1 < runs.size();
				if ( before || after ) seen[runs[r].first] = kind ? 0 : 1;
			}
		}
	}

	std::vector<Run> Runs( const std::vector<unsigned char>& seen )
	{
		std::vector<Run> runs;
		for ( size_t i = 0; i < seen.size(); ++i )
		{
			const bool s = seen[i] != 0;
			if ( runs.empty() || runs.back().seen != s ) runs.push_back( { i, i, s } );
			else runs.back().last = i;
		}
		return runs;
	}
}
