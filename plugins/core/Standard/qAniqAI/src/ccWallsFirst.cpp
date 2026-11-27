//##########################################################################
//#                                                                        #
//#                 LEICA CLOUD MAPPER PLUGIN: qAniqAI                     #
//#                                                                        #
//##########################################################################

// The building outlines' "walls first" step: see ccWallsFirst.h

#include "ccWallsFirst.h"

#include <ccPointCloud.h>

#include <QString>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <cmath>
#include <limits>

namespace WallsFirst
{
	namespace
	{
		bool insideRing( const BuildingOutlines::Ring& ring, double x, double y )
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
	}

	std::vector<Choice> Find( ccPointCloud* cloud, const std::vector<BuildingOutlines::Building>& buildings, const std::vector<size_t>& which,
	                          const std::function<double( double, double )>& groundAt, double scale, bool colours, int forceWalls,
	                          bool openFront, bool annexes, int openFace, bool faceNear )
	{
		std::vector<Choice> out( which.size() );
		if ( !cloud || which.empty() || scale <= 0.0 ) return out;
		const unsigned count = cloud->size();
		const double reach = 7.5 * scale;
		// each building's box (its outline 7.5 m out), and a coarse index of the boxes (5 m cells)
		struct Box { double x0, y0, x1, y1; };
		std::vector<Box> boxes( which.size() );
		double X0 = std::numeric_limits<double>::max(), Y0 = X0, X1 = -X0, Y1 = -X0;
		for ( size_t s = 0; s < which.size(); ++s )
		{
			const BuildingOutlines::Ring& r = buildings[which[s]].outer;
			Box b{ r[0].x, r[0].y, r[0].x, r[0].y };
			for ( const BuildingOutlines::Point& p : r ) { b.x0 = std::min( b.x0, p.x ); b.y0 = std::min( b.y0, p.y ); b.x1 = std::max( b.x1, p.x ); b.y1 = std::max( b.y1, p.y ); }
			b.x0 -= reach; b.y0 -= reach; b.x1 += reach; b.y1 += reach;
			boxes[s] = b;
			X0 = std::min( X0, b.x0 ); Y0 = std::min( Y0, b.y0 ); X1 = std::max( X1, b.x1 ); Y1 = std::max( Y1, b.y1 );
		}
		const double ic = 5.0 * scale;
		const int IW = static_cast<int>( ( X1 - X0 ) / ic ) + 1, IH = static_cast<int>( ( Y1 - Y0 ) / ic ) + 1;
		if ( static_cast<double>( IW ) * IH > 4e7 ) return out;
		std::vector<std::vector<unsigned>> index( static_cast<size_t>( IW ) * IH );
		for ( size_t s = 0; s < which.size(); ++s )
			for ( int y = static_cast<int>( ( boxes[s].y0 - Y0 ) / ic ); y <= static_cast<int>( ( boxes[s].y1 - Y0 ) / ic ); ++y )
				for ( int x = static_cast<int>( ( boxes[s].x0 - X0 ) / ic ); x <= static_cast<int>( ( boxes[s].x1 - X0 ) / ic ); ++x )
					if ( x >= 0 && y >= 0 && x < IW && y < IH ) index[static_cast<size_t>( y ) * IW + x].push_back( static_cast<unsigned>( s ) );
		auto slotsAt = [&]( double x, double y ) -> const std::vector<unsigned>*
		{
			const int cx = static_cast<int>( ( x - X0 ) / ic ), cy = static_cast<int>( ( y - Y0 ) / ic );
			if ( cx < 0 || cy < 0 || cx >= IW || cy >= IH ) return nullptr;
			const std::vector<unsigned>& v = index[static_cast<size_t>( cy ) * IW + cx];
			return v.empty() ? nullptr : &v;
		};
		auto inBox = []( const Box& b, double x, double y ) { return x >= b.x0 && x <= b.x1 && y >= b.y0 && y <= b.y1; };
		// pass 1: how many points each one has (above the ground), for the thinning
		std::vector<size_t> inside( which.size(), 0 );
		for ( unsigned i = 0; i < count; ++i )
		{
			const CCVector3* P = cloud->getPoint( i );
			const std::vector<unsigned>* owners = slotsAt( P->x, P->y );
			if ( !owners ) continue;
			for ( unsigned s : *owners ) if ( inBox( boxes[s], P->x, P->y ) ) ++inside[s];
		}
		std::vector<size_t> stride( which.size(), 1 ), seen( which.size(), 0 );
		std::vector<std::vector<WallPlanes::WallPoint>> pts( which.size() );
		for ( size_t s = 0; s < which.size(); ++s )
		{
			stride[s] = std::max<size_t>( 1, ( inside[s] + 5999999 ) / 6000000 );
			pts[s].reserve( inside[s] / stride[s] + 1 );
		}
		// pass 2: the points, their height over the ground, plants by colour
		const bool rgb = colours && cloud->hasColors();
		for ( unsigned i = 0; i < count; ++i )
		{
			const CCVector3* P = cloud->getPoint( i );
			const std::vector<unsigned>* owners = slotsAt( P->x, P->y );
			if ( !owners ) continue;
			double g = std::numeric_limits<double>::quiet_NaN();
			bool   green = false, done = false;
			float  light = -1.0f; // (26 Nov 2026: the open-face cue's darkness, 0-255; -1 without colours)
			for ( unsigned s : *owners )
			{
				if ( !inBox( boxes[s], P->x, P->y ) || seen[s]++ % stride[s] != 0 ) continue;
				if ( !done )
				{
					g = groundAt( P->x, P->y );
					if ( rgb )
					{
						const ccColor::Rgba& c = cloud->getPointColor( i );
						green = ( 2.0f * c.g - c.r - c.b ) / ( c.r + c.g + c.b + 1.0f ) > 0.08f;
						light = ( static_cast<float>( c.r ) + c.g + c.b ) / 3.0f;
					}
					done = true;
				}
				if ( !std::isfinite( g ) ) continue;
				const float h = static_cast<float>( ( P->z - g ) / scale );
				if ( h < 0.2f ) continue;
				WallPlanes::WallPoint w;
				w.x = static_cast<float>( P->x - boxes[s].x0 );
				w.y = static_cast<float>( P->y - boxes[s].y0 );
				w.z = static_cast<float>( P->z - g );
				w.h = h;
				w.green = green;
				w.bright = light;
				pts[s].push_back( w );
			}
		}
		// each building
		for ( size_t s = 0; s < which.size(); ++s )
		{
			const BuildingOutlines::Building& b = buildings[which[s]];
			Choice& ch = out[s];
			// its height: the 60th percentile of the tallest point a metre square inside its outline, 2.5 m up or more
			{
				const Box& bx = boxes[s];
				const int W = static_cast<int>( ( bx.x1 - bx.x0 ) / scale ) + 1, H = static_cast<int>( ( bx.y1 - bx.y0 ) / scale ) + 1;
				std::vector<float> top( static_cast<size_t>( W ) * H, -1.0f );
				for ( const WallPlanes::WallPoint& w : pts[s] )
				{
					if ( w.green || w.h < 2.5f ) continue;
					const int x = static_cast<int>( w.x / scale ), y = static_cast<int>( w.y / scale );
					if ( x < 0 || y < 0 || x >= W || y >= H ) continue;
					float& t = top[static_cast<size_t>( y ) * W + x];
					t = std::max( t, w.h );
				}
				std::vector<float> tops;
				for ( int y = 0; y < H; ++y )
					for ( int x = 0; x < W; ++x )
					{
						const float t = top[static_cast<size_t>( y ) * W + x];
						if ( t > 0.0f && insideRing( b.outer, bx.x0 + ( x + 0.5 ) * scale, bx.y0 + ( y + 0.5 ) * scale ) ) tops.push_back( t );
					}
				if ( !tops.empty() )
				{
					const size_t k = static_cast<size_t>( 0.6 * ( tops.size() - 1 ) );
					std::nth_element( tops.begin(), tops.begin() + static_cast<std::ptrdiff_t>( k ), tops.end() );
					ch.heightM = tops[k];
				}
			}
			if ( ch.heightM < 2.5 || pts[s].size() < 1000 )
			{
				ch.why = QStringLiteral( "too low or too few points near its walls" );
				continue;
			}
			WallPlanes::Params p;
			p.unit    = scale;
			p.originX = boxes[s].x0;
			p.originY = boxes[s].y0;
			p.height  = ch.heightM;
			p.openFront = openFront;
			p.openFace = openFace;
			p.faceNear = faceNear;
			std::vector<BuildingOutlines::Ring> others;
			for ( size_t k = 0; k < buildings.size(); ++k ) if ( k != which[s] && buildings[k].outer.size() >= 3 ) others.push_back( buildings[k].outer );
			// the others' heights, from this one's points (the 60th percentile of the tallest point a metre square inside each, 2.5 m
			// up or more; 0 where it has none of them): a lower building against it is an annex of its own
			for ( const BuildingOutlines::Ring& o : annexes ? others : std::vector<BuildingOutlines::Ring>() )
			{
				double ox0 = o[0].x, oy0 = o[0].y, ox1 = ox0, oy1 = oy0;
				for ( const BuildingOutlines::Point& q : o ) { ox0 = std::min( ox0, q.x ); oy0 = std::min( oy0, q.y ); ox1 = std::max( ox1, q.x ); oy1 = std::max( oy1, q.y ); }
				double h = 0.0;
				if ( ox1 >= boxes[s].x0 && ox0 <= boxes[s].x1 && oy1 >= boxes[s].y0 && oy0 <= boxes[s].y1 )
				{
					const int W = static_cast<int>( ( ox1 - ox0 ) / scale ) + 1, H = static_cast<int>( ( oy1 - oy0 ) / scale ) + 1;
					std::vector<float> top( static_cast<size_t>( W ) * H, -1.0f );
					for ( const WallPlanes::WallPoint& w : pts[s] )
					{
						if ( w.green || w.h < 2.5f ) continue;
						const double x = w.x + boxes[s].x0, y = w.y + boxes[s].y0;
						if ( x < ox0 || y < oy0 || x > ox1 || y > oy1 ) continue;
						float& t = top[static_cast<size_t>( static_cast<int>( ( y - oy0 ) / scale ) ) * W + static_cast<size_t>( static_cast<int>( ( x - ox0 ) / scale ) )];
						t = std::max( t, w.h );
					}
					std::vector<float> tops;
					for ( int y = 0; y < H; ++y )
						for ( int x = 0; x < W; ++x )
						{
							const float t = top[static_cast<size_t>( y ) * W + x];
							if ( t > 0.0f && insideRing( o, ox0 + ( x + 0.5 ) * scale, oy0 + ( y + 0.5 ) * scale ) ) tops.push_back( t );
						}
					if ( !tops.empty() )
					{
						const size_t q = static_cast<size_t>( 0.6 * ( tops.size() - 1 ) );
						std::nth_element( tops.begin(), tops.begin() + static_cast<std::ptrdiff_t>( q ), tops.end() );
						h = tops[q];
					}
				}
				p.othersHeight.push_back( h );
			}
			std::vector<WallPlanes::WallPoint>& mine = pts[s];
			// (tests: LCM_WALLS_DUMP=<folder> writes each building's points and rings for docs/dev/walldrv.cpp, in its own frame,
			// and the grids as pictures there; with LCM_WALLS_DUMP_BRIGHT each point's light too - walldrv's WALLDRV_BRIGHT)
			if ( const char* dump = std::getenv( "LCM_WALLS_DUMP" ) )
			{
				const std::string stem = std::string( dump ) + "/walls_" + std::to_string( b.label );
				p.debug = stem;
				const size_t nv = std::getenv( "LCM_WALLS_DUMP_BRIGHT" ) ? 5 : 4;
				if ( std::FILE* f = std::fopen( ( stem + "_points.bin" ).c_str(), "wb" ) )
				{
					const int n = static_cast<int>( mine.size() );
					std::fwrite( &n, 4, 1, f );
					for ( const WallPlanes::WallPoint& w : mine )
					{
						const float v[5] = { w.x, w.y, w.z, w.h, w.bright };
						const unsigned char gr = w.green ? 1 : 0;
						std::fwrite( v, 4, nv, f );
						std::fwrite( &gr, 1, 1, f );
					}
					std::fclose( f );
				}
				if ( std::FILE* f = std::fopen( ( stem + "_rings.txt" ).c_str(), "w" ) )
				{
					std::fprintf( f, "seed\n" );
					for ( const BuildingOutlines::Point& q : b.outer ) std::fprintf( f, "%.4f %.4f\n", q.x - p.originX, q.y - p.originY );
					for ( const BuildingOutlines::Ring& o : others )
					{
						std::fprintf( f, "\nother\n" );
						for ( const BuildingOutlines::Point& q : o ) std::fprintf( f, "%.4f %.4f\n", q.x - p.originX, q.y - p.originY );
					}
					std::fprintf( f, "\nheight %.3f unit %.6f\n", ch.heightM, scale );
					std::fclose( f );
				}
			}
			ch.walls = WallPlanes::Find( mine, b.outer, others, p );
			std::vector<WallPlanes::WallPoint>().swap( mine );
			const WallPlanes::Result& r = ch.walls;
			ch.usable = r.footprint.size() >= 3 && r.support >= 0.6 && r.area >= 0.5 * r.seedArea && r.area <= 2.5 * r.seedArea;
			const bool roofPoor = r.seedArea < 0.85 * r.area;
			ch.wallsFirst = ch.usable && ( forceWalls == 1 || ( forceWalls < 0 && roofPoor && r.support >= 0.7 ) );
			ch.why = QString::fromStdString( r.why );
		}
		return out;
	}
}
