//##########################################################################
//#                                                                        #
//#                 LEICA CLOUD MAPPER - qAniqAI plugin                    #
//#                                                                        #
//#  Opening GIS vector files (GDB, GeoPackage, GeoJSON, KML...) through   #
//#  GDAL                                                                  #
//#                                                                        #
//##########################################################################

#include "ccGisIO.h"
#include "ccGdbWriter.h"

#include <ccLog.h>
#include <ccMesh.h>
#include <ccPointCloud.h>
#include <ccPolyline.h>
#include <ccScalarField.h>

#include <QFileInfo>
#include <QRegularExpression>

#include <array>
#include <cmath>
#include <limits>
#include <numeric>
#include <vector>

#ifdef LCM_WITH_GDAL
#include <cpl_conv.h>
#include <cpl_error.h>
#include <cpl_string.h>
#include <cpl_vsi.h>
#include <gdal.h>
#include <ogr_api.h>
#include <ogr_srs_api.h>
#endif

GisFilter::GisFilter()
    : FileIOFilter( { "_GIS Filter (GDAL)",
                      DEFAULT_PRIORITY,
                      QStringList{ "gdb", "gdbtable", "gpkg", "geojson", "kml", "kmz", "gml", "fgb", "tab", "mif", "gpx", "zip" },
                      "gpkg",
                      QStringList{ "GIS vector data - File Geodatabase, GeoPackage, GeoJSON, KML (*.gdb *.gdbtable *.gpkg *.geojson *.kml *.kmz *.gml "
                                   "*.fgb *.tab *.mif *.gpx *.zip)" },
                      QStringList(),
                      Import } )
{
}

#ifndef LCM_WITH_GDAL

CC_FILE_ERROR GisFilter::loadFile( const QString&, ccHObject&, LoadParameters& )
{
	ccLog::Error( QStringLiteral( "This build of Leica Cloud Mapper has no GDAL: it cannot open GIS files." ) );
	return CC_FERR_THIRD_PARTY_LIB_FAILURE;
}

#else

namespace
{
	//! A polygon's triangles, the corners as indices into 'ring' (not closed): ear clipping in its own plane (Newell's
	//! normal); a fan when it has no clean ears left (a self-touching ring) or is very large
	void triangulate( const std::vector<CCVector3d>& ring, std::vector<std::array<unsigned, 3>>& out )
	{
		const size_t n = ring.size();
		if ( n < 3 ) return;
		CCVector3d normal( 0, 0, 0 );
		for ( size_t i = 0; i < n; ++i )
		{
			const CCVector3d& a = ring[i];
			const CCVector3d& b = ring[( i + 1 ) % n];
			normal.x += ( a.y - b.y ) * ( a.z + b.z );
			normal.y += ( a.z - b.z ) * ( a.x + b.x );
			normal.z += ( a.x - b.x ) * ( a.y + b.y );
		}
		if ( normal.norm() < 1e-12 ) return;
		normal.normalize();
		CCVector3d u = ( std::abs( normal.x ) < 0.9 ? CCVector3d( 1, 0, 0 ) : CCVector3d( 0, 1, 0 ) ).cross( normal );
		u.normalize();
		const CCVector3d v = normal.cross( u );
		std::vector<double> x( n ), y( n );
		for ( size_t i = 0; i < n; ++i )
		{
			x[i] = ( ring[i] - ring[0] ).dot( u );
			y[i] = ( ring[i] - ring[0] ).dot( v );
		}
		std::vector<unsigned> left( n );
		std::iota( left.begin(), left.end(), 0u );
		auto area2 = [&]( unsigned a, unsigned b, unsigned c ) { return ( x[b] - x[a] ) * ( y[c] - y[a] ) - ( y[b] - y[a] ) * ( x[c] - x[a] ); };
		if ( n <= 2000 )
		{
			while ( left.size() > 3 )
			{
				const size_t m   = left.size();
				bool         cut = false;
				for ( size_t i = 0; i < m && !cut; ++i )
				{
					const unsigned a = left[( i + m - 1 ) % m], b = left[i], c = left[( i + 1 ) % m];
					if ( area2( a, b, c ) <= 1e-12 ) continue; // (a corner turning in, or flat)
					bool ear = true;
					for ( unsigned p : left )
					{
						if ( p == a || p == b || p == c ) continue;
						if ( area2( a, b, p ) >= 0 && area2( b, c, p ) >= 0 && area2( c, a, p ) >= 0 ) { ear = false; break; }
					}
					if ( !ear ) continue;
					out.push_back( { a, b, c } );
					left.erase( left.begin() + static_cast<std::ptrdiff_t>( i ) );
					cut = true;
				}
				if ( !cut ) break;
			}
		}
		for ( size_t k = 1; k + 1 < left.size(); ++k ) out.push_back( { left[0], left[k], left[k + 1] } );
	}

