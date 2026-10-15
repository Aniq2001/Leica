// A console test for BuildingOutlines::FindColumns (the column finder), outside the app.
// Build (Visual Studio prompt, in the qAniqAI folder):  cl /O2 /std:c++17 /EHsc /I include docs\dev\coldrv.cpp src\ccBuildingOutlines.cpp
// Add /DCOLUMNS_DEBUG to print each rejected candidate and why.
// Run:  coldrv points.f32 polys.txt [fill 0.8] [front 1.5] ...   (points: float32 x, y, height above ground)
// coldrv points.f32(x,y,h) polys.txt params... : runs BuildingOutlines::FindColumns per building, prints the columns
// polys.txt: "B name" line, then "T n" + n lines x y (top outline), optional "M n" + n lines (bottom), "A theta"
#include "ccBuildingOutlines.h"
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>
#include <cmath>
#include <vector>
using namespace BuildingOutlines;
int main( int argc, char** argv )
{
	FILE* f = fopen( argv[1], "rb" );
	fseek( f, 0, SEEK_END ); long n = ftell( f ) / 12; fseek( f, 0, SEEK_SET );
	std::vector<float> raw( static_cast<size_t>( n ) * 3 );
	fread( raw.data(), 4, raw.size(), f ); fclose( f );
	ColumnParams p;
	for ( int i = 3; i + 1 < argc; i += 2 )
	{
		const std::string k = argv[i]; const double v = atof( argv[i + 1] );
		if ( k == "fill" ) p.fill = v; else if ( k == "ringShare" ) p.ringShare = v; else if ( k == "minSize" ) p.minSize = v;
		else if ( k == "maxSize" ) p.maxSize = v; else if ( k == "drift" ) p.maxDrift = v; else if ( k == "front" ) p.frontDepth = v;
		else if ( k == "minAbove" ) p.minAbove = static_cast<size_t>( v ); else if ( k == "high" ) p.high = v; else if ( k == "ringIn" ) p.ringIn = v;
	}
	std::ifstream in( argv[2] );
	std::string line, name;
	struct B { std::string name; Ring top, bottom; double theta = 0; };
	std::vector<B> bs;
	while ( std::getline( in, line ) )
	{
		if ( line.empty() ) continue;
		if ( line[0] == 'B' ) { bs.push_back( B() ); bs.back().name = line.substr( 2 ); continue; }
		std::istringstream ss( line ); char t; ss >> t;
		if ( t == 'A' ) { ss >> bs.back().theta; continue; }
		int k; ss >> k;
		Ring& r = ( t == 'T' ) ? bs.back().top : bs.back().bottom;
		for ( int i = 0; i < k; ++i ) { std::getline( in, line ); std::istringstream s2( line ); Point q; s2 >> q.x >> q.y; r.push_back( q ); }
	}
	size_t total = 0;
	ColumnStats st;
	printf( "[\n" );
	bool first = true;
	for ( const B& b : bs )
	{
		double x0 = 1e300, y0 = 1e300, x1 = -1e300, y1 = -1e300;
		for ( const Point& q : b.top ) { x0 = std::min( x0, q.x ); y0 = std::min( y0, q.y ); x1 = std::max( x1, q.x ); y1 = std::max( y1, q.y ); }
		std::vector<ColumnPoint> pts;
		for ( long i = 0; i < n; ++i )
		{
			const double x = raw[3 * i], y = raw[3 * i + 1], h = raw[3 * i + 2];
			if ( x < x0 - 1.0 || x > x1 + 1.0 || y < y0 - 1.0 || y > y1 + 1.0 || h < 0.2 || h > p.high + p.aboveReach ) continue;
			pts.push_back( { x, y, h } );
		}
		std::vector<Column> cs = FindColumns( pts, b.top, b.bottom.size() >= 3 ? &b.bottom : nullptr, b.theta, p, &st );
		total += cs.size();
		for ( const Column& c : cs )
		{
			printf( "%s{\"b\": \"%s\", \"x\": %.3f, \"y\": %.3f, \"w\": %.2f, \"d\": %.2f, \"round\": %d, \"one\": %d, \"ring\": [", first ? "" : ",\n", b.name.c_str(), c.cx, c.cy, c.width, c.depth, c.round, c.oneSide );
			first = false;
			for ( size_t i = 0; i < c.outline.size(); ++i ) printf( "%s[%.3f, %.3f]", i ? ", " : "", c.outline[i].x, c.outline[i].y );
			printf( "]}" );
		}
	}
	printf( "\n]\n" );
	fprintf( stderr, "columns %zu | candidates %zu too big %zu too small %zu not in front %zu not alone %zu not straight %zu holds nothing %zu\n",
	         total, st.candidates, st.tooBig, st.tooSmall, st.notInFront, st.notAlone, st.notStraight, st.holdsNothing );
}
