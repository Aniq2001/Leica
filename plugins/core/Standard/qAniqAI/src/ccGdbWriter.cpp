#include "ccGdbWriter.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTextStream>

#ifdef LCM_WITH_GDAL

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <cpl_conv.h>
#include <cpl_error.h>
#include <cpl_string.h>
#include <cpl_vsi.h>
#include <gdal.h>
#include <ogr_api.h>
#include <ogr_srs_api.h>

namespace
{
	//! The "gdal" folder beside the application (gdal.dll, the DLLs it needs, proj\proj.db)
	QString gdalFolder()
	{
		return QDir( QCoreApplication::applicationDirPath() ).filePath( QStringLiteral( "gdal" ) );
	}

	//! gdal.dll loaded from its folder (its own DLLs found beside it), PROJ's database set: 1 done, -1 not there
	int s_loaded = 0;
	QString s_why;

	bool load()
	{
		if ( s_loaded == 0 )
		{
			const QString dll = QDir( gdalFolder() ).filePath( QStringLiteral( "gdal.dll" ) );
			HMODULE module = nullptr;
			if ( QFileInfo::exists( dll ) )
			{
				module = LoadLibraryExW( reinterpret_cast<LPCWSTR>( QDir::toNativeSeparators( dll ).utf16() ), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH );
			}
			if ( !module )
			{
				s_loaded = -1;
				s_why = QStringLiteral( "Saving a GDB (Esri File Geodatabase) needs the GDAL files in the \"gdal\" folder beside Leica Cloud Mapper (%1), and "
				                        "they are not there or could not be loaded. Reinstall Leica Cloud Mapper - or save as SHP: ArcGIS Pro imports a "
				                        "shapefile into a geodatabase in one step." )
				            .arg( QDir::toNativeSeparators( gdalFolder() ) );
			}
			else
			{
				// (the delay-loaded calls below bind to the gdal.dll just loaded)
				const QByteArray proj = QDir::toNativeSeparators( QDir( gdalFolder() ).filePath( QStringLiteral( "proj" ) ) ).toUtf8();
				CPLSetConfigOption( "PROJ_DATA", proj.constData() );
				const char* const paths[] = { proj.constData(), nullptr };
				OSRSetPROJSearchPaths( paths );
				GDALAllRegister();
				s_loaded = 1;
			}
		}
		return s_loaded > 0;
	}

	QString lastGdalError()
	{
		const QString message = QString::fromUtf8( CPLGetLastErrorMsg() ).trimmed();
		return message.isEmpty() ? QStringLiteral( "GDAL gave no reason" ) : message;
	}

	//! A ring of the building at height z, closed
	OGRGeometryH ringAt( const std::vector<std::pair<double, double>>& points, double z )
	{
		OGRGeometryH ring = OGR_G_CreateGeometry( wkbLinearRing );
		for ( const auto& p : points ) OGR_G_AddPoint( ring, p.first, p.second, z );
		if ( !points.empty() ) OGR_G_AddPoint( ring, points.front().first, points.front().second, z );
		return ring;
	}

	//! The outline with its courtyards at height z, as one polygon
	OGRGeometryH polygonAt( const GdbWriter::Building& b, double z )
	{
		OGRGeometryH polygon = OGR_G_CreateGeometry( wkbPolygon25D );
		for ( const auto& r : b.rings )
			if ( r.size() >= 3 ) OGR_G_AddGeometryDirectly( polygon, ringAt( r, z ) );
		return polygon;
	}

	void addField( OGRLayerH layer, const char* name, OGRFieldType type )
	{
		OGRFieldDefnH field = OGR_Fld_Create( name, type );
		OGR_L_CreateField( layer, field, TRUE );
		OGR_Fld_Destroy( field );
	}

	//! A layer of that name made anew (one already in the GDB is replaced)
	OGRLayerH newLayer( GDALDatasetH ds, const char* name, OGRSpatialReferenceH srs, bool multipatch )
	{
		for ( int i = GDALDatasetGetLayerCount( ds ) - 1; i >= 0; --i )
		{
			OGRLayerH old = GDALDatasetGetLayer( ds, i );
			if ( old && QString::fromUtf8( OGR_L_GetName( old ) ).compare( QString::fromUtf8( name ), Qt::CaseInsensitive ) == 0 )
				GDALDatasetDeleteLayer( ds, i );
		}
		char** options = nullptr;
		if ( multipatch ) options = CSLSetNameValue( options, "CREATE_MULTIPATCH", "YES" );
		OGRLayerH layer = GDALDatasetCreateLayer( ds, name, srs, wkbMultiPolygon25D, options );
		CSLDestroy( options );
		return layer;
	}
}