	//! A feature's name: its name / label field when it has one
	QString featureName( OGRFeatureH feature, const QString& layer )
	{
		static const QRegularExpression nameField( "^(name|nama|label|title|bldg_?name|building_?name|road_?name)$", QRegularExpression::CaseInsensitiveOption );
		OGRFeatureDefnH defn = OGR_F_GetDefnRef( feature );
		for ( int i = 0; i < OGR_FD_GetFieldCount( defn ); ++i )
		{
			const QString field = QString::fromUtf8( OGR_Fld_GetNameRef( OGR_FD_GetFieldDefn( defn, i ) ) );
			if ( nameField.match( field ).hasMatch() && OGR_F_IsFieldSetAndNotNull( feature, i ) )
			{
				const QString value = QString::fromUtf8( OGR_F_GetFieldAsString( feature, i ) ).trimmed();
				if ( !value.isEmpty() ) return value.left( 80 );
			}
		}
		return QStringLiteral( "%1 %2" ).arg( layer ).arg( static_cast<qlonglong>( OGR_F_GetFID( feature ) ) );
	}

	//! One layer as it is read: its points, its lines and outlines, its 3D surfaces
	struct LayerParts
	{
		ccPointCloud*            points = nullptr;
		std::vector<QString>     pointFields;            //!< the numeric attributes kept as scalar fields
		std::vector<int>         pointFieldIndex;
		std::vector<std::vector<ScalarType>> pointValues;
		ccHObject*               lines = nullptr;        //!< the polylines
		size_t                   lineCount = 0;
		std::vector<CCVector3d>  meshVertices;           //!< the surfaces' corners (real coordinates)
		std::vector<std::array<unsigned, 3>> meshTriangles;
	};

	//! What a whole file is read with: the shift for large coordinates (the first point decides it)
	struct Reader
	{
		FileIOFilter::LoadParameters* parameters = nullptr;
		bool       shiftChecked = false;
		bool       keepShift    = false;
		CCVector3d shift{ 0, 0, 0 };
		size_t     skipped = 0;      //!< features past the most polylines one layer gets
		bool       failed  = false;  //!< out of memory

		void checkShift( const CCVector3d& p )
		{
			if ( shiftChecked ) return;
			shiftChecked = true;
			if ( FileIOFilter::HandleGlobalShift( p, shift, keepShift, *parameters ) )
				ccLog::Warning( QStringLiteral( "[GIS] Large coordinates: shifted by (%1; %2; %3)" ).arg( shift.x, 0, 'f', 2 ).arg( shift.y, 0, 'f', 2 ).arg( shift.z, 0, 'f', 2 ) );
		}

		static std::vector<CCVector3d> pointsOf( OGRGeometryH g )
		{
			std::vector<CCVector3d> out;
			const int n = OGR_G_GetPointCount( g );
			out.reserve( static_cast<size_t>( std::max( 0, n ) ) );
			for ( int i = 0; i < n; ++i ) out.emplace_back( OGR_G_GetX( g, i ), OGR_G_GetY( g, i ), OGR_G_GetZ( g, i ) );
			return out;
		}

