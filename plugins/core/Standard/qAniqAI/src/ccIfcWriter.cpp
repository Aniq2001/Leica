//##########################################################################
//#  Leica Cloud Mapper AI - IFC (BIM) files for architects: see the header #
//##########################################################################

#include "ccIfcWriter.h"

#include <QByteArray>
#include <QDateTime>
#include <QFile>
#include <QFileInfo>
#include <QUuid>

#include <algorithm>
#include <cmath>
#include <limits>

namespace IfcWriter
{
namespace
{
	using Ring = std::vector<std::pair<double, double>>;

	const double kWall = 0.20; // outside wall thickness (m), inside the measured outline
	const double kSlab = 0.20; // floor and roof slab thickness (m)

	//! IFC's GlobalId: a new UUID in 22 characters (the 128 bits behind 4 zero bits, 6 bits a character)
	QByteArray newGuid()
	{
		static const char* chars = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz_$";
		const QByteArray   raw   = QUuid::createUuid().toRfc4122();
		QByteArray         out( 22, '0' );
		for ( int c = 0; c < 22; ++c )
		{
			int v = 0;
			for ( int b = 0; b < 6; ++b )
			{
				const int bit = c * 6 + b - 4;
				v <<= 1;
				if ( bit >= 0 && ( ( static_cast<unsigned char>( raw[bit / 8] ) >> ( 7 - bit % 8 ) ) & 1 ) ) v |= 1;
			}
			out[c] = chars[v];
		}
		return QByteArray( "'" ) + out + "'";
	}

	//! A STEP string: quotes and backslashes doubled, anything not plain ASCII as \X2\hhhh\X0\ (UTF-16)
	QByteArray text( const QString& s )
	{
		QByteArray out( "'" );
		auto plain = []( QChar c ) { return c.unicode() >= 32 && c.unicode() < 127; };
		for ( int i = 0; i < s.size(); )
		{
			if ( plain( s.at( i ) ) )
			{
				const char c = static_cast<char>( s.at( i ).unicode() );
				if ( c == '\'' ) out += "''";
				else if ( c == '\\' ) out += "\\\\";
				else out += c;
				++i;
				continue;
			}
			out += "\\X2\\";
			for ( ; i < s.size() && !plain( s.at( i ) ); ++i ) out += QByteArray::number( s.at( i ).unicode(), 16 ).rightJustified( 4, '0' ).toUpper();
			out += "\\X0\\";
		}
		out += "'";
		return out;
	}

	//! A real number (always with its decimal point; no "-0.000")
	QByteArray num( double v, int decimals = 4 )
	{
		if ( !std::isfinite( v ) ) v = 0.0;
		QByteArray s = QByteArray::number( v, 'f', decimals );
		if ( s.startsWith( '-' ) && std::all_of( s.begin() + 1, s.end(), []( char c ) { return c == '0' || c == '.'; } ) ) s.remove( 0, 1 ); // ("-0.000")
		return s;
	}

	QByteArray ref( int id ) { return id > 0 ? QByteArray( "#" ) + QByteArray::number( id ) : QByteArray( "$" ); }

	QByteArray list( const std::vector<int>& ids )
	{
		QByteArray s( "(" );
		for ( size_t i = 0; i < ids.size(); ++i )
		{
			if ( i ) s += ',';
			s += ref( ids[i] );
		}
		return s + ")";
	}

	//! The file's entities, numbered as they are added
	struct Step
	{
		QByteArray body;
		int        next = 1;
		int        add( const QByteArray& entity )
		{
			body += '#';
			body += QByteArray::number( next );
			body += '=';
			body += entity;
			body += ";\n";
			return next++;
		}
		int point3( double x, double y, double z ) { return add( "IFCCARTESIANPOINT((" + num( x ) + "," + num( y ) + "," + num( z ) + "))" ); }
		int point2( double x, double y ) { return add( "IFCCARTESIANPOINT((" + num( x ) + "," + num( y ) + "))" ); }
		int direction( double x, double y, double z ) { return add( "IFCDIRECTION((" + num( x, 6 ) + "," + num( y, 6 ) + "," + num( z, 6 ) + "))" ); }
	};

	//! What the file shares: the axes, the body context, the colours
	struct Shared
	{
		int zDir = 0, xDir = 0, world = 0, body = 0, wallStyle = 0, slabStyle = 0, roofStyle = 0;
	};