bool GdbWriter::Available( QString& error )
{
	if ( load() ) return true;
	error = s_why;
	return false;
}

bool GdbWriter::Write( const QString& path, const std::vector<Building>& buildings, int epsg, const QString& srsWkt, bool footprints,
                       QStringList& layers, QStringList& notes, QString& error )
{
	if ( !load() )
	{
		error = s_why;
		return false;
	}
	CPLErrorReset();
	const QByteArray file = QDir::toNativeSeparators( path ).toUtf8();
	GDALDatasetH ds = nullptr;
	if ( QFileInfo( path ).isDir() )
	{
		ds = GDALOpenEx( file.constData(), GDAL_OF_VECTOR | GDAL_OF_UPDATE, nullptr, nullptr, nullptr ); // a GDB already: added to
	}
	else
	{
		GDALDriverH driver = GDALGetDriverByName( "OpenFileGDB" );
		if ( !driver )
		{
			error = QStringLiteral( "This GDAL cannot write File Geodatabases (its OpenFileGDB driver is missing)." );
			return false;
		}
		ds = GDALCreate( driver, file.constData(), 0, 0, 0, GDT_Unknown, nullptr );
	}
	if ( !ds )
	{
		error = QStringLiteral( "Could not write the GDB %1: %2" ).arg( QDir::toNativeSeparators( path ), lastGdalError() );
		return false;
	}

	// ---- the coordinate system: the one asked for, else the scan's own ----
	OGRSpatialReferenceH srs = OSRNewSpatialReference( nullptr );
	bool srsSet = false;
	if ( epsg > 0 )
	{
		srsSet = OSRImportFromEPSG( srs, epsg ) == OGRERR_NONE;
		if ( !srsSet ) notes << QStringLiteral( "EPSG:%1 is not a coordinate system GDAL knows" ).arg( epsg );
	}
	if ( !srsSet && !srsWkt.isEmpty() )
	{
		const QByteArray wkt = srsWkt.toUtf8();
		srsSet = OSRSetFromUserInput( srs, wkt.constData() ) == OGRERR_NONE;
	}
	if ( srsSet )
	{
		OSRSetAxisMappingStrategy( srs, OAMS_TRADITIONAL_GIS_ORDER );
		const char* name = OSRGetName( srs );
		const char* authority = OSRGetAuthorityCode( srs, nullptr );
		notes << QStringLiteral( "coordinate system %1%2" ).arg( name ? QString::fromUtf8( name ) : QStringLiteral( "(no name)" ),
		                                                          authority ? QStringLiteral( " (EPSG:%1)" ).arg( authority ) : QString() );
	}
	else
	{
		OSRDestroySpatialReference( srs );
		srs = nullptr;
		notes << QStringLiteral( "no coordinate system in the GDB (the scan did not say which; ask again with it, for example \"save the buildings as "
		                         "gdb, EPSG 3375\") - set it in ArcGIS Pro with Define Projection" );
	}

	// ---- the layers ----
	const char* flatName  = footprints ? "Footprints" : "Buildings";
	const char* blockName = footprints ? "Footprints_3D" : "Buildings_3D";
	bool anyUnit = false, anyStoreys = false;
	for ( const Building& b : buildings )
	{
		anyUnit    = anyUnit || b.unit > 0;
		anyStoreys = anyStoreys || b.storeys > 0;
	}
	auto addFields = [&]( OGRLayerH layer )
	{
		addField( layer, "BLDG_ID", OFTInteger );
		if ( anyUnit )
		{
			addField( layer, "BLOCK", OFTInteger );
			addField( layer, "UNIT", OFTInteger );
		}
		addField( layer, "AREA_M2", OFTReal );
		addField( layer, "PERIM_M", OFTReal );
		addField( layer, "BASE_Z", OFTReal );
		addField( layer, "ROOF_Z", OFTReal );
		addField( layer, "HEIGHT_M", OFTReal );
		if ( anyStoreys )
		{
			addField( layer, "STOREYS", OFTInteger );
			addField( layer, "FLOOR_SEEN", OFTInteger );
			addField( layer, "FLOOR_M2", OFTReal );
		}
	};
	auto setFields = [&]( OGRFeatureH feature, const Building& b )
	{
		OGR_F_SetFieldInteger( feature, OGR_F_GetFieldIndex( feature, "BLDG_ID" ), b.id );
		if ( anyUnit )
		{
			OGR_F_SetFieldInteger( feature, OGR_F_GetFieldIndex( feature, "BLOCK" ), b.block );
			OGR_F_SetFieldInteger( feature, OGR_F_GetFieldIndex( feature, "UNIT" ), b.unit );
		}
		OGR_F_SetFieldDouble( feature, OGR_F_GetFieldIndex( feature, "AREA_M2" ), b.area );
		OGR_F_SetFieldDouble( feature, OGR_F_GetFieldIndex( feature, "PERIM_M" ), b.perimeter );
		OGR_F_SetFieldDouble( feature, OGR_F_GetFieldIndex( feature, "BASE_Z" ), b.baseZ );
		OGR_F_SetFieldDouble( feature, OGR_F_GetFieldIndex( feature, "ROOF_Z" ), b.roofZ );
		OGR_F_SetFieldDouble( feature, OGR_F_GetFieldIndex( feature, "HEIGHT_M" ), b.heightM );
		if ( anyStoreys )
		{
			OGR_F_SetFieldInteger( feature, OGR_F_GetFieldIndex( feature, "STOREYS" ), b.storeys );
			OGR_F_SetFieldInteger( feature, OGR_F_GetFieldIndex( feature, "FLOOR_SEEN" ), b.floorsSeen ? 1 : 0 );
			OGR_F_SetFieldDouble( feature, OGR_F_GetFieldIndex( feature, "FLOOR_M2" ), b.floorArea );
		}
	};

	bool ok = true;
	int flatCount = 0, blockCount = 0;
	OGRLayerH flat = newLayer( ds, flatName, srs, false );
	if ( !flat ) { error = QStringLiteral( "Could not make the layer %1 in the GDB: %2" ).arg( QString::fromUtf8( flatName ), lastGdalError() ); ok = false; }
	OGRLayerH block = ok ? newLayer( ds, blockName, srs, true ) : nullptr;
	if ( ok && !block ) { error = QStringLiteral( "Could not make the layer %1 in the GDB: %2" ).arg( QString::fromUtf8( blockName ), lastGdalError() ); ok = false; }
	if ( ok )
	{
		addFields( flat );
		addFields( block );
		for ( const Building& b : buildings )
		{
			if ( b.rings.empty() || b.rings.front().size() < 3 ) continue;
			// the footprint, at the ground
			OGRFeatureH feature = OGR_F_Create( OGR_L_GetLayerDefn( flat ) );
			setFields( feature, b );
			OGRGeometryH multi = OGR_G_CreateGeometry( wkbMultiPolygon25D );
			OGR_G_AddGeometryDirectly( multi, polygonAt( b, b.baseZ ) );
			OGR_F_SetGeometryDirectly( feature, multi );
			if ( OGR_L_CreateFeature( flat, feature ) == OGRERR_NONE ) ++flatCount;
			OGR_F_Destroy( feature );

			// the block in 3D: the ground, a wall on every edge (courtyards too) and the roof
			if ( !( b.roofZ > b.baseZ ) ) continue;
			feature = OGR_F_Create( OGR_L_GetLayerDefn( block ) );
			setFields( feature, b );
			multi = OGR_G_CreateGeometry( wkbMultiPolygon25D );
			OGR_G_AddGeometryDirectly( multi, polygonAt( b, b.baseZ ) );
			for ( const auto& r : b.rings )
			{
				for ( size_t i = 0; r.size() >= 3 && i < r.size(); ++i )
				{
					const auto& a = r[i];
					const auto& c = r[( i + 1 ) % r.size()];
					OGRGeometryH ring = OGR_G_CreateGeometry( wkbLinearRing );
					OGR_G_AddPoint( ring, a.first, a.second, b.baseZ );
					OGR_G_AddPoint( ring, c.first, c.second, b.baseZ );
					OGR_G_AddPoint( ring, c.first, c.second, b.roofZ );
					OGR_G_AddPoint( ring, a.first, a.second, b.roofZ );
					OGR_G_AddPoint( ring, a.first, a.second, b.baseZ );
					OGRGeometryH wall = OGR_G_CreateGeometry( wkbPolygon25D );
					OGR_G_AddGeometryDirectly( wall, ring );
					OGR_G_AddGeometryDirectly( multi, wall );
				}
			}
			OGR_G_AddGeometryDirectly( multi, polygonAt( b, b.roofZ ) );
			OGR_F_SetGeometryDirectly( feature, multi );
			if ( OGR_L_CreateFeature( block, feature ) == OGRERR_NONE ) ++blockCount;
			OGR_F_Destroy( feature );
		}
		if ( flatCount == 0 )
		{
			error = QStringLiteral( "No building could be written to the GDB: %1" ).arg( lastGdalError() );
			ok = false;
		}
	}
	GDALClose( ds );
	if ( srs ) OSRDestroySpatialReference( srs );
	if ( ok )
	{
		layers << QStringLiteral( "%1 (%2 polygons at the ground)" ).arg( QString::fromUtf8( flatName ) ).arg( flatCount )
		       << QStringLiteral( "%1 (%2 blocks in 3D - multipatch)" ).arg( QString::fromUtf8( blockName ) ).arg( blockCount );
	}
	return ok;
}