		void addPolyline( LayerParts& parts, std::vector<CCVector3d> p, bool closed, const QString& name, OGRFeatureH feature )
		{
			if ( closed && p.size() > 1 && ( p.front() - p.back() ).norm() < 1e-9 ) p.pop_back();
			if ( p.size() < 2 ) return;
			if ( parts.lineCount >= 200000 ) { ++skipped; return; }
			checkShift( p.front() );
			ccPointCloud* vertices = new ccPointCloud( QStringLiteral( "vertices" ) );
			if ( !vertices->reserve( static_cast<unsigned>( p.size() ) ) ) { delete vertices; failed = true; return; }
			for ( const CCVector3d& q : p ) vertices->addPoint( ( q + shift ).toPC() );
			vertices->setEnabled( false );
			if ( keepShift ) vertices->setGlobalShift( shift );
			ccPolyline* poly = new ccPolyline( vertices );
			poly->addChild( vertices );
			if ( !poly->reserve( static_cast<unsigned>( p.size() ) ) ) { delete poly; failed = true; return; }
			poly->addPointIndex( 0, static_cast<unsigned>( p.size() ) );
			poly->setClosed( closed );
			poly->set2DMode( false );
			if ( keepShift ) poly->setGlobalShift( shift );
			poly->setName( name );
			// the attributes, in the polyline's properties
			OGRFeatureDefnH defn = OGR_F_GetDefnRef( feature );
			for ( int i = 0; i < OGR_FD_GetFieldCount( defn ) && i < 40; ++i )
			{
				if ( !OGR_F_IsFieldSetAndNotNull( feature, i ) ) continue;
				poly->setMetaData( QString::fromUtf8( OGR_Fld_GetNameRef( OGR_FD_GetFieldDefn( defn, i ) ) ), QString::fromUtf8( OGR_F_GetFieldAsString( feature, i ) ) );
			}
			if ( !parts.lines ) parts.lines = new ccHObject( QStringLiteral( "lines" ) );
			parts.lines->addChild( poly );
			++parts.lineCount;
		}

		void addPoint( LayerParts& parts, const CCVector3d& p, OGRFeatureH feature )
		{
			checkShift( p );
			if ( !parts.points )
			{
				parts.points = new ccPointCloud( QStringLiteral( "points" ) );
				OGRFeatureDefnH defn = OGR_F_GetDefnRef( feature );
				for ( int i = 0; i < OGR_FD_GetFieldCount( defn ); ++i )
				{
					const OGRFieldType type = OGR_Fld_GetType( OGR_FD_GetFieldDefn( defn, i ) );
					if ( type != OFTInteger && type != OFTInteger64 && type != OFTReal ) continue;
					parts.pointFields.push_back( QString::fromUtf8( OGR_Fld_GetNameRef( OGR_FD_GetFieldDefn( defn, i ) ) ) );
					parts.pointFieldIndex.push_back( i );
				}
				parts.pointValues.resize( parts.pointFields.size() );
				if ( keepShift ) parts.points->setGlobalShift( shift );
			}
			if ( parts.points->size() == parts.points->capacity() && !parts.points->reserve( std::max( 1024u, parts.points->size() * 2 ) ) ) { failed = true; return; }
			parts.points->addPoint( ( p + shift ).toPC() );
			for ( size_t k = 0; k < parts.pointFieldIndex.size(); ++k )
			{
				const int i = parts.pointFieldIndex[k];
				parts.pointValues[k].push_back( OGR_F_IsFieldSetAndNotNull( feature, i ) ? static_cast<ScalarType>( OGR_F_GetFieldAsDouble( feature, i ) )
				                                                                         : std::numeric_limits<ScalarType>::quiet_NaN() );
			}
		}

		//! A polygon: its rings as outlines, or (a surface: a wall, a sloped roof - 'surface') its triangles
		void addPolygon( LayerParts& parts, OGRGeometryH polygon, bool surface, const QString& name, OGRFeatureH feature )
		{
			const int rings = OGR_G_GetGeometryCount( polygon );
			if ( surface )
			{
				if ( rings < 1 ) return;
				std::vector<CCVector3d> ring = pointsOf( OGR_G_GetGeometryRef( polygon, 0 ) );
				if ( ring.size() > 1 && ( ring.front() - ring.back() ).norm() < 1e-9 ) ring.pop_back();
				if ( ring.size() < 3 ) return;
				checkShift( ring.front() );
				std::vector<std::array<unsigned, 3>> triangles;
				triangulate( ring, triangles );
				const unsigned first = static_cast<unsigned>( parts.meshVertices.size() );
				parts.meshVertices.insert( parts.meshVertices.end(), ring.begin(), ring.end() );
				for ( const auto& t : triangles ) parts.meshTriangles.push_back( { first + t[0], first + t[1], first + t[2] } );
				return;
			}
			for ( int r = 0; r < rings; ++r )
				addPolyline( parts, pointsOf( OGR_G_GetGeometryRef( polygon, r ) ), true, r == 0 ? name : QStringLiteral( "%1 (hole %2)" ).arg( name ).arg( r ), feature );
		}