	int surfaceStyle( Step& s, const QString& name, double r, double g, double b )
	{
		const int colour  = s.add( "IFCCOLOURRGB($," + num( r, 3 ) + "," + num( g, 3 ) + "," + num( b, 3 ) + ")" );
		const int shading = s.add( "IFCSURFACESTYLESHADING(" + ref( colour ) + ",0.)" );
		return s.add( "IFCSURFACESTYLE(" + text( name ) + ",.BOTH.,(" + ref( shading ) + "))" );
	}

	//! A placement 'dz' above 'parent' (no turn)
	int placementAbove( Step& s, const Shared& sh, int parent, double dz )
	{
		const int at = dz == 0.0 ? sh.world : s.add( "IFCAXIS2PLACEMENT3D(" + ref( s.point3( 0.0, 0.0, dz ) ) + ",$,$)" );
		return s.add( "IFCLOCALPLACEMENT(" + ref( parent ) + "," + ref( at ) + ")" );
	}

	//! 'item' as the body of a product, in its colour
	int bodyOf( Step& s, const Shared& sh, int item, const char* kind, int style )
	{
		if ( style > 0 ) s.add( "IFCSTYLEDITEM(" + ref( item ) + ",(" + ref( style ) + "),$)" );
		const int rep = s.add( "IFCSHAPEREPRESENTATION(" + ref( sh.body ) + ",'Body','" + kind + "',(" + ref( item ) + "))" );
		return s.add( "IFCPRODUCTDEFINITIONSHAPE($,$,(" + ref( rep ) + "))" );
	}

	//! A product: TYPE(GlobalId, -, Name, Description, -, ObjectPlacement, Representation, -, <tail>)
	int product( Step& s, const char* type, const QString& name, const QString& description, int placement, int shape, const char* tail )
	{
		return s.add( QByteArray( type ) + "(" + newGuid() + ",$," + text( name ) + "," + ( description.isEmpty() ? QByteArray( "$" ) : text( description ) )
		              + ",$," + ref( placement ) + "," + ref( shape ) + ",$," + tail + ")" );
	}

	void aggregate( Step& s, int whole, const std::vector<int>& parts )
	{
		if ( !parts.empty() ) s.add( "IFCRELAGGREGATES(" + newGuid() + ",$,$,$," + ref( whole ) + "," + list( parts ) + ")" );
	}

	void contain( Step& s, int space, const std::vector<int>& elements )
	{
		if ( !elements.empty() ) s.add( "IFCRELCONTAINEDINSPATIALSTRUCTURE(" + newGuid() + ",$,$,$," + list( elements ) + "," + ref( space ) + ")" );
	}

	struct Quantity
	{
		const char* kind; // LENGTH, AREA, VOLUME
		const char* name;
		double      value;
	};

	//! A quantity set ("Qto_WallBaseQuantities"...) on 'object'
	void quantities( Step& s, int object, const char* setName, const std::vector<Quantity>& qs )
	{
		std::vector<int> ids;
		for ( const Quantity& q : qs )
			if ( std::isfinite( q.value ) && q.value > 0.0 )
				ids.push_back( s.add( QByteArray( "IFCQUANTITY" ) + q.kind + "(" + text( QString::fromLatin1( q.name ) ) + ",$,$," + num( q.value, 3 ) + ",$)" ) );
		if ( ids.empty() ) return;
		const int set = s.add( "IFCELEMENTQUANTITY(" + newGuid() + ",$," + text( QString::fromLatin1( setName ) ) + ",$,$," + list( ids ) + ")" );
		s.add( "IFCRELDEFINESBYPROPERTIES(" + newGuid() + ",$,$,$,(" + ref( object ) + ")," + ref( set ) + ")" );
	}

	struct Property
	{
		QString    name;
		QByteArray value; // IFCLENGTHMEASURE(9.5), IFCTEXT('...')...
	};

	void properties( Step& s, int object, const QString& setName, const std::vector<Property>& ps )
	{
		std::vector<int> ids;
		for ( const Property& p : ps ) ids.push_back( s.add( "IFCPROPERTYSINGLEVALUE(" + text( p.name ) + ",$," + p.value + ",$)" ) );
		if ( ids.empty() ) return;
		const int set = s.add( "IFCPROPERTYSET(" + newGuid() + ",$," + text( setName ) + ",$," + list( ids ) + ")" );
		s.add( "IFCRELDEFINESBYPROPERTIES(" + newGuid() + ",$,$,$,(" + ref( object ) + ")," + ref( set ) + ")" );
	}

	QByteArray measure( const char* type, double v, int decimals = 3 ) { return QByteArray( type ) + "(" + num( v, decimals ) + ")"; }

