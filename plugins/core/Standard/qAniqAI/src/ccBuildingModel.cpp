//##########################################################################
//#  Leica Cloud Mapper AI - a building model from a photo (or from the     #
//#  sizes the user gave): walls, windows, door, roof, one texture; and     #
//#  the model as points (to save as LAS)                                   #
//##########################################################################

#include "ccModelTools.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace ModelTools
{
namespace
{
	struct V3
	{
		double x = 0.0, y = 0.0, z = 0.0;
	};
	V3 operator+( const V3& a, const V3& b ) { return { a.x + b.x, a.y + b.y, a.z + b.z }; }
	V3 operator-( const V3& a, const V3& b ) { return { a.x - b.x, a.y - b.y, a.z - b.z }; }
	V3 operator*( const V3& a, double k ) { return { a.x * k, a.y * k, a.z * k }; }
	double length( const V3& a ) { return std::sqrt( a.x * a.x + a.y * a.y + a.z * a.z ); }
	V3 unit( const V3& a )
	{
		const double l = length( a );
		return l > 0.0 ? a * ( 1.0 / l ) : a;
	}

	//! One flat face of the building: its corners in its own plane - s to the right and t up as seen from outside,
	//! counter-clockwise - placed at o + s u + t v. Drawn on the texture in its rectangle [0, w] x [0, h]
	struct Face
	{
		V3 o, u, v;
		std::vector<std::array<double, 2>> corners;
		double w = 0.0, h = 0.0;
		int    kind     = 0;     //!< 0 a wall, 1 a pitched roof, 2 a flat roof, 3 plain wall colour (the parapet's inside)
		int    windows  = 0;     //!< per storey
		bool   front    = false; //!< the door
		int    side     = -1;    //!< a wall: 0 the front, 1 the back, 2 the left side, 3 the right side (its photo)
		double wallTop  = 0.0;   //!< the storeys end here (the windows below it)
		int    rx = 0, ry = 0, rw = 0, rh = 0; //!< its rectangle on the texture (pixels; ry the top row)
	};

	//! A small, steady variation of a colour (render and wall surfaces look flat and fake without it)
	int grain( int x, int y )
	{
		uint32_t h = static_cast<uint32_t>( x ) * 374761393u + static_cast<uint32_t>( y ) * 668265263u;
		h = ( h ^ ( h >> 13 ) ) * 1274126177u;
		return static_cast<int>( ( h ^ ( h >> 16 ) ) & 15u ) - 7;
	}

	//! The texture being painted, and one face's rectangle on it in metres
	struct Painter
	{
		int width = 0, height = 0;
		std::vector<unsigned char>* rgb = nullptr;
		const Face* face = nullptr;

		void pixel( int x, int y, const unsigned char c[3], int shade )
		{
			unsigned char* p = &( *rgb )[( static_cast<size_t>( y ) * width + x ) * 3];
			for ( int k = 0; k < 3; ++k ) p[k] = static_cast<unsigned char>( std::max( 0, std::min( 255, c[k] + shade ) ) );
		}
		int px( double s ) const { return face->rx + static_cast<int>( std::lround( s / face->w * face->rw ) ); }
		int py( double t ) const { return face->ry + static_cast<int>( std::lround( ( face->h - t ) / face->h * face->rh ) ); }
		//! [s0, s1] x [t0, t1] of the face in a colour; 'texture' adds grain, 'fade' darkens towards t0 (glass)
		void rect( double s0, double t0, double s1, double t1, const unsigned char c[3], bool texture = true, int fade = 0 )
		{
			const int x0 = std::max( face->rx, px( std::min( s0, s1 ) ) ), x1 = std::min( face->rx + face->rw, px( std::max( s0, s1 ) ) );
			const int y0 = std::max( face->ry, py( std::max( t0, t1 ) ) ), y1 = std::min( face->ry + face->rh, py( std::min( t0, t1 ) ) );
			for ( int y = y0; y < y1; ++y )
			{
				const int f = ( fade && y1 > y0 + 1 ) ? ( fade * ( y - y0 ) ) / ( y1 - y0 - 1 ) - fade / 2 : 0;
				for ( int x = x0; x < x1; ++x ) pixel( x, y, c, ( texture ? grain( x, y ) : 0 ) - f );
			}
		}
	};

	//! A window: its frame, the glass (lighter at the top: the sky in it), a bar down the middle and one across
	void paintWindow( Painter& p, const BuildingSpec& spec, double cx, double z0, double w, double h )
	{
		const double f = 0.08;
		p.rect( cx - w / 2 - f, z0 - f, cx + w / 2 + f, z0 + h + f, spec.frame, false );
		p.rect( cx - w / 2, z0, cx + w / 2, z0 + h, spec.glass, false, 46 );
		if ( w > 0.8 ) p.rect( cx - 0.03, z0, cx + 0.03, z0 + h, spec.frame, false );
		if ( h > 1.0 ) p.rect( cx - w / 2, z0 + 0.7 * h - 0.03, cx + w / 2, z0 + 0.7 * h + 0.03, spec.frame, false );
		// (the sill, a little darker than the wall)
		unsigned char sill[3] = { static_cast<unsigned char>( spec.wall[0] * 0.8 ), static_cast<unsigned char>( spec.wall[1] * 0.8 ),
		                          static_cast<unsigned char>( spec.wall[2] * 0.8 ) };
		p.rect( cx - w / 2 - 0.12, z0 - f - 0.06, cx + w / 2 + 0.12, z0 - f, sill, false );
	}

	//! Where the door is along the front (its middle), and how wide it is
	void doorPlace( const BuildingSpec& spec, double frontWidth, double& middle, double& width )
	{
		width  = spec.shopfront ? 1.8 : 1.1;
		middle = spec.door == 2 ? std::max( 0.9 + width / 2, 0.2 * frontWidth )
		       : spec.door == 3 ? std::min( frontWidth - 0.9 - width / 2, 0.8 * frontWidth )
		                        : frontWidth / 2;
	}

	//! A wall's photo stretched over [0, w] x [0, top] of its face
	void paintPhoto( Painter& p, const BuildingSpec::WallPhoto& photo, double top )
	{
		const int x0 = p.px( 0.0 ), x1 = p.px( p.face->w ), y0 = p.py( top ), y1 = p.py( 0.0 );
		for ( int y = std::max( y0, p.face->ry ); y < std::min( y1, p.face->ry + p.face->rh ); ++y )
		{
			const double fy = ( y + 0.5 - y0 ) / std::max( 1, y1 - y0 ) * photo.height - 0.5;
			const int    iy = std::max( 0, std::min( photo.height - 2, static_cast<int>( std::floor( fy ) ) ) );
			const double ty = std::max( 0.0, std::min( 1.0, fy - iy ) );
			for ( int x = std::max( x0, p.face->rx ); x < std::min( x1, p.face->rx + p.face->rw ); ++x )
			{
				const double fx = ( x + 0.5 - x0 ) / std::max( 1, x1 - x0 ) * photo.width - 0.5;
				const int    ix = std::max( 0, std::min( photo.width - 2, static_cast<int>( std::floor( fx ) ) ) );
				const double tx = std::max( 0.0, std::min( 1.0, fx - ix ) );
				unsigned char c[3];
				for ( int k = 0; k < 3; ++k )
				{
					auto at = [&]( int xx, int yy ) { return photo.rgb[( static_cast<size_t>( yy ) * photo.width + xx ) * 3 + k]; };
					const double v = ( at( ix, iy ) * ( 1 - tx ) + at( ix + 1, iy ) * tx ) * ( 1 - ty ) + ( at( ix, iy + 1 ) * ( 1 - tx ) + at( ix + 1, iy + 1 ) * tx ) * ty;
					c[k] = static_cast<unsigned char>( std::max( 0.0, std::min( 255.0, v + 0.5 ) ) );
				}
				p.pixel( x, y, c, 0 );
			}
		}
	}

	void paintFace( Painter& p, const BuildingSpec& spec )
	{
		const Face& f = *p.face;
		if ( f.kind == 1 || f.kind == 2 ) // a roof: tiles in courses (pitched), or a plain slab with a little grain (flat)
		{
			p.rect( 0.0, 0.0, f.w, f.h, spec.roofColour );
			if ( f.kind == 1 )
			{
				const unsigned char dark[3] = { static_cast<unsigned char>( spec.roofColour[0] * 0.72 ), static_cast<unsigned char>( spec.roofColour[1] * 0.72 ),
				                                static_cast<unsigned char>( spec.roofColour[2] * 0.72 ) };
				for ( double t = 0.33; t < f.h; t += 0.33 ) p.rect( 0.0, t - 0.035, f.w, t, dark );
			}
			return;
		}
		p.rect( 0.0, 0.0, f.w, f.h, spec.wall );
		if ( f.kind == 3 ) return;
		const double top = f.wallTop;
		const bool   photo = f.side >= 0 && f.side < 4 && spec.photos[f.side].valid();
		if ( photo )
		{
			paintPhoto( p, spec.photos[f.side], top );
		}
		else
		{
			p.rect( 0.0, 0.0, f.w, 0.35, spec.base ); // the plinth
			const int    storeys = std::max( 1, spec.storeys );
			const double sh      = top / storeys;
			const double wh      = std::max( 0.4, std::min( spec.windowHeight, sh - spec.sill - 0.35 ) );
			const double ww      = std::max( 0.4, std::min( spec.windowWidth, f.w / std::max( 1, f.windows ) - 0.6 ) );
			double doorMiddle = 0.0, doorWidth = 0.0;
			doorPlace( spec, f.w, doorMiddle, doorWidth );
			const bool hasDoor = f.front && spec.door != 0;
			for ( int k = 0; k < storeys; ++k )
			{
				const double z0 = k * sh;
				if ( f.front && k == 0 && spec.shopfront )
				{
					// a shop: glazed all along, a bar every 2.4 m
					const double g0 = 0.35, g1 = std::min( sh - 0.4, 3.0 );
					p.rect( 0.25, g0 - 0.08, f.w - 0.25, g1 + 0.08, spec.frame, false );
					p.rect( 0.33, g0, f.w - 0.33, g1, spec.glass, false, 40 );
					const int bars = std::max( 1, static_cast<int>( std::lround( ( f.w - 0.66 ) / 2.4 ) ) );
					for ( int b = 1; b < bars; ++b )
					{
						const double s = 0.33 + ( f.w - 0.66 ) * b / bars;
						p.rect( s - 0.05, g0, s + 0.05, g1, spec.frame, false );
					}
					continue;
				}
				for ( int i = 0; i < f.windows; ++i )
				{
					const double cx = f.w * ( i + 0.5 ) / f.windows;
					if ( hasDoor && k == 0 && std::fabs( cx - doorMiddle ) < ( ww + doorWidth ) / 2 + 0.3 ) continue;
					paintWindow( p, spec, cx, z0 + spec.sill, ww, wh );
				}
			}
			if ( hasDoor )
			{
				const double dh = std::min( 2.2, sh - 0.3 );
				p.rect( doorMiddle - doorWidth / 2 - 0.1, 0.0, doorMiddle + doorWidth / 2 + 0.1, dh + 0.1, spec.frame, false );
				p.rect( doorMiddle - doorWidth / 2, 0.0, doorMiddle + doorWidth / 2, dh, spec.doorColour );
				const unsigned char handle[3] = { 200, 190, 150 };
				const double hx = doorMiddle + doorWidth / 2 - 0.15;
				p.rect( hx - 0.03, 1.0, hx + 0.03, 1.1, handle, false );
			}
		}
		// the cornice at the top of the storeys
		if ( f.h > top + 0.05 || !photo )
		{
			const unsigned char dark[3] = { static_cast<unsigned char>( spec.wall[0] * 0.78 ), static_cast<unsigned char>( spec.wall[1] * 0.78 ),
			                                static_cast<unsigned char>( spec.wall[2] * 0.78 ) };
			p.rect( 0.0, top - 0.12, f.w, top + 0.04, dark );
		}
	}

	//! A photo's plain white background (a picture drawn from a scan, a cut-out photo: white all round the building)
	//! filled with the nearest colour of the building, so a wall or roof edge that reaches past the building's outline on
	//! its photo is painted in the building's colours, not white
	void fillBackground( BuildingSpec::WallPhoto& photo )
	{
		if ( !photo.valid() ) return;
		const int w = photo.width, h = photo.height;
		const size_t n = static_cast<size_t>( w ) * h;
		// the background's colour: the top row's middle colour, when it is a plain light one (a picture drawn from a scan:
		// 254, 255, 249 after JPEG - the Police Station's, 2 Nov; a photo's sky is left as it is)
		int ground[3] = { 0, 0, 0 };
		for ( int c = 0; c < 3; ++c )
		{
			std::vector<unsigned char> row( w );
			for ( int x = 0; x < w; ++x ) row[x] = photo.rgb[static_cast<size_t>( x ) * 3 + c];
			std::nth_element( row.begin(), row.begin() + w / 2, row.end() );
			ground[c] = row[w / 2];
		}
		if ( std::min( { ground[0], ground[1], ground[2] } ) < 235 ) return;
		std::vector<unsigned char> bg( n, 0 ); // 1: the background's colour, joined to the picture's edge through it
		auto white = [&]( size_t k )
		{
			for ( int c = 0; c < 3; ++c )
				if ( std::abs( photo.rgb[k * 3 + c] - ground[c] ) > 8 ) return false;
			return true;
		};
		if ( !white( 0 ) && !white( static_cast<size_t>( w - 1 ) ) ) return; // (a top corner is background: not a light roof filling the row)
		std::vector<size_t> queue;
		auto seed = [&]( int x, int y )
		{
			const size_t k = static_cast<size_t>( y ) * w + x;
			if ( !bg[k] && white( k ) ) { bg[k] = 1; queue.push_back( k ); }
		};
		for ( int x = 0; x < w; ++x ) { seed( x, 0 ); seed( x, h - 1 ); }
		for ( int y = 0; y < h; ++y ) { seed( 0, y ); seed( w - 1, y ); }
		for ( size_t q = 0; q < queue.size(); ++q )
		{
			const int x = static_cast<int>( queue[q] % w ), y = static_cast<int>( queue[q] / w );
			if ( x > 0 ) seed( x - 1, y );
			if ( x + 1 < w ) seed( x + 1, y );
			if ( y > 0 ) seed( x, y - 1 );
			if ( y + 1 < h ) seed( x, y + 1 );
		}
		if ( queue.empty() || queue.size() >= n ) return;
		// (and the light fringe round the building - the JPEG's blur of its edge - two pixels deep: filled from it, the
		// background came out a pale streak)
		for ( int pass = 0; pass < 2; ++pass )
		{
			std::vector<size_t> fringe;
			for ( size_t k = 0; k < n; ++k )
			{
				if ( bg[k] || std::min( { photo.rgb[k * 3], photo.rgb[k * 3 + 1], photo.rgb[k * 3 + 2] } ) < 215 ) continue;
				const int x = static_cast<int>( k % w ), y = static_cast<int>( k / w );
				if ( ( x > 0 && bg[k - 1] ) || ( x + 1 < w && bg[k + 1] ) || ( y > 0 && bg[k - w] ) || ( y + 1 < h && bg[k + w] ) ) fringe.push_back( k );
			}
			for ( size_t k : fringe ) bg[k] = 1;
		}
		// outwards from the building, a ring at a time, each white pixel taking a neighbour's colour
		queue.clear();
		for ( size_t k = 0; k < n; ++k )
			if ( !bg[k] ) queue.push_back( k );
		for ( size_t q = 0; q < queue.size(); ++q )
		{
			const size_t k = queue[q];
			const int x = static_cast<int>( k % w ), y = static_cast<int>( k / w );
			const int nx[4] = { x - 1, x + 1, x, x }, ny[4] = { y, y, y - 1, y + 1 };
			for ( int e = 0; e < 4; ++e )
			{
				if ( nx[e] < 0 || ny[e] < 0 || nx[e] >= w || ny[e] >= h ) continue;
				const size_t m = static_cast<size_t>( ny[e] ) * w + nx[e];
				if ( !bg[m] ) continue;
				bg[m] = 0;
				for ( int c = 0; c < 3; ++c ) photo.rgb[m * 3 + c] = photo.rgb[k * 3 + c];
				queue.push_back( m );
			}
		}
	}

	//! A face from its corners in its plane (the size of its rectangle from them)
	Face makeFace( const V3& o, const V3& u, const V3& v, const std::vector<std::array<double, 2>>& corners, int kind )
	{
		Face f;
		f.o = o;
		f.u = unit( u );
		f.v = unit( v );
		f.corners = corners;
		f.kind = kind;
		for ( const auto& c : corners )
		{
			f.w = std::max( f.w, c[0] );
			f.h = std::max( f.h, c[1] );
		}
		return f;
	}

	//! The faces' rectangles on one texture - rows of rectangles, about 50 pixels a metre (less for a large building) -
	//! and each face drawn on its own; false when they do not fit in 4096 x 4096
	bool paintFaces( std::vector<Face>& faces, const BuildingSpec& spec, Texture& texture )
	{
		double ppm = 50.0;
		int    atlasW = 0, atlasH = 0;
		for ( int attempt = 0; attempt < 12; ++attempt )
		{
			int widest = 0;
			for ( Face& f : faces )
			{
				f.rw = std::max( 2, static_cast<int>( std::ceil( f.w * ppm ) ) );
				f.rh = std::max( 2, static_cast<int>( std::ceil( f.h * ppm ) ) );
				widest = std::max( widest, f.rw );
			}
			atlasW = std::max( 1024, widest + 4 );
			if ( atlasW > 4096 ) { ppm *= 0.8; continue; }
			std::vector<size_t> order( faces.size() );
			for ( size_t i = 0; i < order.size(); ++i ) order[i] = i;
			std::stable_sort( order.begin(), order.end(), [&]( size_t a, size_t b ) { return faces[a].rh > faces[b].rh; } );
			int x = 2, y = 2, row = 0;
			for ( size_t i : order )
			{
				Face& f = faces[i];
				if ( x + f.rw + 2 > atlasW ) { x = 2; y += row + 4; row = 0; }
				f.rx = x;
				f.ry = y;
				x += f.rw + 4;
				row = std::max( row, f.rh );
			}
			atlasH = y + row + 2;
			if ( atlasH <= 4096 ) break;
			ppm *= 0.8;
		}
		if ( atlasW > 4096 || atlasH > 4096 ) return false;
		texture.width  = atlasW;
		texture.height = atlasH;
		texture.rgb.assign( static_cast<size_t>( atlasW ) * atlasH * 3, 200 );
		Painter painter;
		painter.width  = atlasW;
		painter.height = atlasH;
		painter.rgb    = &texture.rgb;
		for ( const Face& f : faces )
		{
			painter.face = &f;
			paintFace( painter, spec );
		}
		return true;
	}

	//! A point [s, t] of a face: where it is (in 'metre' units) and where on the texture
	struct FacePoint
	{
		const Face* face = nullptr;
		double metre = 1.0;
		int    atlasW = 1, atlasH = 1;
		V3 at( double s, double t ) const { return ( face->o + face->u * s + face->v * t ) * metre; }
		void uv( double s, double t, float& u, float& v ) const
		{
			u = static_cast<float>( ( face->rx + s / face->w * face->rw ) / atlasW );
			v = static_cast<float>( 1.0 - ( face->ry + ( face->h - t ) / face->h * face->rh ) / atlasH );
		}
	};

	unsigned addVertex( Mesh& mesh, const V3& p )
	{
		mesh.xyz.push_back( static_cast<float>( p.x ) );
		mesh.xyz.push_back( static_cast<float>( p.y ) );
		mesh.xyz.push_back( static_cast<float>( p.z ) );
		return static_cast<unsigned>( mesh.xyz.size() / 3 - 1 );
	}

	//! A triangle of vertices a, b, c, at [s, t] sa, sb, sc of a face on the texture
	void addTriangle( Mesh& mesh, Texture& texture, const FacePoint& fp, unsigned a, unsigned b, unsigned c,
	                  const std::array<double, 2>& sa, const std::array<double, 2>& sb, const std::array<double, 2>& sc )
	{
		for ( const auto& [index, st] : { std::make_pair( a, sa ), std::make_pair( b, sb ), std::make_pair( c, sc ) } )
		{
			mesh.triangles.push_back( index );
			float u = 0.0f, v = 0.0f;
			fp.uv( st[0], st[1], u, v );
			texture.uv.push_back( u );
			texture.uv.push_back( v );
		}
	}

	//! A face's flat outline under a top line: the strips from the ground (t = 0) up to 'top' ([s, t], s rising)
	void addUnderTop( Mesh& mesh, Texture& texture, const FacePoint& fp, const std::vector<std::array<double, 2>>& top )
	{
		std::vector<unsigned> ground, upper;
		for ( const auto& p : top )
		{
			ground.push_back( addVertex( mesh, fp.at( p[0], 0.0 ) ) );
			upper.push_back( addVertex( mesh, fp.at( p[0], p[1] ) ) );
		}
		for ( size_t i = 0; i + 1 < top.size(); ++i )
		{
			const std::array<double, 2> a{ top[i][0], 0.0 }, b{ top[i + 1][0], 0.0 };
			if ( top[i + 1][1] > 1e-6 ) addTriangle( mesh, texture, fp, ground[i], ground[i + 1], upper[i + 1], a, b, top[i + 1] );
			if ( top[i][1] > 1e-6 ) addTriangle( mesh, texture, fp, ground[i], upper[i + 1], upper[i], a, top[i + 1], top[i] );
		}
	}

	//! A building with a curved roof: its front's outline carried straight back through the depth - the front and the back
	//! flat (the photo on them), the top one curved surface in the roof's colour, a wall at each end as high as the outline
	//! is there
	bool curvedBuilding( const BuildingSpec& given, double metre, Mesh& mesh, Texture& texture )
	{
		BuildingSpec spec = given;
		const double W = std::max( 2.0, spec.width ), D = std::max( 2.0, spec.depth );
		const double H = std::max( 1, std::min( 60, spec.storeys ) ) * std::max( 2.2, std::min( 8.0, spec.storeyHeight ) ); // the eaves
		std::vector<std::array<double, 2>> line; // [s, t] along the front
		const bool traced = spec.outline.size() >= 3;
		if ( traced )
		{
			const double s0 = spec.outline.front()[0], s1 = spec.outline.back()[0];
			if ( s1 - s0 <= 1e-6 ) return false;
			for ( const auto& p : spec.outline ) line.push_back( { ( p[0] - s0 ) / ( s1 - s0 ) * W, std::max( 0.0, p[1] ) } );
		}
		else // an arch from the eaves to the roof's top
		{
			const double rh = spec.roofHeight > 0.0 ? std::min( spec.roofHeight, W ) : W / 4.0;
			for ( int i = 0; i <= 48; ++i )
			{
				const double x = 2.0 * i / 48 - 1.0;
				line.push_back( { W * i / 48, H + rh * std::sqrt( std::max( 0.0, 1.0 - x * x ) ) } );
			}
		}
		double top = 0.0;
		for ( const auto& p : line ) top = std::max( top, p[1] );
		if ( top < 0.5 ) return false;
		// the back: its own photo, or the front's turned round (a guess: the same building seen from behind)
		if ( !spec.photos[1].valid() && spec.photos[0].valid() )
		{
			const BuildingSpec::WallPhoto& f = spec.photos[0];
			BuildingSpec::WallPhoto& b = spec.photos[1];
			b = f;
			for ( int y = 0; y < f.height; ++y )
				for ( int x = 0; x < f.width; ++x )
					for ( int k = 0; k < 3; ++k )
						b.rgb[( static_cast<size_t>( y ) * f.width + x ) * 3 + k] = f.rgb[( static_cast<size_t>( y ) * f.width + ( f.width - 1 - x ) ) * 3 + k];
		}
		const V3 X{ 1, 0, 0 }, Y{ 0, 1, 0 }, Z{ 0, 0, 1 }, nX{ -1, 0, 0 }, nY{ 0, -1, 0 };
		auto wall = [&]( const V3& o, const V3& u, double w, double h, int side, double photoTop )
		{
			// (no photo under an arch: the wall drawn storey by storey with its windows, as on a box building; beside a
			// traced outline, its plain colour)
			const bool photo = spec.photos[side].valid(), drawn = !photo && !traced;
			Face f = makeFace( o, u, Z, { { 0, 0 }, { w, 0 }, { w, h }, { 0, h } }, photo || drawn ? 0 : 3 );
			f.side    = side;
			f.wallTop = drawn ? std::min( H, h ) : photoTop;
			f.windows = drawn ? std::max( 0, side < 2 ? spec.frontWindows : spec.sideWindows ) : 0;
			f.front   = drawn && side == 0;
			return f;
		};
		// the faces: 0 the front, 1 the back, 2 the curved top (unrolled: along the outline x the depth), 3 and 4 the ends
		std::vector<Face> faces;
		faces.push_back( wall( { 0, 0, 0 }, X, W, top, 0, traced ? top : H ) );
		faces.push_back( wall( { W, D, 0 }, nX, W, top, 1, traced ? top : H ) );
		double along = 0.0;
		std::vector<double> run( line.size(), 0.0 );
		for ( size_t i = 1; i < line.size(); ++i ) run[i] = along += std::hypot( line[i][0] - line[i - 1][0], line[i][1] - line[i - 1][1] );
		faces.push_back( makeFace( { 0, 0, 0 }, X, Y, { { 0, 0 }, { std::max( 0.1, along ), 0 }, { std::max( 0.1, along ), D }, { 0, D } }, 2 ) );
		const double leftH = line.front()[1], rightH = line.back()[1];
		if ( leftH > 0.05 ) faces.push_back( wall( { 0, D, 0 }, nY, D, leftH, 2, leftH ) );
		if ( rightH > 0.05 ) faces.push_back( wall( { W, 0, 0 }, Y, D, rightH, 3, rightH ) );
		if ( !paintFaces( faces, spec, texture ) ) return false;

		FacePoint fp;
		fp.metre  = metre;
		fp.atlasW = texture.width;
		fp.atlasH = texture.height;
		// the front, and the back (its s from the right-hand end)
		fp.face = &faces[0];
		addUnderTop( mesh, texture, fp, line );
		std::vector<std::array<double, 2>> back;
		for ( auto it = line.rbegin(); it != line.rend(); ++it ) back.push_back( { W - ( *it )[0], ( *it )[1] } );
		fp.face = &faces[1];
		addUnderTop( mesh, texture, fp, back );
		// the top: one surface, its corners shared (smooth shading over the curve)
		fp.face = &faces[2];
		std::vector<unsigned> atFront, atBack;
		for ( const auto& p : line )
		{
			atFront.push_back( addVertex( mesh, V3{ p[0], 0.0, p[1] } * metre ) );
			atBack.push_back( addVertex( mesh, V3{ p[0], D, p[1] } * metre ) );
		}
		for ( size_t i = 0; i + 1 < line.size(); ++i )
		{
			if ( run[i + 1] - run[i] < 1e-9 ) continue;
			addTriangle( mesh, texture, fp, atFront[i], atFront[i + 1], atBack[i + 1], { run[i], 0.0 }, { run[i + 1], 0.0 }, { run[i + 1], D } );
			addTriangle( mesh, texture, fp, atFront[i], atBack[i + 1], atBack[i], { run[i], 0.0 }, { run[i + 1], D }, { run[i], D } );
		}
		// the ends: rectangles
		for ( size_t k = 3; k < faces.size(); ++k )
		{
			fp.face = &faces[k];
			const Face& f = faces[k];
			unsigned v[4];
			for ( int c = 0; c < 4; ++c ) v[c] = addVertex( mesh, fp.at( f.corners[c][0], f.corners[c][1] ) );
			addTriangle( mesh, texture, fp, v[0], v[1], v[2], f.corners[0], f.corners[1], f.corners[2] );
			addTriangle( mesh, texture, fp, v[0], v[2], v[3], f.corners[0], f.corners[2], f.corners[3] );
		}
		return !mesh.triangles.empty();
	}

	//! A height along a line of [s, t] points (s rising), straight between them; 0 past its ends
	double heightAt( const std::vector<std::array<double, 2>>& line, double s )
	{
		if ( line.empty() || s < line.front()[0] - 1e-9 || s > line.back()[0] + 1e-9 ) return 0.0;
		const auto it = std::lower_bound( line.begin(), line.end(), s, []( const std::array<double, 2>& p, double v ) { return p[0] < v; } );
		if ( it == line.begin() ) return line.front()[1];
		if ( it == line.end() ) return line.back()[1];
		const auto& b = *it;
		const auto& a = *( it - 1 );
		return b[0] - a[0] < 1e-12 ? std::max( a[1], b[1] ) : a[1] + ( s - a[0] ) / ( b[0] - a[0] ) * ( b[1] - a[1] );
	}

	//! A curved building seen from more than the front: a height over every spot of its plan - the lower of the front's
	//! outline over its x and the side's over its y (what both photos allow), or, for a building the same from every
	//! side, the front's outline turned round its middle - with walls round its edge; each triangle painted from the
	//! photo it faces most (the front, the back, a side), or in the roof's colour where it faces up
	bool hullBuilding( const BuildingSpec& given, double metre, Mesh& mesh, Texture& texture )
	{
		BuildingSpec spec = given;
		const bool round = spec.roundPlan || spec.sideOutline.size() < 3;
		const double W = std::max( 2.0, spec.width ), D = round ? W : std::max( 2.0, spec.depth );
		// the outlines over [0, W] and [0, D]
		auto scaled = []( const std::vector<std::array<double, 2>>& in, double length )
		{
			std::vector<std::array<double, 2>> out;
			const double s0 = in.front()[0], s1 = in.back()[0];
			for ( const auto& p : in ) out.push_back( { ( p[0] - s0 ) / std::max( 1e-9, s1 - s0 ) * length, std::max( 0.0, p[1] ) } );
			return out;
		};
		const std::vector<std::array<double, 2>> front = scaled( spec.outline, W );
		const std::vector<std::array<double, 2>> side  = round ? front : scaled( spec.sideOutline, D );
		double topF = 0.0, topS = 0.0;
		for ( const auto& p : front ) topF = std::max( topF, p[1] );
		for ( const auto& p : side ) topS = std::max( topS, p[1] );
		if ( topF < 0.5 || topS < 0.5 ) return false;
		// the photos for every side: the back the front's turned round, a side the front's (a guess: it looks the same)
		if ( !spec.photos[0].valid() ) return false;
		if ( !spec.photos[1].valid() )
		{
			const BuildingSpec::WallPhoto& f = spec.photos[0];
			BuildingSpec::WallPhoto& b = spec.photos[1];
			b = f;
			for ( int y = 0; y < f.height; ++y )
				for ( int x = 0; x < f.width; ++x )
					for ( int k = 0; k < 3; ++k )
						b.rgb[( static_cast<size_t>( y ) * f.width + x ) * 3 + k] = f.rgb[( static_cast<size_t>( y ) * f.width + ( f.width - 1 - x ) ) * 3 + k];
		}
		for ( int w : { 2, 3 } )
			if ( !spec.photos[w].valid() ) spec.photos[w] = spec.photos[w == 2 ? 3 : 2].valid() ? spec.photos[w == 2 ? 3 : 2] : spec.photos[0];

		// the heights over a grid of the plan (at most 140 x 140)
		const int N = 140, M = round ? N : std::max( 20, std::min( 140, static_cast<int>( std::lround( N * D / W ) ) ) );
		std::vector<double> xs( N ), ys( M ), H( static_cast<size_t>( N ) * M );
		for ( int i = 0; i < N; ++i ) xs[i] = W * i / ( N - 1 );
		for ( int j = 0; j < M; ++j ) ys[j] = D * j / ( M - 1 );
		const double cx = W / 2, cy = D / 2, R = W / 2;
		for ( int i = 0; i < N; ++i )
			for ( int j = 0; j < M; ++j )
			{
				double h = 0.0;
				if ( round )
				{
					const double r = std::hypot( xs[i] - cx, ys[j] - cy );
					if ( r <= R + 1e-9 ) h = 0.5 * ( heightAt( front, cx - r ) + heightAt( front, cx + r ) );
				}
				else h = std::min( heightAt( front, xs[i] ), heightAt( side, ys[j] ) );
				H[static_cast<size_t>( i ) * M + j] = h;
			}
		auto h = [&]( int i, int j ) { return H[static_cast<size_t>( i ) * M + j]; };

		// the texture: each photo on its own part (its side's frame: s along the wall as seen from outside, t up), and the
		// roof's colour
		const V3 X{ 1, 0, 0 }, Y{ 0, 1, 0 }, Z{ 0, 0, 1 }, nX{ -1, 0, 0 }, nY{ 0, -1, 0 };
		std::vector<Face> faces;
		auto canvas = [&]( const V3& o, const V3& u, double w, double top, int side )
		{
			Face f = makeFace( o, u, Z, { { 0, 0 }, { w, 0 }, { w, top }, { 0, top } }, 0 );
			f.side    = side;
			f.wallTop = top;
			return f;
		};
		faces.push_back( canvas( { 0, 0, 0 }, X, W, topF, 0 ) );
		faces.push_back( canvas( { W, D, 0 }, nX, W, topF, 1 ) );
		faces.push_back( canvas( { 0, D, 0 }, nY, D, topS, 2 ) );
		faces.push_back( canvas( { W, 0, 0 }, Y, D, topS, 3 ) );
		faces.push_back( makeFace( { 0, 0, 0 }, X, Y, { { 0, 0 }, { W, 0 }, { W, D }, { 0, D } }, 1 ) ); // (the plan, in tiles)
		if ( !paintFaces( faces, spec, texture ) ) return false;
		FacePoint fp;
		fp.metre  = metre;
		fp.atlasW = texture.width;
		fp.atlasH = texture.height;
		auto dot = []( const V3& a, const V3& b ) { return a.x * b.x + a.y * b.y + a.z * b.z; };
		// a point on a photo's part: along its wall and up
		auto onPhoto = [&]( const Face& f, const V3& p ) -> std::array<double, 2>
		{
			return { std::max( 0.0, std::min( f.w, dot( p - f.o, f.u ) ) ), std::max( 0.0, std::min( f.h, p.z ) ) };
		};

		// the top: one surface over the grid, its corners shared (smooth over the curves)
		std::vector<unsigned> vid( H.size() );
		std::vector<V3> at( H.size() );
		for ( int i = 0; i < N; ++i )
			for ( int j = 0; j < M; ++j )
			{
				const size_t k = static_cast<size_t>( i ) * M + j;
				at[k]  = V3{ xs[i], ys[j], H[k] };
				vid[k] = addVertex( mesh, at[k] * metre );
			}
		auto triangle = [&]( size_t a, size_t b, size_t c )
		{
			const V3 e1 = at[b] - at[a], e2 = at[c] - at[a];
			V3 n{ e1.y * e2.z - e1.z * e2.y, e1.z * e2.x - e1.x * e2.z, e1.x * e2.y - e1.y * e2.x };
			if ( length( n ) < 1e-12 ) return;
			n = unit( n );
			int view = 4; // (facing up: tiles in the roof's colour over the plan - a photo stretched over a flat part only streaks it)
			if ( n.z < 0.8 )
			{
				const double facing[4] = { -n.y, n.y, -n.x, n.x };
				view = static_cast<int>( std::max_element( facing, facing + 4 ) - facing );
			}
			fp.face = &faces[view];
			if ( view == 4 ) addTriangle( mesh, texture, fp, vid[a], vid[b], vid[c], { at[a].x, at[a].y }, { at[b].x, at[b].y }, { at[c].x, at[c].y } );
			else addTriangle( mesh, texture, fp, vid[a], vid[b], vid[c], onPhoto( faces[view], at[a] ), onPhoto( faces[view], at[b] ), onPhoto( faces[view], at[c] ) );
		};
		for ( int i = 0; i + 1 < N; ++i )
			for ( int j = 0; j + 1 < M; ++j )
			{
				const size_t a = static_cast<size_t>( i ) * M + j, b = a + M, c = b + 1, d = a + 1;
				if ( std::max( std::max( H[a], H[b] ), std::max( H[c], H[d] ) ) < 0.01 ) continue; // (the ground round it)
				triangle( a, b, c );
				triangle( a, c, d );
			}
		// the walls round the plan's edge (each from its own photo)
		std::vector<std::array<double, 2>> edge;
		for ( int i = 0; i < N; ++i ) edge.push_back( { xs[i], h( i, 0 ) } );
		fp.face = &faces[0];
		addUnderTop( mesh, texture, fp, edge );
		edge.clear();
		for ( int i = N - 1; i >= 0; --i ) edge.push_back( { W - xs[i], h( i, M - 1 ) } );
		fp.face = &faces[1];
		addUnderTop( mesh, texture, fp, edge );
		edge.clear();
		for ( int j = M - 1; j >= 0; --j ) edge.push_back( { D - ys[j], h( 0, j ) } );
		fp.face = &faces[2];
		addUnderTop( mesh, texture, fp, edge );
		edge.clear();
		for ( int j = 0; j < M; ++j ) edge.push_back( { ys[j], h( N - 1, j ) } );
		fp.face = &faces[3];
		addUnderTop( mesh, texture, fp, edge );
		return !mesh.triangles.empty();
	}
}

void ScanViews( const float* xyz, const unsigned char* rgb, size_t n, double pixel, ScanView views[4] )
{
	for ( int v = 0; v < 4; ++v ) views[v] = ScanView();
	if ( !xyz || n == 0 || pixel <= 0.0 ) return;
	float hi[3] = { 0, 0, 0 };
	for ( size_t i = 0; i < n; ++i )
		for ( int k = 0; k < 3; ++k ) hi[k] = std::max( hi[k], xyz[3 * i + k] );
	// a sparse scan (a drone's, points 5-10 cm apart) drawn at the dense one's pixel came out speckled, the back walls
	// showing through (Round Tower, 31 Oct): the pixel at least 0.6 of the points' spacing - the surface they cover (the
	// 25 cm cells they touch) shared out between them - so that the 3 x 3 dots overlap
	{
		std::vector<uint64_t> cells( n );
		for ( size_t i = 0; i < n; ++i )
		{
			const uint64_t cx = static_cast<uint64_t>( xyz[3 * i] / 0.25f ), cy = static_cast<uint64_t>( xyz[3 * i + 1] / 0.25f ),
			               cz = static_cast<uint64_t>( xyz[3 * i + 2] / 0.25f );
			cells[i] = ( cx << 42 ) | ( cy << 21 ) | cz;
		}
		std::sort( cells.begin(), cells.end() );
		const size_t touched = static_cast<size_t>( std::unique( cells.begin(), cells.end() ) - cells.begin() );
		const double spacing = std::sqrt( touched * 0.0625 / static_cast<double>( n ) );
		pixel = std::max( pixel, 0.6 * spacing );
	}
	for ( int v = 0; v < 4; ++v )
	{
		// across the picture (from its left) and the depth (nearer is smaller) of a point, as seen from this side
		const bool alongX = v < 2;
		const double across = alongX ? hi[0] : hi[1];
		const int W = std::max( 8, static_cast<int>( std::ceil( across / pixel ) ) + 1 ), H = std::max( 8, static_cast<int>( std::ceil( hi[2] / pixel ) ) + 1 );
		ScanView& out = views[v];
		out.width  = W;
		out.height = H;
		out.rgb.assign( static_cast<size_t>( W ) * H * 3, 255 );
		std::vector<float> depth( static_cast<size_t>( W ) * H, std::numeric_limits<float>::max() );
		std::vector<unsigned char> hit( static_cast<size_t>( W ) * H, 0 );
		for ( size_t i = 0; i < n; ++i )
		{
			const float x = xyz[3 * i], y = xyz[3 * i + 1], z = xyz[3 * i + 2];
			double s = 0.0, d = 0.0;
			switch ( v )
			{
			case 0: s = x;          d = y;          break; // the front, seen from -y
			case 1: s = hi[0] - x;  d = hi[1] - y;  break; // the back, seen from +y
			case 2: s = hi[1] - y;  d = x;          break; // the left, seen from -x: the back on the picture's left
			default: s = y;         d = hi[0] - x;  break; // the right, seen from +x
			}
			const int px = static_cast<int>( s / pixel ), py = H - 1 - static_cast<int>( z / pixel );
			unsigned char c[3];
			if ( rgb ) { c[0] = rgb[3 * i]; c[1] = rgb[3 * i + 1]; c[2] = rgb[3 * i + 2]; }
			else c[0] = c[1] = c[2] = static_cast<unsigned char>( 70 + 150 * ( hi[2] > 0 ? z / hi[2] : 0 ) );
			// a 3 x 3 dot (the nearest wins: what is behind does not show through the gaps)
			for ( int dy = -1; dy <= 1; ++dy )
				for ( int dx = -1; dx <= 1; ++dx )
				{
					const int qx = px + dx, qy = py + dy;
					if ( qx < 0 || qy < 0 || qx >= W || qy >= H ) continue;
					const size_t k = static_cast<size_t>( qy ) * W + qx;
					const float dd = static_cast<float>( d ) + ( dx || dy ? static_cast<float>( pixel ) : 0.0f ); // (the dot's own point first)
					if ( dd >= depth[k] ) continue;
					depth[k] = dd;
					hit[k]   = 1;
					for ( int ch = 0; ch < 3; ++ch ) out.rgb[3 * k + ch] = c[ch];
				}
		}
		// the gaps left: a pixel with five or more of its eight neighbours drawn takes their mean (three times)
		for ( int pass = 0; pass < 3; ++pass )
		{
			std::vector<unsigned char> next = hit;
			std::vector<unsigned char> col  = out.rgb;
			for ( int y = 1; y + 1 < H; ++y )
				for ( int x = 1; x + 1 < W; ++x )
				{
					const size_t k = static_cast<size_t>( y ) * W + x;
					if ( hit[k] ) continue;
					int count = 0, sum[3] = { 0, 0, 0 };
					for ( int dy = -1; dy <= 1; ++dy )
						for ( int dx = -1; dx <= 1; ++dx )
						{
							const size_t q = static_cast<size_t>( y + dy ) * W + x + dx;
							if ( !hit[q] ) continue;
							++count;
							for ( int ch = 0; ch < 3; ++ch ) sum[ch] += out.rgb[3 * q + ch];
						}
					if ( count < 5 ) continue;
					next[k] = 1;
					for ( int ch = 0; ch < 3; ++ch ) col[3 * k + ch] = static_cast<unsigned char>( sum[ch] / count );
				}
			hit.swap( next );
			out.rgb.swap( col );
		}
	}
}

bool TraceOutline( const unsigned char* rgb, int width, int height, const std::vector<std::array<double, 2>>& rough,
                   std::vector<std::array<double, 2>>& outline, double corners[8] )
{
	outline.clear();
	if ( !rgb || width < 8 || height < 8 || rough.size() < 3 ) return false;
	// the points in pixels, the base from the bottom-left corner to the bottom-right (turned round when given the other way)
	std::vector<std::array<double, 2>> p;
	for ( const auto& r : rough ) p.push_back( { std::max( 0.0, std::min( 1.0, r[0] ) ) * width, std::max( 0.0, std::min( 1.0, r[1] ) ) * height } );
	// an outline all the way round the building, back to where it began (Gemini's for the Waterfront Office, 2 Nov - read
	// as a base 7% of the picture wide, and the building became an arch): its top half, from the ground under its left
	// end to the ground under its right
	{
		double xMin = 1e30, xMax = -1e30, ground = 0.0;
		for ( const auto& q : p )
		{
			xMin   = std::min( xMin, q[0] );
			xMax   = std::max( xMax, q[0] );
			ground = std::max( ground, q[1] );
		}
		if ( p.size() >= 4 && xMax - xMin >= 0.1 * width && std::hypot( p.back()[0] - p.front()[0], p.back()[1] - p.front()[1] ) < 0.25 * ( xMax - xMin ) )
		{
			const size_t n = p.size();
			size_t L = 0, R = 0; // (the leftmost and the rightmost, the lowest of equals)
			for ( size_t k = 1; k < n; ++k )
			{
				if ( p[k][0] < p[L][0] - 1e-9 || ( std::fabs( p[k][0] - p[L][0] ) <= 1e-9 && p[k][1] > p[L][1] ) ) L = k;
				if ( p[k][0] > p[R][0] + 1e-9 || ( std::fabs( p[k][0] - p[R][0] ) <= 1e-9 && p[k][1] > p[R][1] ) ) R = k;
			}
			// the two ways round from the left end to the right: the top one the higher on the picture (its y the smaller)
			std::vector<std::array<double, 2>> way[2];
			for ( int d = 0; d < 2; ++d )
				for ( size_t k = L;; k = d == 0 ? ( k + 1 ) % n : ( k + n - 1 ) % n )
				{
					way[d].push_back( p[k] );
					if ( k == R || way[d].size() > n ) break;
				}
			auto meanY = []( const std::vector<std::array<double, 2>>& w )
			{
				double s = 0.0;
				for ( const auto& q : w ) s += q[1];
				return s / std::max<size_t>( 1, w.size() );
			};
			const std::vector<std::array<double, 2>>& upper = meanY( way[0] ) <= meanY( way[1] ) ? way[0] : way[1];
			std::vector<std::array<double, 2>> line{ { upper.front()[0], ground } };
			line.insert( line.end(), upper.begin(), upper.end() );
			line.push_back( { upper.back()[0], ground } );
			p.swap( line );
		}
	}
	if ( p.back()[0] < p.front()[0] ) std::reverse( p.begin(), p.end() );
	double ex = p.back()[0] - p.front()[0], ey = p.back()[1] - p.front()[1];
	const double base = std::hypot( ex, ey );
	if ( base < 0.1 * width ) return false;
	ex /= base;
	ey /= base;
	const double nx = ey, ny = -ex; // up: across the base, towards the picture's top
	// each point along the base and up from it; the columns from the leftmost point to the rightmost (a roof's tip can
	// reach past the corners on the ground)
	std::vector<std::array<double, 2>> au;
	double first = 0.0, last = 0.0;
	for ( const auto& q : p )
	{
		const double dx = q[0] - p.front()[0], dy = q[1] - p.front()[1];
		au.push_back( { dx * ex + dy * ey, dx * nx + dy * ny } );
		first = std::min( first, au.back()[0] );
		last  = std::max( last, au.back()[0] );
	}
	const double ox = p.front()[0] + first * ex, oy = p.front()[1] + first * ey; // the base's left end
	const int columns = static_cast<int>( std::floor( last - first ) ) + 1;
	if ( columns < 8 ) return false;
	// the top over each column: the highest the outline is there
	std::vector<double> top( columns, -1.0 );
	for ( size_t i = 0; i + 1 < au.size(); ++i )
	{
		const double a0 = au[i][0] - first, a1 = au[i + 1][0] - first, h0 = au[i][1], h1 = au[i + 1][1];
		const int c0 = std::max( 0, static_cast<int>( std::ceil( std::min( a0, a1 ) ) ) );
		const int c1 = std::min( columns - 1, static_cast<int>( std::floor( std::max( a0, a1 ) ) ) );
		for ( int c = c0; c <= c1; ++c )
		{
			const double h = std::fabs( a1 - a0 ) < 1e-9 ? std::max( h0, h1 ) : h0 + ( c - a0 ) / ( a1 - a0 ) * ( h1 - h0 );
			top[c] = std::max( top[c], h );
		}
	}
	// (a column no part of the outline crossed: from its neighbours)
	int known = -1;
	for ( int c = 0; c < columns; ++c )
	{
		if ( top[c] < 0.0 ) continue;
		if ( known < 0 ) std::fill( top.begin(), top.begin() + c, top[c] );
		else
			for ( int k = known + 1; k < c; ++k ) top[k] = top[known] + ( top[c] - top[known] ) * ( k - known ) / ( c - known );
		known = c;
	}
	if ( known < 0 ) return false;
	std::fill( top.begin() + known + 1, top.end(), top[known] );
	for ( double& t : top ) t = std::max( 0.0, t );

	// each column's top onto the sharpest change of brightness close to it (the building against the sky): the AI points
	// a few pixels off
	std::vector<float> grey( static_cast<size_t>( width ) * height ), soft( grey.size() );
	for ( size_t i = 0; i < grey.size(); ++i ) grey[i] = 0.299f * rgb[3 * i] + 0.587f * rgb[3 * i + 1] + 0.114f * rgb[3 * i + 2];
	for ( int y = 0; y < height; ++y )
		for ( int x = 0; x < width; ++x )
		{
			float sum = 0.0f;
			int   n   = 0;
			for ( int dy = -1; dy <= 1; ++dy )
				for ( int dx = -1; dx <= 1; ++dx )
				{
					const int xx = x + dx, yy = y + dy;
					if ( xx < 0 || yy < 0 || xx >= width || yy >= height ) continue;
					sum += grey[static_cast<size_t>( yy ) * width + xx];
					++n;
				}
			soft[static_cast<size_t>( y ) * width + x] = sum / n;
		}
	auto at = [&]( double x, double y ) -> double
	{
		x = std::max( 0.0, std::min( width - 1.001, x ) );
		y = std::max( 0.0, std::min( height - 1.001, y ) );
		const int ix = static_cast<int>( x ), iy = static_cast<int>( y );
		const double tx = x - ix, ty = y - iy;
		const float* r0 = &soft[static_cast<size_t>( iy ) * width + ix];
		const float* r1 = r0 + width;
		return ( r0[0] * ( 1 - tx ) + r0[1] * tx ) * ( 1 - ty ) + ( r1[0] * ( 1 - tx ) + r1[1] * tx ) * ty;
	};
	const double reach = std::max( 3.0, 0.03 * height );
	std::vector<double> moved( columns );
	for ( int c = 0; c < columns; ++c )
	{
		const double bx = ox + c * ex, by = oy + c * ey, h0 = top[c];
		double best = 0.0, bestH = h0;
		for ( double h = std::max( 0.0, h0 - reach ); h <= h0 + reach; h += 0.5 )
		{
			const double xa = bx + ( h + 1.5 ) * nx, ya = by + ( h + 1.5 ) * ny, xb = bx + ( h - 1.5 ) * nx, yb = by + ( h - 1.5 ) * ny;
			if ( ya < 0.0 || ya > height - 1.0 || xa < 0.0 || xa > width - 1.0 ) continue;
			const double edge = std::fabs( at( xa, ya ) - at( xb, yb ) ) * ( 1.0 - 0.4 * std::fabs( h - h0 ) / reach );
			if ( edge > best )
			{
				best  = edge;
				bestH = h;
			}
		}
		moved[c] = best >= 12.0 ? bestH : h0;
	}
	// smoothed: the middle of seven, then the mean of five (a cloud or a far hill caught for a column or two leaves no
	// ridge along the roof)
	std::vector<double> mid( columns );
	for ( int c = 0; c < columns; ++c )
	{
		std::vector<double> w;
		for ( int k = std::max( 0, c - 3 ); k <= std::min( columns - 1, c + 3 ); ++k ) w.push_back( moved[k] );
		std::nth_element( w.begin(), w.begin() + w.size() / 2, w.end() );
		mid[c] = w[w.size() / 2];
	}
	double highest = 0.0;
	for ( int c = 0; c < columns; ++c )
	{
		double sum = 0.0;
		int    n   = 0;
		for ( int k = std::max( 0, c - 2 ); k <= std::min( columns - 1, c + 2 ); ++k, ++n ) sum += mid[k];
		top[c]  = sum / n;
	}
	// and nothing narrower than 4% of the building across: a flagpole, a lamp post, a parapet's teeth (on a real photo
	// of the Square Tower the pole and the battlements stood up out of its roof as spikes and ribs, 2 Nov) - the lowest
	// over each 4% span, then the highest over it
	{
		const int span = std::max( 3, static_cast<int>( std::lround( 0.04 * columns ) ) );
		std::vector<double> low( columns );
		for ( int c = 0; c < columns; ++c )
		{
			low[c] = top[c];
			for ( int k = std::max( 0, c - span / 2 ); k <= std::min( columns - 1, c + span / 2 ); ++k ) low[c] = std::min( low[c], top[k] );
		}
		for ( int c = 0; c < columns; ++c )
		{
			double h = low[c];
			for ( int k = std::max( 0, c - span / 2 ); k <= std::min( columns - 1, c + span / 2 ); ++k ) h = std::max( h, low[k] );
			top[c]  = h;
			highest = std::max( highest, h );
		}
	}
	if ( highest < 2.0 ) return false;
	// at most 160 points along the base
	const int points = std::min( columns, 160 );
	for ( int i = 0; i < points; ++i )
	{
		const int c = static_cast<int>( std::lround( static_cast<double>( i ) * ( columns - 1 ) / ( points - 1 ) ) );
		outline.push_back( { static_cast<double>( c ), top[c] } );
	}
	// the part of the picture for the front: the base, and the highest point over it
	const double L = columns - 1;
	const double cx[4] = { ox, ox + L * ex, ox + L * ex + highest * nx, ox + highest * nx };
	const double cy[4] = { oy, oy + L * ey, oy + L * ey + highest * ny, oy + highest * ny };
	for ( int i = 0; i < 4; ++i )
	{
		corners[2 * i]     = cx[i] / width;
		corners[2 * i + 1] = cy[i] / height;
	}
	return true;
}

bool StraightenPhoto( const unsigned char* rgb, int width, int height, const double corners[8], int outW, int outH, std::vector<unsigned char>& out )
{
	out.clear();
	if ( !rgb || width < 2 || height < 2 || outW < 2 || outH < 2 ) return false;
	// the corners in pixels: bottom-left, bottom-right, top-right, top-left
	double x[4], y[4];
	for ( int i = 0; i < 4; ++i )
	{
		x[i] = std::max( 0.0, std::min( 1.0, corners[2 * i] ) ) * width;
		y[i] = std::max( 0.0, std::min( 1.0, corners[2 * i + 1] ) ) * height;
	}
	// a four-sided wall: every turn the same way, and not a sliver
	double area = 0.0;
	int    sign = 0;
	for ( int i = 0; i < 4; ++i )
	{
		const int j = ( i + 1 ) % 4, k = ( i + 2 ) % 4;
		const double cross = ( x[j] - x[i] ) * ( y[k] - y[j] ) - ( y[j] - y[i] ) * ( x[k] - x[j] );
		const int s = cross > 0 ? 1 : cross < 0 ? -1 : 0;
		if ( s == 0 || ( sign && s != sign ) ) return false;
		sign = s;
		area += x[i] * y[j] - x[j] * y[i];
	}
	if ( std::fabs( area ) / 2 < 0.005 * width * height ) return false;
	// the output's corners (top row first): bottom-left (0, outH), bottom-right (outW, outH), top-right (outW, 0), top-left (0, 0)
	const double X[4] = { 0.0, static_cast<double>( outW ), static_cast<double>( outW ), 0.0 };
	const double Y[4] = { static_cast<double>( outH ), static_cast<double>( outH ), 0.0, 0.0 };
	// x = (h0 X + h1 Y + h2) / (h6 X + h7 Y + 1), y = (h3 X + h4 Y + h5) / (h6 X + h7 Y + 1)
	double a[8][9] = {};
	for ( int i = 0; i < 4; ++i )
	{
		double* r = a[2 * i];
		r[0] = X[i]; r[1] = Y[i]; r[2] = 1.0; r[6] = -X[i] * x[i]; r[7] = -Y[i] * x[i]; r[8] = x[i];
		r = a[2 * i + 1];
		r[3] = X[i]; r[4] = Y[i]; r[5] = 1.0; r[6] = -X[i] * y[i]; r[7] = -Y[i] * y[i]; r[8] = y[i];
	}
	for ( int c = 0; c < 8; ++c )
	{
		int best = c;
		for ( int r = c + 1; r < 8; ++r )
			if ( std::fabs( a[r][c] ) > std::fabs( a[best][c] ) ) best = r;
		if ( std::fabs( a[best][c] ) < 1e-12 ) return false;
		if ( best != c )
			for ( int k = 0; k < 9; ++k ) std::swap( a[c][k], a[best][k] );
		for ( int r = 0; r < 8; ++r )
		{
			if ( r == c ) continue;
			const double m = a[r][c] / a[c][c];
			for ( int k = c; k < 9; ++k ) a[r][k] -= m * a[c][k];
		}
	}
	double h[8];
	for ( int c = 0; c < 8; ++c ) h[c] = a[c][8] / a[c][c];

	out.assign( static_cast<size_t>( outW ) * outH * 3, 0 );
	for ( int oy = 0; oy < outH; ++oy )
	{
		for ( int ox = 0; ox < outW; ++ox )
		{
			const double Xc = ox + 0.5, Yc = oy + 0.5;
			const double d  = h[6] * Xc + h[7] * Yc + 1.0;
			if ( std::fabs( d ) < 1e-12 ) continue;
			const double sx = ( h[0] * Xc + h[1] * Yc + h[2] ) / d - 0.5;
			const double sy = ( h[3] * Xc + h[4] * Yc + h[5] ) / d - 0.5;
			const int ix = std::max( 0, std::min( width - 2, static_cast<int>( std::floor( sx ) ) ) );
			const int iy = std::max( 0, std::min( height - 2, static_cast<int>( std::floor( sy ) ) ) );
			const double tx = std::max( 0.0, std::min( 1.0, sx - ix ) ), ty = std::max( 0.0, std::min( 1.0, sy - iy ) );
			for ( int k = 0; k < 3; ++k )
			{
				auto at = [&]( int xx, int yy ) { return rgb[( static_cast<size_t>( yy ) * width + xx ) * 3 + k]; };
				const double v = ( at( ix, iy ) * ( 1 - tx ) + at( ix + 1, iy ) * tx ) * ( 1 - ty ) + ( at( ix, iy + 1 ) * ( 1 - tx ) + at( ix + 1, iy + 1 ) * tx ) * ty;
				out[( static_cast<size_t>( oy ) * outW + ox ) * 3 + k] = static_cast<unsigned char>( std::max( 0.0, std::min( 255.0, v + 0.5 ) ) );
			}
		}
	}
	return true;
}

bool BuildingFromSpec( const BuildingSpec& given, double metre, Mesh& mesh, Texture& texture )
{
	mesh    = Mesh();
	texture = Texture();
	BuildingSpec spec = given;
	for ( BuildingSpec::WallPhoto& photo : spec.photos ) fillBackground( photo );
	if ( spec.roof == 4 )
	{
		const bool seenAround = spec.outline.size() >= 3 && spec.photos[0].valid() && ( spec.roundPlan || spec.sideOutline.size() >= 3 );
		return seenAround ? hullBuilding( spec, metre, mesh, texture ) : curvedBuilding( spec, metre, mesh, texture );
	}
	const double W  = std::max( 2.0, spec.width ), D = std::max( 2.0, spec.depth );
	const int    storeys = std::max( 1, std::min( 60, spec.storeys ) );
	const double H  = storeys * std::max( 2.2, std::min( 8.0, spec.storeyHeight ) ); // the eaves
	const int    roof = ( spec.roof >= 0 && spec.roof <= 3 ) ? spec.roof : 0;
	double rh = spec.roofHeight;
	if ( roof != 0 && rh <= 0.0 ) rh = roof == 3 ? D / 6.0 : D / 3.0;
	rh = std::max( 0.0, std::min( rh, 2.0 * std::max( W, D ) ) );
	const double ov = roof == 0 ? 0.0 : std::max( 0.0, std::min( 1.5, spec.overhang ) );
	const double parapet = roof == 0 ? std::max( 0.0, std::min( 2.0, spec.parapet ) ) : 0.0;
	const V3 X{ 1, 0, 0 }, Y{ 0, 1, 0 }, Z{ 0, 0, 1 }, nX{ -1, 0, 0 }, nY{ 0, -1, 0 };

	std::vector<Face> faces;
	// the walls: front (y = 0, seen from -y), back, left (x = 0), right
	const double frontTop = H + ( roof == 0 ? parapet : roof == 3 ? rh : 0.0 );
	const double backTop  = H + ( roof == 0 ? parapet : 0.0 );
	Face front = makeFace( { 0, 0, 0 }, X, Z, { { 0, 0 }, { W, 0 }, { W, frontTop }, { 0, frontTop } }, 0 );
	front.front = true;
	front.side  = 0;
	front.windows = std::max( 0, spec.frontWindows );
	front.wallTop = H;
	faces.push_back( front );
	Face back = makeFace( { W, D, 0 }, nX, Z, { { 0, 0 }, { W, 0 }, { W, backTop }, { 0, backTop } }, 0 );
	back.windows = std::max( 0, spec.frontWindows );
	back.side    = 1;
	back.wallTop = H;
	faces.push_back( back );
	for ( int side = 0; side < 2; ++side )
	{
		// (left: s = 0 at the back; right: s = 0 at the front)
		const V3 o = side == 0 ? V3{ 0, D, 0 } : V3{ W, 0, 0 };
		const V3 u = side == 0 ? nY : Y;
		std::vector<std::array<double, 2>> c;
		if ( roof == 1 ) c = { { 0, 0 }, { D, 0 }, { D, H }, { D / 2, H + rh }, { 0, H } }; // the gable
		else if ( roof == 3 )                                                       // the front higher
			c = side == 0 ? std::vector<std::array<double, 2>>{ { 0, 0 }, { D, 0 }, { D, H + rh }, { 0, H } }
			              : std::vector<std::array<double, 2>>{ { 0, 0 }, { D, 0 }, { D, H }, { 0, H + rh } };
		else c = { { 0, 0 }, { D, 0 }, { D, H + parapet }, { 0, H + parapet } };
		Face f = makeFace( o, u, Z, c, 0 );
		f.windows = std::max( 0, spec.sideWindows );
		f.wallTop = H;
		f.side    = side == 0 ? 2 : 3;
		faces.push_back( f );
	}
	// the roof
	if ( roof == 0 )
	{
		faces.push_back( makeFace( { 0, 0, H }, X, Y, { { 0, 0 }, { W, 0 }, { W, D }, { 0, D } }, 2 ) );
		if ( parapet > 0.0 ) // the parapet's inside
		{
			faces.push_back( makeFace( { W, 0, H }, nX, Z, { { 0, 0 }, { W, 0 }, { W, parapet }, { 0, parapet } }, 3 ) );
			faces.push_back( makeFace( { 0, D, H }, X, Z, { { 0, 0 }, { W, 0 }, { W, parapet }, { 0, parapet } }, 3 ) );
			faces.push_back( makeFace( { 0, 0, H }, Y, Z, { { 0, 0 }, { D, 0 }, { D, parapet }, { 0, parapet } }, 3 ) );
			faces.push_back( makeFace( { W, D, H }, nY, Z, { { 0, 0 }, { D, 0 }, { D, parapet }, { 0, parapet } }, 3 ) );
		}
	}
	else if ( roof == 1 || roof == 2 )
	{
		const double k     = rh / ( D / 2 );                // the pitch of the front and back
		const double eaveZ = H - ov * k;
		const V3     upFront{ 0, D / 2 + ov, rh + ov * k }; // from the front eave to the ridge
		const double L     = length( upFront );
		const double xa    = roof == 2 ? std::min( D / 2, W / 2 ) : -ov, xb = roof == 2 ? W - xa : W + ov; // the ridge's ends
		const double sa    = xa + ov, sb = xb + ov;
		faces.push_back( makeFace( { -ov, -ov, eaveZ }, X, upFront, { { 0, 0 }, { W + 2 * ov, 0 }, { sb, L }, { sa, L } }, 1 ) );
		faces.push_back( makeFace( { W + ov, D + ov, eaveZ }, nX, { 0, -( D / 2 + ov ), rh + ov * k }, { { 0, 0 }, { W + 2 * ov, 0 }, { W + 2 * ov - sa, L }, { W + 2 * ov - sb, L } }, 1 ) );
		if ( roof == 2 ) // the hips at the ends
		{
			const V3     upSide{ xa + ov, 0, rh + ov * k };
			const double Ls = length( upSide );
			faces.push_back( makeFace( { -ov, D + ov, eaveZ }, nY, upSide, { { 0, 0 }, { D + 2 * ov, 0 }, { D / 2 + ov, Ls } }, 1 ) );
			faces.push_back( makeFace( { W + ov, -ov, eaveZ }, Y, { -( xa + ov ), 0, rh + ov * k }, { { 0, 0 }, { D + 2 * ov, 0 }, { D / 2 + ov, Ls } }, 1 ) );
		}
	}
	else // shed: one slope, high at the front
	{
		const double k = rh / D;
		const V3     up{ 0, -( D + 2 * ov ), rh + 2 * ov * k };
		faces.push_back( makeFace( { W + ov, D + ov, H - ov * k }, nX, up, { { 0, 0 }, { W + 2 * ov, 0 }, { W + 2 * ov, length( up ) }, { 0, length( up ) } }, 1 ) );
	}

	if ( !paintFaces( faces, spec, texture ) ) return false;
	const int atlasW = texture.width, atlasH = texture.height;

	// ---- the triangles: each face its own corners (sharp edges), a fan from its first corner ----
	for ( const Face& f : faces )
	{
		const unsigned first = static_cast<unsigned>( mesh.xyz.size() / 3 );
		for ( const auto& c : f.corners )
		{
			const V3 p = f.o + f.u * c[0] + f.v * c[1];
			mesh.xyz.push_back( static_cast<float>( p.x * metre ) );
			mesh.xyz.push_back( static_cast<float>( p.y * metre ) );
			mesh.xyz.push_back( static_cast<float>( p.z * metre ) );
		}
		auto uv = [&]( const std::array<double, 2>& c, float& u, float& v )
		{
			u = static_cast<float>( ( f.rx + c[0] / f.w * f.rw ) / atlasW );
			v = static_cast<float>( 1.0 - ( f.ry + ( f.h - c[1] ) / f.h * f.rh ) / atlasH );
		};
		for ( size_t i = 1; i + 1 < f.corners.size(); ++i )
		{
			const size_t idx[3] = { 0, i, i + 1 };
			for ( size_t k : idx )
			{
				mesh.triangles.push_back( first + static_cast<unsigned>( k ) );
				float u = 0.0f, v = 0.0f;
				uv( f.corners[k], u, v );
				texture.uv.push_back( u );
				texture.uv.push_back( v );
			}
		}
	}
	return !mesh.triangles.empty();
}

void SampleTexturedMesh( const Mesh& mesh, const Texture& texture, double spacing, std::vector<float>& xyz, std::vector<unsigned char>& rgb )
{
	xyz.clear();
	rgb.clear();
	if ( spacing <= 0.0 ) return;
	const bool textured = texture.width > 0 && texture.height > 0 && texture.uv.size() == mesh.triangleCount() * 6;
	// one point per spacing x spacing of surface, spread evenly over each triangle (the R2 sequence: no clumps, no rows,
	// nothing twice on a shared edge); the fractions left over carried to the next triangle
	const double g = 1.32471795724474602596, a1 = 1.0 / g, a2 = 1.0 / ( g * g );
	double carry = 0.0;
	for ( size_t t = 0; t < mesh.triangleCount(); ++t )
	{
		V3 c[3];
		for ( int k = 0; k < 3; ++k )
		{
			const unsigned i = mesh.triangles[3 * t + k];
			c[k] = { mesh.xyz[3 * i], mesh.xyz[3 * i + 1], mesh.xyz[3 * i + 2] };
		}
		const V3 e1 = c[1] - c[0], e2 = c[2] - c[0];
		const V3 cross{ e1.y * e2.z - e1.z * e2.y, e1.z * e2.x - e1.x * e2.z, e1.x * e2.y - e1.y * e2.x };
		const double wanted = 0.5 * length( cross ) / ( spacing * spacing ) + carry;
		if ( wanted > 5.0e7 ) continue; // (a face far too large for the spacing)
		const size_t n = static_cast<size_t>( wanted );
		carry = wanted - static_cast<double>( n );
		for ( size_t s = 0; s < n; ++s )
		{
			double a = std::fmod( 0.5 + a1 * ( s + 1 ), 1.0 ), b = std::fmod( 0.5 + a2 * ( s + 1 ), 1.0 );
			if ( a + b > 1.0 ) { a = 1.0 - a; b = 1.0 - b; } // (the square folded onto the triangle)
			const V3 p = c[0] + e1 * a + e2 * b;
			xyz.push_back( static_cast<float>( p.x ) );
			xyz.push_back( static_cast<float>( p.y ) );
			xyz.push_back( static_cast<float>( p.z ) );
			unsigned char col[3] = { 180, 180, 180 };
			if ( textured )
			{
				const float* uv = &texture.uv[6 * t];
				const double u = uv[0] + ( uv[2] - uv[0] ) * a + ( uv[4] - uv[0] ) * b;
				const double v = uv[1] + ( uv[3] - uv[1] ) * a + ( uv[5] - uv[1] ) * b;
				const int px = std::max( 0, std::min( texture.width - 1, static_cast<int>( u * texture.width ) ) );
				const int py = std::max( 0, std::min( texture.height - 1, static_cast<int>( ( 1.0 - v ) * texture.height ) ) );
				for ( int k = 0; k < 3; ++k ) col[k] = texture.rgb[( static_cast<size_t>( py ) * texture.width + px ) * 3 + k];
			}
			else if ( !mesh.rgb.empty() )
			{
				for ( int k = 0; k < 3; ++k )
				{
					const unsigned i0 = mesh.triangles[3 * t];
					col[k] = static_cast<unsigned char>( std::max( 0.0f, std::min( 255.0f, mesh.rgb[3 * i0 + k] ) ) );
				}
			}
			rgb.insert( rgb.end(), col, col + 3 );
		}
	}
}
}