		//! Whether a feature's polygons stand up anywhere (a 3D block: its flat roof and ground go with its walls)
		static bool standsUp( OGRGeometryH g )
		{
			const OGRwkbGeometryType type = wkbFlatten( OGR_G_GetGeometryType( g ) );
			if ( type == wkbPolygon || type == wkbTriangle )
			{
				if ( OGR_G_GetGeometryCount( g ) < 1 ) return false;
				const std::vector<CCVector3d> ring = pointsOf( OGR_G_GetGeometryRef( g, 0 ) );
				CCVector3d normal( 0, 0, 0 );
				for ( size_t i = 0; i + 1 < ring.size(); ++i )
				{
					const CCVector3d& a = ring[i];
					const CCVector3d& b = ring[i + 1];
					normal.x += ( a.y - b.y ) * ( a.z + b.z );
					normal.y += ( a.z - b.z ) * ( a.x + b.x );
					normal.z += ( a.x - b.x ) * ( a.y + b.y );
				}
				const double len = normal.norm();
				return len > 1e-12 && std::abs( normal.z ) / len < 0.95;
			}
			for ( int i = 0; i < OGR_G_GetGeometryCount( g ); ++i )
				if ( standsUp( OGR_G_GetGeometryRef( g, i ) ) ) return true;
			return false;
		}

		void addGeometry( LayerParts& parts, OGRGeometryH g, bool surface, const QString& name, OGRFeatureH feature )
		{
			if ( !g || failed ) return;
			const OGRwkbGeometryType type = wkbFlatten( OGR_G_GetGeometryType( g ) );
			switch ( type )
			{
			case wkbPoint:
				addPoint( parts, CCVector3d( OGR_G_GetX( g, 0 ), OGR_G_GetY( g, 0 ), OGR_G_GetZ( g, 0 ) ), feature );
				break;
			case wkbLineString:
			case wkbLinearRing:
				addPolyline( parts, pointsOf( g ), false, name, feature );
				break;
			case wkbPolygon:
			case wkbTriangle:
				addPolygon( parts, g, surface || type == wkbTriangle, name, feature );
				break;
			case wkbTIN:
			case wkbPolyhedralSurface:
				for ( int i = 0; i < OGR_G_GetGeometryCount( g ); ++i ) addGeometry( parts, OGR_G_GetGeometryRef( g, i ), true, name, feature );
				break;
			default: // multi-parts and collections
				for ( int i = 0; i < OGR_G_GetGeometryCount( g ); ++i )
					addGeometry( parts, OGR_G_GetGeometryRef( g, i ), surface, OGR_G_GetGeometryCount( g ) > 1 ? QStringLiteral( "%1.%2" ).arg( name ).arg( i + 1 ) : name, feature );
				break;
			}
		}
	};
}