	double signedArea( const Ring& r )
	{
		double a = 0.0;
		for ( size_t i = 0; i < r.size(); ++i )
		{
			const auto& p = r[i];
			const auto& q = r[( i + 1 ) % r.size()];
			a += p.first * q.second - q.first * p.second;
		}
		return a / 2.0;
	}

	//! A ring from the origin, without repeated corners nor its closing corner, turned counter-clockwise (an outline) or
	//! clockwise (a courtyard); empty when nothing is left of it
	Ring cleaned( const Ring& in, double ox, double oy, bool counterClockwise )
	{
		Ring r;
		for ( const auto& p : in )
		{
			const double x = p.first - ox, y = p.second - oy;
			if ( !std::isfinite( x ) || !std::isfinite( y ) ) continue;
			if ( !r.empty() && std::hypot( x - r.back().first, y - r.back().second ) < 0.001 ) continue;
			r.emplace_back( x, y );
		}
		while ( r.size() > 1 && std::hypot( r.front().first - r.back().first, r.front().second - r.back().second ) < 0.001 ) r.pop_back();
		if ( r.size() < 3 ) return Ring();
		const double a = signedArea( r );
		if ( std::fabs( a ) < 1e-4 ) return Ring();
		if ( ( a > 0.0 ) != counterClockwise ) std::reverse( r.begin(), r.end() );
		return r;
	}

	int polyline( Step& s, const Ring& r )
	{
		std::vector<int> points;
		for ( const auto& p : r ) points.push_back( s.point2( p.first, p.second ) );
		points.push_back( points.front() );
		return s.add( "IFCPOLYLINE(" + list( points ) + ")" );
	}

	//! The outline with its courtyards as an area to pull up (a slab, a roof)
	int areaProfile( Step& s, const std::vector<Ring>& rings )
	{
		const int outer = polyline( s, rings.front() );
		if ( rings.size() == 1 ) return s.add( "IFCARBITRARYCLOSEDPROFILEDEF(.AREA.,$," + ref( outer ) + ")" );
		std::vector<int> inner;
		for ( size_t k = 1; k < rings.size(); ++k ) inner.push_back( polyline( s, rings[k] ) );
		return s.add( "IFCARBITRARYPROFILEDEFWITHVOIDS(.AREA.,$," + ref( outer ) + "," + list( inner ) + ")" );
	}

	//! Degrees as IFC writes a latitude / longitude: degrees, minutes, seconds, millionths of a second (all one sign)
	QByteArray compoundAngle( double degrees )
	{
		const int  sign  = degrees < 0.0 ? -1 : 1;
		long long  micro = std::llround( std::fabs( degrees ) * 3600.0 * 1e6 );
		const long long d = micro / 3600000000LL;
		micro -= d * 3600000000LL;
		const long long m = micro / 60000000LL;
		micro -= m * 60000000LL;
		const long long sec = micro / 1000000LL;
		const long long frac = micro % 1000000LL;
		return "(" + QByteArray::number( sign * d ) + "," + QByteArray::number( sign * m ) + "," + QByteArray::number( sign * sec ) + ","
		       + QByteArray::number( sign * frac ) + ")";
	}

