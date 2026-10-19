#include "ccGdbWriter.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>

#ifdef LCM_WITH_GDAL

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <cpl_conv.h>
#include <cpl_error.h>
#include <cpl_string.h>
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

#endif
