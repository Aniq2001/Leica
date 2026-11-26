// A small console driver for BuildingOutlines::BuildWallGrid + Openings (ccBuildingOutlines.cpp), to look at one wall face's
// windows and doors without the application (25 Nov 2026). Built with RT_FULL so the engine draws its picture:
//   cl /O2 /std:c++17 /EHsc /DRT_FULL /I include docs\dev\opendrv.cpp src\ccBuildingOutlines.cpp
//   set RT_WALLDBG=<folder>   (wall_001.ppm: wall grey, dark blue, recessed green, empty red, in front magenta, ground line
//                              yellow, rejected pieces dotted by reason, openings boxed white / orange; WALLDBG lines)
//   opendrv.exe <face.bin>          (OPENDRV_SPECKLE / OPENDRV_SLENDER=<m> / OPENDRV_PIERS / OPENDRV_JOINC: Openings' options)
// face.bin: the dump the outline tool writes with LCM_OUTLINE_DEBUG and LCM_OPENINGS_DUMP=<folder> (one file a face): 10 doubles
// (length, height, cell, unit, door sill, arcade face, A.x, A.y, ex, ey), int32 n, then n records of float u, d, h, bright.
#include "ccBuildingOutlines.h"

#include <cstdio>
#include <cstdlib>
#include <vector>

int main( int argc, char** argv )
{
	if ( argc < 2 ) { std::fprintf( stderr, "opendrv face.bin\n" ); return 2; }
	std::FILE* f = std::fopen( argv[1], "rb" );
	if ( !f ) return 3;
	double head[10] = {};
	int n = 0;
	if ( std::fread( head, sizeof( double ), 10, f ) != 10 || std::fread( &n, 4, 1, f ) != 1 || n <= 0 ) return 3;
	std::vector<BuildingOutlines::WallPoint> pts( static_cast<size_t>( n ) );
	bool bright = false;
	for ( int i = 0; i < n; ++i )
	{
		float r[4];
		if ( std::fread( r, sizeof( float ), 4, f ) != 4 ) return 3;
		pts[static_cast<size_t>( i )].u = r[0];
		pts[static_cast<size_t>( i )].d = r[1];
		pts[static_cast<size_t>( i )].h = r[2];
		pts[static_cast<size_t>( i )].bright = r[3];
		bright = bright || r[3] == r[3];
	}
	std::fclose( f );
	const double L = head[0], H = head[1], cw = head[2], unit = head[3], sill = head[4];
	const BuildingOutlines::WallGrid g = BuildingOutlines::BuildWallGrid( pts, L, H, cw, unit, 0.25 * unit, bright, std::getenv( "OPENDRV_BANDS" ) != nullptr );
	std::printf( "face %.1f m x %.1f m, %d points, grid %d x %d (cell %.2f), arcade %d\n", L / unit, H / unit, n, g.cols, g.rows, cw / unit, head[5] > 0.5 ? 1 : 0 );
	if ( g.cols == 0 ) return 0;
	const std::vector<BuildingOutlines::Opening> ops =
	    BuildingOutlines::Openings( g.wall, g.depth, g.bright, g.front, g.cols, g.rows, cw, unit, 0.35, 8.0, 5.0, sill, std::getenv( "OPENDRV_SPECKLE" ) != nullptr,
	                                std::getenv( "OPENDRV_SLENDER" ) ? std::atof( std::getenv( "OPENDRV_SLENDER" ) ) : 0.0,
	                                std::getenv( "OPENDRV_PIERS" ) != nullptr, nullptr, std::getenv( "OPENDRV_JOINC" ) != nullptr );
	for ( const BuildingOutlines::Opening& o : ops )
	{
		double x0 = 1e30, x1 = -1e30, y0 = 1e30, y1 = -1e30;
		for ( const BuildingOutlines::Point& q : o.outline ) { x0 = std::min( x0, q.x ); x1 = std::max( x1, q.x ); y0 = std::min( y0, q.y ); y1 = std::max( y1, q.y ); }
		// inside the box: the share of cells with the wall's surface (+-0.3 m), sitting back 0.1-0.6 m, deep (over 0.6 m back), no points
		size_t cells = 0, onWall = 0, back = 0, deep = 0, none = 0;
		for ( int cy = static_cast<int>( y0 / cw ); cy < std::min( g.rows, static_cast<int>( y1 / cw ) ); ++cy )
			for ( int cx = static_cast<int>( x0 / cw ); cx < std::min( g.cols, static_cast<int>( x1 / cw ) ); ++cx )
			{
				const size_t c = static_cast<size_t>( cy ) * g.cols + cx;
				const float d = g.depth[c];
				++cells;
				if ( g.wall[c] ) ++onWall;
				if ( d != d ) ++none;
				else if ( d < -0.6 * unit ) ++deep;
				else if ( d < -0.1 * unit ) ++back;
			}
		const double nC = cells ? static_cast<double>( cells ) : 1.0;
		std::printf( "%s u %.2f-%.2f h %.2f-%.2f (%.1f x %.1f m)%s%s%s  wall %.2f back %.2f deep %.2f none %.2f\n", o.door ? "door" : "window", ( x0 - 0.25 * unit ) / unit, ( x1 - 0.25 * unit ) / unit, y0 / unit, y1 / unit,
		             o.width / unit, o.height / unit, o.dark ? " dark" : "", o.recessed ? " recessed" : "", o.behind ? " behind" : "", onWall / nC, back / nC, deep / nC, none / nC );
	}
	return 0;
}