	//! What a model is, from its name: (IFC type, the end of its line)
	std::pair<const char*, const char*> kindOf( const QString& name )
	{
		const QString n = name.toLower();
		if ( n.contains( "window" ) || n.contains( "glass" ) ) return { "IFCWINDOW", "$,$,.NOTDEFINED.,.NOTDEFINED.,$" };
		if ( n.contains( "door" ) ) return { "IFCDOOR", "$,$,.NOTDEFINED.,.NOTDEFINED.,$" };
		if ( n.contains( "roof" ) ) return { "IFCROOF", ".NOTDEFINED." };
		if ( n.contains( "column" ) || n.contains( "pillar" ) ) return { "IFCCOLUMN", ".COLUMN." };
		if ( n.contains( "slab" ) ) return { "IFCSLAB", ".FLOOR." };
		if ( n.contains( "wall" ) || n.contains( "facade" ) || n.contains( QString::fromUtf8( "fa\xC3\xA7" "ade" ) ) ) return { "IFCWALL", ".NOTDEFINED." };
		if ( n.contains( "dtm" ) || n.contains( "terrain" ) || n.contains( "ground" ) || n.contains( "surface" ) ) return { "IFCGEOGRAPHICELEMENT", ".TERRAIN." };
		return { "IFCBUILDINGELEMENTPROXY", ".NOTDEFINED." };
	}
}

void Origin( const std::vector<GdbWriter::Building>& buildings, const std::vector<Model>& models, double& x, double& y, double& z )
{
	const double big = std::numeric_limits<double>::max();
	double minX = big, minY = big, minZ = big;
	for ( const GdbWriter::Building& b : buildings )
	{
		for ( const auto& ring : b.rings )
			for ( const auto& p : ring )
			{
				minX = std::min( minX, p.first );
				minY = std::min( minY, p.second );
			}
		if ( std::isfinite( b.baseZ ) ) minZ = std::min( minZ, b.baseZ );
	}
	for ( const Model& m : models )
		for ( size_t i = 0; i + 2 < m.xyz.size(); i += 3 )
		{
			minX = std::min( minX, m.xyz[i] );
			minY = std::min( minY, m.xyz[i + 1] );
			minZ = std::min( minZ, m.xyz[i + 2] );
		}
	x = minX < big ? std::floor( minX ) : 0.0;
	y = minY < big ? std::floor( minY ) : 0.0;
	z = minZ < big ? std::floor( minZ ) : 0.0;
}

bool Write( const QString& path, const QString& title, const std::vector<GdbWriter::Building>& buildings, const std::vector<Model>& models,
            const Place& place, QStringList& notes, QString& error )
{
	if ( buildings.empty() && models.empty() )
	{
		error = QStringLiteral( "Nothing to write: IFC takes buildings (building outlines, a footprint) or a 3D model." );
		return false;
	}
	double ox = 0.0, oy = 0.0, oz = 0.0;
	Origin( buildings, models, ox, oy, oz );

	Step   s;
	Shared sh;
	// ---- the project, its units, where it is ----
	const int origin = s.point3( 0.0, 0.0, 0.0 );
	sh.zDir          = s.direction( 0.0, 0.0, 1.0 );
	sh.xDir          = s.direction( 1.0, 0.0, 0.0 );
	sh.world         = s.add( "IFCAXIS2PLACEMENT3D(" + ref( origin ) + "," + ref( sh.zDir ) + "," + ref( sh.xDir ) + ")" );
	const int context = s.add( "IFCGEOMETRICREPRESENTATIONCONTEXT($,'Model',3,1.E-05," + ref( sh.world ) + ",$)" );
	sh.body           = s.add( "IFCGEOMETRICREPRESENTATIONSUBCONTEXT('Body','Model',*,*,*,*," + ref( context ) + ",$,.MODEL_VIEW.,$)" );
	const int metre   = s.add( "IFCSIUNIT(*,.LENGTHUNIT.,$,.METRE.)" );
	const int units   = s.add( "IFCUNITASSIGNMENT(" + list( { metre, s.add( "IFCSIUNIT(*,.AREAUNIT.,$,.SQUARE_METRE.)" ),
	                                                          s.add( "IFCSIUNIT(*,.VOLUMEUNIT.,$,.CUBIC_METRE.)" ),
	                                                          s.add( "IFCSIUNIT(*,.PLANEANGLEUNIT.,$,.RADIAN.)" ) } ) + ")" );
	const int project = s.add( "IFCPROJECT(" + newGuid() + ",$," + text( title ) + ","
	                           + text( QStringLiteral( "Measured from a 3D scan with Leica Cloud Mapper" ) ) + ",$,$,$,(" + ref( context ) + ")," + ref( units ) + ")" );
	QString crsName = place.epsg > 0 ? QStringLiteral( "EPSG:%1" ).arg( place.epsg ) : place.crsName;
	if ( !crsName.isEmpty() )
	{
		// on the map: the file's 0,0,0 is this easting / northing / height of that coordinate system (Revit, ArcGIS Pro)
		const int crs = s.add( "IFCPROJECTEDCRS(" + text( crsName ) + ",$,$,$,$,$," + ref( metre ) + ")" );
		s.add( "IFCMAPCONVERSION(" + ref( context ) + "," + ref( crs ) + "," + num( ox, 3 ) + "," + num( oy, 3 ) + "," + num( oz, 3 ) + ",1.,0.,1.)" );
	}
	const int sitePlacement = s.add( "IFCLOCALPLACEMENT($," + ref( sh.world ) + ")" );
	const QByteArray lat = place.lonLatKnown ? compoundAngle( place.latitude ) : QByteArray( "$" );
	const QByteArray lon = place.lonLatKnown ? compoundAngle( place.longitude ) : QByteArray( "$" );
	const int site = s.add( "IFCSITE(" + newGuid() + ",$,'Site',$,$," + ref( sitePlacement ) + ",$,$,.ELEMENT.," + lat + "," + lon + "," + num( oz, 3 ) + ",$,$)" );
	aggregate( s, project, { site } );
	properties( s, site, QStringLiteral( "Leica Cloud Mapper" ),
	            { { QStringLiteral( "Origin easting (m)" ), measure( "IFCLENGTHMEASURE", ox ) },
	              { QStringLiteral( "Origin northing (m)" ), measure( "IFCLENGTHMEASURE", oy ) },
	              { QStringLiteral( "Origin height (m)" ), measure( "IFCLENGTHMEASURE", oz ) },
	              { QStringLiteral( "Coordinate system" ), "IFCLABEL(" + text( crsName.isEmpty() ? QStringLiteral( "not known" ) : crsName ) + ")" } } );
	sh.wallStyle = surfaceStyle( s, QStringLiteral( "Wall" ), 0.86, 0.85, 0.82 );
	sh.slabStyle = surfaceStyle( s, QStringLiteral( "Floor" ), 0.62, 0.62, 0.62 );
	sh.roofStyle = surfaceStyle( s, QStringLiteral( "Roof" ), 0.62, 0.24, 0.20 );

	// ---- the buildings: storeys, outside walls, a floor slab each storey, a flat roof ----
	std::vector<int> siteParts, siteElements;
	int written = 0, walls = 0, storeysFound = 0, skipped = 0;
	for ( size_t index = 0; index < buildings.size(); ++index )
	{
		const GdbWriter::Building& b = buildings[index];
		if ( b.rings.empty() ) { ++skipped; continue; }
		std::vector<Ring> rings{ cleaned( b.rings.front(), ox, oy, true ) };
		if ( rings.front().empty() ) { ++skipped; continue; }
		for ( size_t k = 1; k < b.rings.size(); ++k )
		{
			Ring hole = cleaned( b.rings[k], ox, oy, false );
			if ( !hole.empty() ) rings.push_back( std::move( hole ) );
		}
		const double base = b.baseZ - oz;
		double height = b.roofZ - b.baseZ;
		if ( !( height > 0.5 ) ) height = b.heightM;
		if ( !( height > 0.5 ) || !std::isfinite( base ) ) { ++skipped; continue; }
		double area = std::fabs( signedArea( rings.front() ) ), perimeter = 0.0;
		for ( size_t k = 1; k < rings.size(); ++k ) area -= std::fabs( signedArea( rings[k] ) );
		for ( const Ring& r : rings )
			for ( size_t i = 0; i < r.size(); ++i )
				perimeter += std::hypot( r[( i + 1 ) % r.size()].first - r[i].first, r[( i + 1 ) % r.size()].second - r[i].second );
		const int    n       = std::max( 1, b.storeys );
		const double storeyH = height / n;
		const int    id      = b.id > 0 ? b.id : static_cast<int>( index ) + 1;
		const QString name   = !b.name.isEmpty() ? b.name
		                     : b.unit > 0        ? QStringLiteral( "Building %1 (unit %2 of block %3)" ).arg( id ).arg( b.unit ).arg( b.block )
		                                         : QStringLiteral( "Building %1" ).arg( id );
		const QString storeyWords = b.storeys > 0 ? QStringLiteral( ", %1 storeys (%2)" ).arg( b.storeys ).arg( b.floorsSeen ? QStringLiteral( "found in the scan" )
		                                                                                                                     : QStringLiteral( "estimated" ) )
		                                          : QString();
		const QString description = QStringLiteral( "%1 m high, %2 m%3 footprint%4 - measured from a 3D scan" )
		                                .arg( height, 0, 'f', 1 ).arg( area, 0, 'f', 0 ).arg( QChar( 0x00B2 ) ).arg( storeyWords );

		const int buildingPlacement = placementAbove( s, sh, sitePlacement, base );
		const int building = s.add( "IFCBUILDING(" + newGuid() + ",$," + text( name ) + "," + text( description ) + ",$," + ref( buildingPlacement )
		                            + ",$,$,.ELEMENT.," + num( b.baseZ, 3 ) + ",$,$)" );
		siteParts.push_back( building );
		std::vector<int> storeys, storeyPlacements;
		for ( int i = 0; i < n; ++i )
		{
			const QString storeyName = i == 0 ? QStringLiteral( "Ground floor" ) : QStringLiteral( "Level %1" ).arg( i + 1 );
			storeyPlacements.push_back( placementAbove( s, sh, buildingPlacement, i * storeyH ) );
			storeys.push_back( s.add( "IFCBUILDINGSTOREY(" + newGuid() + ",$," + text( storeyName + ( b.storeys > 0 && !b.floorsSeen && i > 0 ? QStringLiteral( " (estimated)" ) : QString() ) )
			                          + ",$,$," + ref( storeyPlacements.back() ) + ",$,$,.ELEMENT.," + num( i * storeyH, 3 ) + ")" ) );
		}
		aggregate( s, building, storeys );
		std::vector<std::vector<int>> inStorey( n );

		// the outside walls: one a side, full height, 20 cm thick inside the outline (courtyards' too)
		const int wallSolidPlacement = sh.world;
		int       side = 0;
		for ( const Ring& r : rings )
			for ( size_t i = 0; i < r.size(); ++i )
			{
				const auto&  p   = r[i];
				const auto&  q   = r[( i + 1 ) % r.size()];
				const double len = std::hypot( q.first - p.first, q.second - p.second );
				if ( len < 0.05 ) continue;
				const int at = s.add( "IFCAXIS2PLACEMENT3D(" + ref( s.point3( p.first, p.second, 0.0 ) ) + "," + ref( sh.zDir ) + ","
				                      + ref( s.direction( ( q.first - p.first ) / len, ( q.second - p.second ) / len, 0.0 ) ) + ")" );
				const int placement = s.add( "IFCLOCALPLACEMENT(" + ref( storeyPlacements.front() ) + "," + ref( at ) + ")" );
				const int centre    = s.add( "IFCAXIS2PLACEMENT2D(" + ref( s.point2( len / 2.0, kWall / 2.0 ) ) + ",$)" );
				const int rect      = s.add( "IFCRECTANGLEPROFILEDEF(.AREA.,$," + ref( centre ) + "," + num( len ) + "," + num( kWall ) + ")" );
				const int solid     = s.add( "IFCEXTRUDEDAREASOLID(" + ref( rect ) + "," + ref( wallSolidPlacement ) + "," + ref( sh.zDir ) + "," + num( height ) + ")" );
				const int wall      = product( s, "IFCWALL", QStringLiteral( "Wall %1" ).arg( ++side ), QString(), placement,
				                               bodyOf( s, sh, solid, "SweptSolid", sh.wallStyle ), ".SOLIDWALL." );
				quantities( s, wall, "Qto_WallBaseQuantities",
				            { { "LENGTH", "Length", len }, { "LENGTH", "Height", height }, { "LENGTH", "Width", kWall }, { "AREA", "GrossSideArea", len * height } } );
				inStorey.front().push_back( wall );
				++walls;
			}

		// a floor slab on each storey, the roof on top (one outline, shared)
		const int profile = areaProfile( s, rings );
		for ( int i = 0; i < n; ++i )
		{
			const int solid = s.add( "IFCEXTRUDEDAREASOLID(" + ref( profile ) + "," + ref( sh.world ) + "," + ref( sh.zDir ) + "," + num( kSlab ) + ")" );
			const int slab  = product( s, "IFCSLAB", QStringLiteral( "Floor - %1" ).arg( i == 0 ? QStringLiteral( "ground floor" ) : QStringLiteral( "level %1" ).arg( i + 1 ) ),
			                           QString(), placementAbove( s, sh, storeyPlacements[i], 0.0 ), bodyOf( s, sh, solid, "SweptSolid", sh.slabStyle ),
			                           i == 0 ? ".BASESLAB." : ".FLOOR." );
			quantities( s, slab, "Qto_SlabBaseQuantities",
			            { { "LENGTH", "Width", kSlab }, { "LENGTH", "Perimeter", perimeter }, { "AREA", "GrossArea", area }, { "VOLUME", "GrossVolume", area * kSlab } } );
			inStorey[i].push_back( slab );
		}
		{
			const int solid = s.add( "IFCEXTRUDEDAREASOLID(" + ref( profile ) + "," + ref( sh.world ) + "," + ref( sh.zDir ) + "," + num( kSlab ) + ")" );
			const int roof  = product( s, "IFCROOF", QStringLiteral( "Roof" ), QStringLiteral( "flat, at the measured roof height" ),
			                           placementAbove( s, sh, storeyPlacements.back(), storeyH - kSlab ), bodyOf( s, sh, solid, "SweptSolid", sh.roofStyle ),
			                           ".FLAT_ROOF." );
			quantities( s, roof, "Qto_RoofBaseQuantities", { { "AREA", "GrossArea", area }, { "AREA", "ProjectedArea", area } } );
			inStorey.back().push_back( roof );
		}
		for ( int i = 0; i < n; ++i ) contain( s, storeys[i], inStorey[i] );

		// its measures, where architects look for them
		quantities( s, building, "Qto_BuildingBaseQuantities",
		            { { "LENGTH", "Height", height }, { "AREA", "FootprintArea", area }, { "AREA", "GrossFloorArea", b.storeys > 0 ? area * b.storeys : 0.0 },
		              { "VOLUME", "GrossVolume", area * height } } );
		std::vector<Property> own{ { QStringLiteral( "Measured from" ), "IFCTEXT(" + text( QStringLiteral( "a 3D scan (point cloud), with Leica Cloud Mapper" ) ) + ")" },
		                           { QStringLiteral( "Height (m)" ), measure( "IFCLENGTHMEASURE", height, 2 ) },
		                           { QStringLiteral( "Footprint area (m2)" ), measure( "IFCAREAMEASURE", area, 1 ) },
		                           { QStringLiteral( "Ground level (m)" ), measure( "IFCLENGTHMEASURE", b.baseZ, 3 ) },
		                           { QStringLiteral( "Roof level (m)" ), measure( "IFCLENGTHMEASURE", b.baseZ + height, 3 ) } };
		if ( b.storeys > 0 )
		{
			own.push_back( { QStringLiteral( "Storeys" ), "IFCINTEGER(" + QByteArray::number( b.storeys ) + ")" } );
			own.push_back( { QStringLiteral( "Storeys found in the scan" ), b.floorsSeen ? QByteArray( "IFCBOOLEAN(.T.)" ) : QByteArray( "IFCBOOLEAN(.F.)" ) } );
		}
		properties( s, building, QStringLiteral( "Leica Cloud Mapper" ), own );
		if ( b.floorsSeen && b.storeys > 0 )
		{
			properties( s, building, QStringLiteral( "Pset_BuildingCommon" ), { { QStringLiteral( "NumberOfStoreys" ), "IFCINTEGER(" + QByteArray::number( b.storeys ) + ")" } } );
			++storeysFound;
		}
		++written;
	}

	// ---- the 3D models as they are: triangles, their colour, what their name says they are ----
	int modelsWritten = 0, terrain = 0;
	struct Pending
	{
		const Model* model;
		int          shape;
	};
	std::vector<Pending> inModels; // (their products are made once their storey is)
	for ( const Model& m : models )
	{
		if ( m.triangles.size() < 3 || m.xyz.size() < 9 ) continue;
		const auto kind   = kindOf( m.name );
		const bool ground = QByteArray( kind.first ) == "IFCGEOGRAPHICELEMENT";
		QByteArray coords( "IFCCARTESIANPOINTLIST3D((" );
		coords.reserve( static_cast<int>( m.xyz.size() * 11 ) );
		for ( size_t i = 0; i + 2 < m.xyz.size(); i += 3 )
		{
			if ( i ) coords += ',';
			coords += "(" + num( m.xyz[i] - ox, 3 ) + "," + num( m.xyz[i + 1] - oy, 3 ) + "," + num( m.xyz[i + 2] - oz, 3 ) + ")";
		}
		coords += "))";
		const int  pointList = s.add( coords );
		QByteArray faces( "IFCTRIANGULATEDFACESET(" + ref( pointList ) + ",$,$,(" );
		faces.reserve( static_cast<int>( m.triangles.size() * 8 ) );
		for ( size_t t = 0; t + 2 < m.triangles.size(); t += 3 )
		{
			if ( t ) faces += ',';
			faces += "(" + QByteArray::number( m.triangles[t] + 1 ) + "," + QByteArray::number( m.triangles[t + 1] + 1 ) + ","
			         + QByteArray::number( m.triangles[t + 2] + 1 ) + ")";
		}
		faces += "),$)";
		const int faceSet = s.add( faces );
		const int style   = surfaceStyle( s, m.name, m.r / 255.0, m.g / 255.0, m.b / 255.0 );
		const int shape   = bodyOf( s, sh, faceSet, "Tessellation", style );
		if ( ground )
		{
			siteElements.push_back( product( s, kind.first, m.name, QStringLiteral( "measured from a 3D scan" ), placementAbove( s, sh, sitePlacement, 0.0 ), shape, kind.second ) );
			++terrain;
		}
		else
		{
			inModels.push_back( { &m, shape } );
		}
		++modelsWritten;
	}
	if ( !inModels.empty() )
	{
		// (in a building of their own, "3D models", one storey)
		const int buildingPlacement = placementAbove( s, sh, sitePlacement, 0.0 );
		const int building = s.add( "IFCBUILDING(" + newGuid() + ",$," + text( QStringLiteral( "3D models" ) ) + ","
		                            + text( QStringLiteral( "3D models made by Leica Cloud Mapper, as they are" ) ) + ",$," + ref( buildingPlacement ) + ",$,$,.ELEMENT.,$,$,$)" );
		siteParts.push_back( building );
		const int storeyPlacement = placementAbove( s, sh, buildingPlacement, 0.0 );
		const int storey = s.add( "IFCBUILDINGSTOREY(" + newGuid() + ",$,'Model',$,$," + ref( storeyPlacement ) + ",$,$,.ELEMENT.,0.)" );
		aggregate( s, building, { storey } );
		std::vector<int> elements;
		for ( const Pending& p : inModels )
		{
			const auto kind = kindOf( p.model->name );
			elements.push_back( product( s, kind.first, p.model->name, QString(), placementAbove( s, sh, storeyPlacement, 0.0 ), p.shape, kind.second ) );
		}
		contain( s, storey, elements );
	}
	aggregate( s, site, siteParts );
	contain( s, site, siteElements );
	if ( written == 0 && modelsWritten == 0 )
	{
		error = QStringLiteral( "Nothing could be written: the outlines had no height (or fewer than 3 corners) and there was no 3D model." );
		return false;
	}

	// ---- the file ----
	QFile file( path );
	if ( !file.open( QIODevice::WriteOnly | QIODevice::Truncate ) )
	{
		error = QStringLiteral( "Cannot write %1 (%2)." ).arg( QFileInfo( path ).fileName(), file.errorString() );
		return false;
	}
	QByteArray head( "ISO-10303-21;\nHEADER;\nFILE_DESCRIPTION(('ViewDefinition [ReferenceView_V1.2]'),'2;1');\n" );
	// (LCM_VERSION: the edition's version - "2.15" the developer edition, "2.14" the user edition - given to this file by
	// LcmAiSources.cmake from leica/licence/LcmLicence.cmake)
	head += "FILE_NAME(" + text( QFileInfo( path ).fileName() ) + "," + text( QDateTime::currentDateTime().toString( Qt::ISODate ) )
	        + ",('Leica Cloud Mapper'),('Philoentree IT Digital Sdn. Bhd.'),'Leica Cloud Mapper " LCM_VERSION "','Leica Cloud Mapper','');\n";
	head += "FILE_SCHEMA(('IFC4'));\nENDSEC;\nDATA;\n";
	const bool ok = file.write( head ) == head.size() && file.write( s.body ) == s.body.size() && file.write( "ENDSEC;\nEND-ISO-10303-21;\n" ) > 0;
	file.close();
	if ( !ok )
	{
		error = QStringLiteral( "Could not finish writing %1 (the disk full?)." ).arg( QFileInfo( path ).fileName() );
		return false;
	}

	// ---- what is in it ----
	if ( written > 0 )
		notes << QStringLiteral( "%1 building%2 with %3 outside walls, a floor slab on each storey and a flat roof each, with their measures (height, "
		                         "footprint area, volume, wall lengths and areas)" )
		             .arg( written ).arg( written == 1 ? "" : "s" ).arg( walls )
		      + ( storeysFound > 0 ? QStringLiteral( "; %1 with the storeys found in the scan" ).arg( storeysFound ) : QString() );
	if ( skipped > 0 ) notes << QStringLiteral( "%1 outline%2 left out (no height, or too small)" ).arg( skipped ).arg( skipped == 1 ? "" : "s" );
	if ( modelsWritten > 0 )
		notes << QStringLiteral( "%1 3D model%2 as %3 (triangles, colours; photo textures are not carried by IFC)%4" )
		             .arg( modelsWritten ).arg( modelsWritten == 1 ? "" : "s" ).arg( modelsWritten == 1 ? QStringLiteral( "it is" ) : QStringLiteral( "they are" ) )
		             .arg( terrain > 0 ? QStringLiteral( ", %1 as terrain" ).arg( terrain ) : QString() );
	if ( !crsName.isEmpty() )
		notes << QStringLiteral( "placed on the map in %1%2" )
		             .arg( crsName )
		             .arg( place.lonLatKnown ? QStringLiteral( " (latitude %1, longitude %2)" ).arg( place.latitude, 0, 'f', 5 ).arg( place.longitude, 0, 'f', 5 ) : QString() );
	else
		notes << QStringLiteral( "not placed on the map (no coordinate system known): its 0,0,0 is E %1, N %2, height %3 - in the site's properties" )
		             .arg( ox, 0, 'f', 0 ).arg( oy, 0, 'f', 0 ).arg( oz, 0, 'f', 0 );
	notes << QStringLiteral( "opens in Revit (Insert > Link IFC), ArchiCAD, Tekla, ArcGIS Pro and free viewers such as BIMvision or Open IFC Viewer" );
	return true;
}
}