int GdbWriter::EpsgOfWkt( const QString& wkt )
{
	if ( wkt.trimmed().isEmpty() || !load() ) return 0;
	OGRSpatialReferenceH srs = OSRNewSpatialReference( nullptr );
	const QByteArray text = wkt.toUtf8();
	int epsg = 0;
	if ( OSRSetFromUserInput( srs, text.constData() ) == OGRERR_NONE )
	{
		OSRAutoIdentifyEPSG( srs );
		const char* key = OSRIsProjected( srs ) ? "PROJCS" : "GEOGCS";
		const char* authority = OSRGetAuthorityName( srs, key );
		const char* code = OSRGetAuthorityCode( srs, key );
		if ( authority && code && QString::fromUtf8( authority ).compare( "EPSG", Qt::CaseInsensitive ) == 0 ) epsg = QString::fromUtf8( code ).toInt();
	}
	OSRDestroySpatialReference( srs );
	return epsg;
}

namespace
{
	//! "lon,lat,alt" for a KML coordinates list
	QString kmlPoint( double lon, double lat, double alt )
	{
		return QStringLiteral( "%1,%2,%3" ).arg( lon, 0, 'f', 8 ).arg( lat, 0, 'f', 8 ).arg( alt, 0, 'f', 2 );
	}

	QString xmlText( const QString& text )
	{
		return text.toHtmlEscaped();
	}