CC_FILE_ERROR GisFilter::loadFile( const QString& filename, ccHObject& container, LoadParameters& parameters )
{
	QString why;
	if ( !GdbWriter::Available( why ) ) // (loads GDAL from the "gdal" folder)
	{
		ccLog::Error( QStringLiteral( "[GIS] %1" ).arg( why ).replace( QStringLiteral( "Saving a GDB (Esri File Geodatabase)" ), QStringLiteral( "Opening GIS files" ) ) );
		return CC_FERR_THIRD_PARTY_LIB_FAILURE;
	}
	const QFileInfo info( filename );
	const QString   suffix = info.suffix().toLower();
	QString source = info.absoluteFilePath();
	if ( suffix == "gdbtable" || suffix == "gdbtablx" || suffix == "gdbindexes" ) source = info.absolutePath(); // a table chosen inside a geodatabase: the geodatabase
	if ( suffix == "zip" )
	{
		// a zip: the GIS data in it (a geodatabase folder, a shapefile, a GeoPackage... the first one found)
		const QString zip = QStringLiteral( "/vsizip/" ) + source;
		source = zip;
		static const QRegularExpression vector( "\\.(?:shp|gpkg|geojson|json|kml|gml|fgb|tab|mif|gpx)$", QRegularExpression::CaseInsensitiveOption );
		static const QRegularExpression gdb( "^(.*?\\.gdb)/", QRegularExpression::CaseInsensitiveOption );
		char** entries = VSIReadDirRecursive( zip.toUtf8().constData() );
		for ( char** e = entries; e && *e; ++e )
		{
			const QString entry = QString::fromUtf8( *e ).replace( '\\', '/' );
			const QRegularExpressionMatch m = gdb.match( entry );
			if ( m.hasMatch() ) { source = zip + "/" + m.captured( 1 ); break; }
			if ( vector.match( entry ).hasMatch() ) { source = zip + "/" + entry; break; }
		}
		CSLDestroy( entries );
	}
	GDALDatasetH ds = GDALOpenEx( source.toUtf8().constData(), GDAL_OF_VECTOR | GDAL_OF_READONLY, nullptr, nullptr, nullptr );
	if ( !ds && suffix == "kmz" ) // (without the LIBKML driver: the KML inside)
		ds = GDALOpenEx( ( QStringLiteral( "/vsizip/" ) + source + QStringLiteral( "/doc.kml" ) ).toUtf8().constData(), GDAL_OF_VECTOR | GDAL_OF_READONLY, nullptr, nullptr, nullptr );
	if ( !ds )
	{
		const QString message = QString::fromUtf8( CPLGetLastErrorMsg() ).trimmed();
		ccLog::Error( QStringLiteral( "[GIS] Cannot open %1%2" ).arg( info.fileName(), message.isEmpty() ? QStringLiteral( ": not a GIS file GDAL knows" ) : QStringLiteral( ": " ) + message ) );
		return CC_FERR_READING;
	}

	Reader reader;
	reader.parameters = &parameters;
	ccHObject* file = new ccHObject( suffix == "gdbtable" ? QFileInfo( info.absolutePath() ).fileName() : info.fileName() );
	QStringList summary, notes;
	const int layerCount = GDALDatasetGetLayerCount( ds );
	for ( int li = 0; li < layerCount && !reader.failed; ++li )
	{
		OGRLayerH layer = GDALDatasetGetLayer( ds, li );
		if ( !layer ) continue;
		const QString layerName = QString::fromUtf8( OGR_L_GetName( layer ) );
		// longitude / latitude: to the UTM zone of the data, in metres like the scans
		OGRCoordinateTransformationH toUtm = nullptr;
		OGRSpatialReferenceH         srs   = OGR_L_GetSpatialRef( layer );
		QString                      crs;
		if ( srs )
		{
			const char* srsName = OSRGetName( srs );
			crs = srsName ? QString::fromUtf8( srsName ) : QString();
		}
		if ( srs && OSRIsGeographic( srs ) )
		{
			OGREnvelope env;
			if ( OGR_L_GetExtent( layer, &env, TRUE ) == OGRERR_NONE )
			{
				OGRSpatialReferenceH from = OSRClone( srs );
				OSRSetAxisMappingStrategy( from, OAMS_TRADITIONAL_GIS_ORDER );
				const double lon = 0.5 * ( env.MinX + env.MaxX ), lat = 0.5 * ( env.MinY + env.MaxY );
				const int zone = std::max( 1, std::min( 60, static_cast<int>( std::floor( ( lon + 180.0 ) / 6.0 ) ) + 1 ) );
				const int epsg = ( lat >= 0.0 ? 32600 : 32700 ) + zone;
				OGRSpatialReferenceH to = OSRNewSpatialReference( nullptr );
				if ( OSRImportFromEPSG( to, epsg ) == OGRERR_NONE )
				{
					OSRSetAxisMappingStrategy( to, OAMS_TRADITIONAL_GIS_ORDER );
					toUtm = OCTNewCoordinateTransformation( from, to );
					if ( toUtm ) notes << QStringLiteral( "%1: longitude / latitude turned into UTM zone %2%3 (EPSG:%4), in metres" ).arg( layerName ).arg( zone ).arg( lat >= 0.0 ? "N" : "S" ).arg( epsg );
				}
				OSRDestroySpatialReference( to );
				OSRDestroySpatialReference( from );
			}
		}

		LayerParts parts;
		qlonglong  features = 0;
		OGR_L_ResetReading( layer );
		while ( OGRFeatureH feature = OGR_L_GetNextFeature( layer ) )
		{
			++features;
			OGRGeometryH geometry = OGR_F_GetGeometryRef( feature );
			if ( geometry )
			{
				// curves as lines, then (longitude / latitude) to metres
				OGRGeometryH g = OGR_G_HasCurveGeometry( geometry, TRUE ) ? OGR_G_GetLinearGeometry( geometry, 0.0, nullptr ) : OGR_G_Clone( geometry );
				if ( g && toUtm ) OGR_G_Transform( g, toUtm );
				if ( g ) reader.addGeometry( parts, g, Reader::standsUp( g ), featureName( feature, layerName ), feature );
				if ( g ) OGR_G_DestroyGeometry( g );
			}
			OGR_F_Destroy( feature );
			if ( reader.failed ) break;
		}
		if ( toUtm ) OCTDestroyCoordinateTransformation( toUtm );

		// ---- the layer in the tree ----
		ccHObject* group = new ccHObject( layerName );
		if ( !crs.isEmpty() ) group->setMetaData( QStringLiteral( "Coordinate system" ), crs );
		QStringList made;
		if ( parts.points && parts.points->size() > 0 )
		{
			parts.points->shrinkToFit();
			for ( size_t k = 0; k < parts.pointFields.size(); ++k )
			{
				ccScalarField* sf = new ccScalarField( parts.pointFields[k].toStdString() );
				if ( !sf->resizeSafe( parts.points->size() ) ) { sf->release(); continue; }
				for ( unsigned i = 0; i < parts.points->size() && i < parts.pointValues[k].size(); ++i ) sf->setValue( i, parts.pointValues[k][i] );
				sf->computeMinAndMax();
				parts.points->addScalarField( sf );
			}
			parts.points->setName( QStringLiteral( "%1 - points" ).arg( layerName ) );
			parts.points->setPointSize( 4 );
			group->addChild( parts.points );
			made << QStringLiteral( "%1 point%2" ).arg( parts.points->size() ).arg( parts.points->size() == 1 ? "" : "s" );
		}
		else
		{
			delete parts.points;
		}
		if ( parts.lines )
		{
			parts.lines->setName( QStringLiteral( "%1 - lines" ).arg( layerName ) );
			group->addChild( parts.lines );
			made << QStringLiteral( "%1 line%2 / outline%2" ).arg( parts.lineCount ).arg( parts.lineCount == 1 ? "" : "s" );
		}
		if ( !parts.meshTriangles.empty() )
		{
			ccPointCloud* vertices = new ccPointCloud( QStringLiteral( "vertices" ) );
			ccMesh*       mesh     = nullptr;
			if ( vertices->reserve( static_cast<unsigned>( parts.meshVertices.size() ) ) )
			{
				for ( const CCVector3d& p : parts.meshVertices ) vertices->addPoint( ( p + reader.shift ).toPC() );
				if ( reader.keepShift ) vertices->setGlobalShift( reader.shift );
				mesh = new ccMesh( vertices );
				mesh->addChild( vertices );
				vertices->setEnabled( false );
				if ( mesh->reserve( parts.meshTriangles.size() ) )
				{
					for ( const auto& t : parts.meshTriangles ) mesh->addTriangle( t[0], t[1], t[2] );
					mesh->computeNormals( true );
					mesh->showNormals( true );
					mesh->setName( QStringLiteral( "%1 - surfaces" ).arg( layerName ) );
					group->addChild( mesh );
					made << QStringLiteral( "%1 triangles of 3D surfaces" ).arg( parts.meshTriangles.size() );
				}
				else
				{
					delete mesh;
					reader.failed = true;
				}
			}
			else
			{
				delete vertices;
				reader.failed = true;
			}
		}
		if ( group->getChildrenNumber() > 0 )
		{
			group->setName( QStringLiteral( "%1 (%2 feature%3)" ).arg( layerName ).arg( features ).arg( features == 1 ? "" : "s" ) );
			file->addChild( group );
			summary << QStringLiteral( "%1: %2" ).arg( layerName, made.join( ", " ) );
		}
		else
		{
			delete group;
			if ( features > 0 ) summary << QStringLiteral( "%1: %2 feature%3 with no shape (a table)" ).arg( layerName ).arg( features ).arg( features == 1 ? "" : "s" );
		}
	}
	GDALClose( ds );

	if ( reader.skipped > 0 ) notes << QStringLiteral( "%1 features past 200,000 in one layer were left out" ).arg( reader.skipped );
	ccLog::Print( QStringLiteral( "[GIS] %1: %2 layer(s) - %3%4" )
	                  .arg( info.fileName() ).arg( layerCount ).arg( summary.join( "; " ) )
	                  .arg( notes.isEmpty() ? QString() : QStringLiteral( " (%1)" ).arg( notes.join( "; " ) ) ) );
	if ( file->getChildrenNumber() == 0 )
	{
		delete file;
		if ( reader.failed ) return CC_FERR_NOT_ENOUGH_MEMORY;
		ccLog::Warning( QStringLiteral( "[GIS] %1 has no points, lines or shapes to show." ).arg( info.fileName() ) );
		return CC_FERR_NO_LOAD;
	}
	container.addChild( file );
	return reader.failed ? CC_FERR_NOT_ENOUGH_MEMORY : CC_FERR_NO_ERROR;
}

#endif
