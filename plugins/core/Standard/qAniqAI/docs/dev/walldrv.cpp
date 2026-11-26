// A small console driver for WallPlanes::Find (ccWallPlanes.cpp), to try the wall-plane footprint on a dump of points
// without the application (23 Nov 2026).
//   cl /O2 /std:c++17 /EHsc /I include docs\dev\walldrv.cpp src\ccWallPlanes.cpp src\ccBuildingOutlines.cpp
//   walldrv.exe <points.bin> <rings.txt> <out.txt> [height_m] [unit] [no_arcade]
// points.bin: int32 n, then n records of float x, y, z, h and uint8 green (x y z relative to the rings' frame); with WALLDRV_BRIGHT
// set, float x, y, z, h, bright (0-255, -1 unknown) and uint8 green. WALLDRV_OPENFACE=1/2/3: the open-face cue (Params::openFace).
// rings.txt: "seed" then x y lines, then "other" blocks of x y lines (one ring each), blank lines between.
// out.txt: the footprint, the overhang strips and each wall (its ends, fit, seen share, runs), and the summary line.
#include "ccWallPlanes.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

int main( int argc, char** argv )
{
	if ( argc < 4 )
	{
		std::fprintf( stderr, "walldrv points.bin rings.txt out.txt [height_m] [unit] [no_arcade]\n" );
		return 2;
	}
	std::FILE* f = std::fopen( argv[1], "rb" );
	if ( !f ) return 3;
	int n = 0;
	if ( std::fread( &n, 4, 1, f ) != 1 ) return 3;
	std::vector<WallPlanes::WallPoint> pts( static_cast<size_t>( n ) );
	for ( int i = 0; i < n; ++i )
	{
		float v[5] = { 0.0f, 0.0f, 0.0f, 0.0f, -1.0f };
		unsigned char gr = 0;
		const size_t nv = std::getenv( "WALLDRV_BRIGHT" ) ? 5 : 4;
		if ( std::fread( v, 4, nv, f ) != nv || std::fread( &gr, 1, 1, f ) != 1 ) return 4;
		pts[static_cast<size_t>( i )] = { v[0], v[1], v[2], v[3], gr != 0, v[4] };
	}
	std::fclose( f );
	BuildingOutlines::Ring seed;
	std::vector<BuildingOutlines::Ring> others;
	{
		std::ifstream in( argv[2] );
		std::string line;
		BuildingOutlines::Ring* cur = nullptr;
		while ( std::getline( in, line ) )
		{
			if ( line.rfind( "seed", 0 ) == 0 ) { cur = &seed; continue; }
			if ( line.rfind( "other", 0 ) == 0 ) { others.emplace_back(); cur = &others.back(); continue; }
			double x, y;
			std::istringstream ss( line );
			if ( cur && ( ss >> x >> y ) ) cur->push_back( { x, y } );
		}
	}
	WallPlanes::Params p;
	p.height = argc > 4 ? std::atof( argv[4] ) : 10.0;
	p.unit   = argc > 5 ? std::atof( argv[5] ) : 1.0;
	if ( argc > 6 && std::strcmp( argv[6], "no_arcade" ) == 0 ) p.arcadeDepth = 0.0;
	if ( std::getenv( "WALLDRV_DEBUG" ) ) p.debug = std::getenv( "WALLDRV_DEBUG" );
	if ( std::getenv( "WALLDRV_OPENFACE" ) ) p.openFace = std::atoi( std::getenv( "WALLDRV_OPENFACE" ) );
	const WallPlanes::Result r = WallPlanes::Find( pts, seed, others, p );
	std::FILE* o = std::fopen( argv[3], "w" );
	std::fprintf( o, "summary %s\n", r.why.c_str() );
	std::fprintf( o, "area %.2f seed %.2f support %.3f main %.4f\n", r.area, r.seedArea, r.support, r.mainDirection );
	std::fprintf( o, "footprint %zu\n", r.footprint.size() );
	for ( const auto& q : r.footprint ) std::fprintf( o, "%.4f %.4f\n", q.x, q.y );
	for ( const auto& ring : r.overhangs )
	{
		std::fprintf( o, "overhang %zu\n", ring.size() );
		for ( const auto& q : ring ) std::fprintf( o, "%.4f %.4f\n", q.x, q.y );
	}
	for ( const auto& w : r.walls )
	{
		std::fprintf( o, "wall %.4f %.4f %.4f %.4f fitted %d rms %.3f points %zu seen %.2f z %.2f %.2f runs %zu faces %zu\n", w.a.x, w.a.y, w.b.x, w.b.y, w.fitted ? 1 : 0,
		              w.rms, w.points, w.seen, w.zLow, w.zHigh, w.runs.size(), w.faces.size() );
	}
	std::vector<WallPlanes::MainSide> sides = WallPlanes::MainSides( r.footprint, p.unit );
	for ( const auto& s : sides ) std::fprintf( o, "side %zu %zu %.4f %.4f %.4f %.4f %.2f\n", s.first, s.last, s.ax, s.ay, s.bx, s.by, s.length );
	std::fclose( o );
	std::printf( "%s\narea %.1f m2 (outline %.1f), %zu corners, support %.2f, %zu main sides, overhang strips %.1f m2, kept in as solid fronts %.1f m2\n", r.why.c_str(), r.area,
	             r.seedArea, r.footprint.size(), r.support, sides.size(), r.overhangArea, r.solidFrontArea );
	return 0;
}