	//! The transformation from 'epsg' (or 'srsWkt') to longitude / latitude (WGS 84, x = longitude, y = latitude); null when
	//! the system is not known - 'error' says why, or stays empty when no system was given at all. 'systemName': its name
	OGRCoordinateTransformationH toLonLatFrom( int epsg, const QString& srsWkt, QString& systemName, QString& error )
	{
		OGRSpatialReferenceH from = OSRNewSpatialReference( nullptr );
		bool known = epsg > 0 && OSRImportFromEPSG( from, epsg ) == OGRERR_NONE;
		if ( !known && !srsWkt.isEmpty() )
		{
			const QByteArray wkt = srsWkt.toUtf8();
			known = OSRSetFromUserInput( from, wkt.constData() ) == OGRERR_NONE;
		}
		if ( !known )
		{
			OSRDestroySpatialReference( from );
			if ( epsg > 0 ) error = QStringLiteral( "EPSG:%1 is not a coordinate system GDAL knows." ).arg( epsg );
			return nullptr;
		}
		OGRSpatialReferenceH wgs84 = OSRNewSpatialReference( nullptr );
		OSRImportFromEPSG( wgs84, 4326 );
		OSRSetAxisMappingStrategy( from, OAMS_TRADITIONAL_GIS_ORDER );
		OSRSetAxisMappingStrategy( wgs84, OAMS_TRADITIONAL_GIS_ORDER ); // x = longitude, y = latitude
		OGRCoordinateTransformationH toLonLat = OCTNewCoordinateTransformation( from, wgs84 );
		const char* fromName = OSRGetName( from );
		systemName = fromName ? QString::fromUtf8( fromName ) : QStringLiteral( "the scan's coordinate system" );
		OSRDestroySpatialReference( from );
		OSRDestroySpatialReference( wgs84 );
		if ( !toLonLat ) error = QStringLiteral( "Could not turn %1 into longitude / latitude: %2" ).arg( systemName, lastGdalError() );
		return toLonLat;
	}
}

bool LonLat::Transform( std::vector<double>& x, std::vector<double>& y, int epsg, const QString& srsWkt, QString& systemName, QString& error )
{
	if ( !load() )
	{
		error = s_why;
		error.replace( QStringLiteral( "Saving a GDB (Esri File Geodatabase)" ), QStringLiteral( "Placing it in longitude / latitude" ) );
		return false;
	}
	CPLErrorReset();
	OGRCoordinateTransformationH toLonLat = toLonLatFrom( epsg, srsWkt, systemName, error );
	if ( !toLonLat ) return false;
	const bool ok = x.empty() || OCTTransform( toLonLat, static_cast<int>( x.size() ), x.data(), y.data(), nullptr );
	OCTDestroyCoordinateTransformation( toLonLat );
	if ( !ok ) error = QStringLiteral( "Some points could not be turned into longitude / latitude from %1 - is that the scan's coordinate system?" ).arg( systemName );
	return ok;
}

bool KmzWriter::Write( const QString& path, const QString& title, const std::vector<GdbWriter::Building>& buildings, const std::vector<Line>& lines,
                       int epsg, const QString& srsWkt, QStringList& notes, QString& error )
{
	if ( !load() )
	{
		error = s_why;
		error.replace( QStringLiteral( "Saving a GDB (Esri File Geodatabase)" ), QStringLiteral( "Saving a KMZ (Google Earth)" ) );
		return false;
	}
	if ( buildings.empty() && lines.empty() )
	{
		error = QStringLiteral( "Nothing to put in the KMZ: it holds building outlines and lines (contours, sections, outlines)." );
		return false;
	}
	CPLErrorReset();
	// ---- from the scan's coordinate system to longitude / latitude ----
	QString systemName;
	OGRCoordinateTransformationH toLonLat = toLonLatFrom( epsg, srsWkt, systemName, error );
	if ( !toLonLat )
	{
		if ( error.isEmpty() )
			error = QStringLiteral( "The scan does not say where on Earth it is, so Google Earth could not place it. Ask again with its coordinate "
			                        "system, for example \"save as kmz, epsg 32649\" (WGS 84 / UTM zone 49N: Kuching and most of Sarawak)." );
		return false;
	}
	bool transformed = true;
	auto ring = [&]( const std::vector<std::pair<double, double>>& points, double alt ) -> QString
	{
		std::vector<double> x, y;
		for ( const auto& p : points ) { x.push_back( p.first ); y.push_back( p.second ); }
		if ( !points.empty() ) { x.push_back( points.front().first ); y.push_back( points.front().second ); } // (closed)
		if ( !x.empty() && !OCTTransform( toLonLat, static_cast<int>( x.size() ), x.data(), y.data(), nullptr ) ) transformed = false;
		QStringList coordinates;
		for ( size_t k = 0; k < x.size(); ++k ) coordinates << kmlPoint( x[k], y[k], alt );
		return coordinates.join( ' ' );
	};

	// ---- the KML ----
	QString kml;
	QTextStream out( &kml );
	out << "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<kml xmlns=\"http://www.opengis.net/kml/2.2\">\n<Document>\n"
	    << "<name>" << xmlText( title ) << "</name>\n"
	    << "<description>Made by Leica Cloud Mapper from " << xmlText( systemName ) << "</description>\n"
	    // colours are aabbggrr: Leica red blocks, white edges; yellow footprints and lines
	    << "<Style id=\"block\"><LineStyle><color>ffffffff</color><width>1.5</width></LineStyle><PolyStyle><color>d92a10d0</color></PolyStyle></Style>\n"
	    << "<Style id=\"footprint\"><LineStyle><color>ff00d4ff</color><width>2</width></LineStyle><PolyStyle><color>4000d4ff</color></PolyStyle></Style>\n"
	    << "<Style id=\"line\"><LineStyle><color>ff00d4ff</color><width>2</width></LineStyle><PolyStyle><fill>0</fill></PolyStyle></Style>\n";
	int blocks = 0, footprintCount = 0, lineCount = 0;
	if ( !buildings.empty() )
	{
		auto polygon = [&]( const GdbWriter::Building& b, double alt, bool extruded ) -> QString
		{
			QString p = QStringLiteral( "<Polygon>" );
			p += extruded ? QStringLiteral( "<extrude>1</extrude><altitudeMode>relativeToGround</altitudeMode>" )
			              : QStringLiteral( "<tessellate>1</tessellate><altitudeMode>clampToGround</altitudeMode>" );
			for ( size_t r = 0; r < b.rings.size(); ++r )
			{
				if ( b.rings[r].size() < 3 ) continue;
				const char* boundary = r == 0 ? "outerBoundaryIs" : "innerBoundaryIs";
				p += QStringLiteral( "<%1><LinearRing><coordinates>%2</coordinates></LinearRing></%1>" ).arg( boundary, ring( b.rings[r], alt ) );
			}
			return p + QStringLiteral( "</Polygon>" );
		};
		auto about = [&]( const GdbWriter::Building& b ) -> QString
		{
			QStringList rows;
			rows << QStringLiteral( "<Data name=\"height_m\"><value>%1</value></Data>" ).arg( b.heightM, 0, 'f', 1 )
			     << QStringLiteral( "<Data name=\"area_m2\"><value>%1</value></Data>" ).arg( b.area, 0, 'f', 1 )
			     << QStringLiteral( "<Data name=\"perimeter_m\"><value>%1</value></Data>" ).arg( b.perimeter, 0, 'f', 1 );
			if ( b.storeys > 0 ) rows << QStringLiteral( "<Data name=\"storeys\"><value>%1</value></Data>" ).arg( b.storeys );
			if ( b.floorArea > 0.0 ) rows << QStringLiteral( "<Data name=\"floor_area_m2\"><value>%1</value></Data>" ).arg( b.floorArea, 0, 'f', 1 );
			return QStringLiteral( "<ExtendedData>%1</ExtendedData>" ).arg( rows.join( QString() ) );
		};
		auto nameOf = [&]( const GdbWriter::Building& b )
		{
			return b.unit > 0 ? QStringLiteral( "Block %1 unit %2" ).arg( b.block ).arg( b.unit ) : QStringLiteral( "Building %1" ).arg( b.id );
		};
		out << "<Folder><name>Buildings in 3D</name>\n";
		for ( const GdbWriter::Building& b : buildings )
		{
			if ( b.rings.empty() || b.rings.front().size() < 3 ) continue;
			const double height = b.heightM > 0.5 ? b.heightM : 3.0; // (a building seen without its height: one storey)
			out << "<Placemark><name>" << nameOf( b ) << "</name><styleUrl>#block</styleUrl>"
			    << QStringLiteral( "<description>%1 m high, %2 m2%3</description>" ).arg( b.heightM, 0, 'f', 1 ).arg( b.area, 0, 'f', 0 )
			           .arg( b.storeys > 0 ? QStringLiteral( ", %1 storey%2" ).arg( b.storeys ).arg( b.storeys > 1 ? "s" : "" ) : QString() )
			    << about( b ) << polygon( b, height, true ) << "</Placemark>\n";
			++blocks;
		}
		out << "</Folder>\n<Folder><name>Footprints</name><visibility>0</visibility>\n";
		for ( const GdbWriter::Building& b : buildings )
		{
			if ( b.rings.empty() || b.rings.front().size() < 3 ) continue;
			out << "<Placemark><name>" << nameOf( b ) << "</name><visibility>0</visibility><styleUrl>#footprint</styleUrl>" << about( b )
			    << polygon( b, 0.0, false ) << "</Placemark>\n";
			++footprintCount;
		}
		out << "</Folder>\n";
	}
	if ( !lines.empty() )
	{
		out << "<Folder><name>Lines</name>\n";
		for ( const Line& l : lines )
		{
			if ( l.points.size() < 2 ) continue;
			std::vector<std::pair<double, double>> xy;
			for ( const auto& p : l.points ) xy.emplace_back( p[0], p[1] );
			QString coordinates;
			if ( l.closed )
			{
				coordinates = ring( xy, 0.0 );
			}
			else
			{
				std::vector<double> x, y;
				for ( const auto& p : xy ) { x.push_back( p.first ); y.push_back( p.second ); }
				if ( !OCTTransform( toLonLat, static_cast<int>( x.size() ), x.data(), y.data(), nullptr ) ) transformed = false;
				QStringList c;
				for ( size_t k = 0; k < x.size(); ++k ) c << kmlPoint( x[k], y[k], 0.0 );
				coordinates = c.join( ' ' );
			}
			out << "<Placemark><name>" << xmlText( l.name.isEmpty() ? QStringLiteral( "Line %1" ).arg( lineCount + 1 ) : l.name ) << "</name><styleUrl>#line</styleUrl>";
			if ( l.closed )
				out << "<Polygon><tessellate>1</tessellate><altitudeMode>clampToGround</altitudeMode><outerBoundaryIs><LinearRing><coordinates>"
				    << coordinates << "</coordinates></LinearRing></outerBoundaryIs></Polygon>";
			else
				out << "<LineString><tessellate>1</tessellate><altitudeMode>clampToGround</altitudeMode><coordinates>" << coordinates
				    << "</coordinates></LineString>";
			out << "</Placemark>\n";
			++lineCount;
		}
		out << "</Folder>\n";
	}
	out << "</Document>\n</kml>\n";
	out.flush();
	OCTDestroyCoordinateTransformation( toLonLat );
	if ( !transformed )
	{
		error = QStringLiteral( "Some points could not be turned into longitude / latitude from %1 - is that the scan's coordinate system?" ).arg( systemName );
		return false;
	}

	// ---- written: the KML itself, or zipped as a KMZ (doc.kml inside) ----
	const QByteArray bytes = kml.toUtf8();
	QFile::remove( path );
	if ( path.endsWith( QLatin1String( ".kml" ), Qt::CaseInsensitive ) )
	{
		QFile file( path );
		if ( !file.open( QIODevice::WriteOnly | QIODevice::Truncate ) || file.write( bytes ) != bytes.size() )
		{
			error = QStringLiteral( "Could not write %1." ).arg( QDir::toNativeSeparators( path ) );
			return false;
		}
	}
	else
	{
		const QByteArray inside = ( QStringLiteral( "/vsizip/" ) + QDir::fromNativeSeparators( QFileInfo( path ).absoluteFilePath() ) + QStringLiteral( "/doc.kml" ) ).toUtf8();
		VSILFILE* zipped = VSIFOpenL( inside.constData(), "wb" );
		const bool written = zipped && VSIFWriteL( bytes.constData(), 1, static_cast<size_t>( bytes.size() ), zipped ) == static_cast<size_t>( bytes.size() );
		if ( zipped ) VSIFCloseL( zipped );
		if ( !written || !QFileInfo::exists( path ) )
		{
			error = QStringLiteral( "Could not write the KMZ %1: %2" ).arg( QDir::toNativeSeparators( path ), lastGdalError() );
			return false;
		}
	}
	if ( blocks ) notes << QStringLiteral( "%1 building%2 in 3D at their measured heights, with their footprints (a folder, off at first)" )
	                         .arg( blocks ).arg( blocks > 1 ? "s" : "" );
	if ( lineCount ) notes << QStringLiteral( "%1 line%2 on the ground" ).arg( lineCount ).arg( lineCount > 1 ? "s" : "" );
	notes << QStringLiteral( "placed from %1" ).arg( systemName );
	return true;
}

#else // no GDAL in this build

bool GdbWriter::Available( QString& error )
{
	error = QStringLiteral( "This version of Leica Cloud Mapper cannot save a GDB (Esri File Geodatabase). Save as SHP instead: ArcGIS Pro imports a "
	                        "shapefile into a geodatabase in one step." );
	return false;
}

bool GdbWriter::Write( const QString&, const std::vector<Building>&, int, const QString&, bool, QStringList&, QStringList&, QString& error )
{
	return Available( error );
}

int GdbWriter::EpsgOfWkt( const QString& )
{
	return 0;
}

bool KmzWriter::Write( const QString&, const QString&, const std::vector<GdbWriter::Building>&, const std::vector<Line>&, int, const QString&, QStringList&,
                       QString& error )
{
	error = QStringLiteral( "This version of Leica Cloud Mapper cannot save a KMZ (Google Earth)." );
	return false;
}

bool LonLat::Transform( std::vector<double>&, std::vector<double>&, int, const QString&, QString&, QString& error )
{
	error = QStringLiteral( "This version of Leica Cloud Mapper cannot turn coordinates into longitude / latitude." );
	return false;
}

#endif
