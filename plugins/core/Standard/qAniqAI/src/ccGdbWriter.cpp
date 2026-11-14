#include "ccGdbWriter.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QBuffer>
#include <QImage>
#include <QImageReader>
#include <QLocale>
#include <QMap>
#include <QRegularExpression>
#include <QTextStream>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <exception>
#include <limits>
#include <thread>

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

	//! The GDB at 'path' opened to add to (when it is one already) or made; null: 'error' says why
	GDALDatasetH openGdb( const QString& path, QString& error )
	{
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
				return nullptr;
			}
			ds = GDALCreate( driver, file.constData(), 0, 0, 0, GDT_Unknown, nullptr );
		}
		if ( !ds ) error = QStringLiteral( "Could not write the GDB %1: %2" ).arg( QDir::toNativeSeparators( path ), lastGdalError() );
		return ds;
	}

	//! The coordinate system asked for, else the scan's own; null when neither (the note says so, with 'askWith' - the
	//! request that names it)
	OGRSpatialReferenceH srsFor( int epsg, const QString& srsWkt, const QString& askWith, QStringList& notes )
	{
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
			return srs;
		}
		OSRDestroySpatialReference( srs );
		notes << QStringLiteral( "no coordinate system in the GDB (the scan did not say which; ask again with it, for example \"%1\") - set it in "
		                         "ArcGIS Pro with Define Projection" )
		             .arg( askWith );
		return nullptr;
	}

	//! Each layer's extent written into the GDB's own description of it (its item in GDB_Items): GDAL leaves it empty
	//! (<Extent xsi:nil="true">), and ArcGIS Pro's Zoom To Layer then had nowhere to go (the Yayasan Sarawak model,
	//! 29 Oct 2026). The GDB is closed when this is called
	void fillExtents( const QString& path )
	{
		const QByteArray file = QDir::toNativeSeparators( path ).toUtf8();
		const char* const openOptions[] = { "LIST_ALL_TABLES=YES", nullptr };
		GDALDatasetH ds = GDALOpenEx( file.constData(), GDAL_OF_VECTOR | GDAL_OF_UPDATE, nullptr, openOptions, nullptr );
		if ( !ds ) return;
		QMap<QString, OGREnvelope3D> extents;
		for ( int i = 0; i < GDALDatasetGetLayerCount( ds ); ++i )
		{
			OGRLayerH layer = GDALDatasetGetLayer( ds, i );
			const QString name = QString::fromUtf8( OGR_L_GetName( layer ) );
			if ( name.startsWith( QLatin1String( "GDB_" ) ) || OGR_L_GetGeomType( layer ) == wkbNone || OGR_L_GetFeatureCount( layer, TRUE ) <= 0 ) continue;
			OGREnvelope3D e;
			if ( OGR_L_GetExtent3D( layer, 0, &e, TRUE ) == OGRERR_NONE && e.MinX <= e.MaxX ) extents[name] = e;
		}
		OGRLayerH items = GDALDatasetGetLayerByName( ds, "GDB_Items" );
		if ( items && !extents.isEmpty() )
		{
			static const QRegularExpression empty( "<Extent xsi:nil=\"true\"\\s*(?:/>|>\\s*</Extent>)" );
			static const QRegularExpression system( "<SpatialReference xsi:type=\"[^\"]+\">.*?</SpatialReference>", QRegularExpression::DotMatchesEverythingOption );
			OGR_L_ResetReading( items );
			while ( OGRFeatureH item = OGR_L_GetNextFeature( items ) )
			{
				const QString name = QString::fromUtf8( OGR_F_GetFieldAsString( item, OGR_F_GetFieldIndex( item, "Name" ) ) );
				const int field = OGR_F_GetFieldIndex( item, "Definition" );
				QString definition = field >= 0 ? QString::fromUtf8( OGR_F_GetFieldAsString( item, field ) ) : QString();
				if ( extents.contains( name ) && empty.match( definition ).hasMatch() )
				{
					const OGREnvelope3D& e = extents[name];
					auto n = []( double v ) { return QString::number( v, 'g', 17 ); };
					QString envelope = QStringLiteral( "<Extent xsi:type=\"typens:EnvelopeN\"><XMin>%1</XMin><YMin>%2</YMin><XMax>%3</XMax><YMax>%4</YMax>" )
					                       .arg( n( e.MinX ), n( e.MinY ), n( e.MaxX ), n( e.MaxY ) );
					if ( definition.contains( QLatin1String( "<HasZ>true</HasZ>" ) ) )
						envelope += QStringLiteral( "<ZMin>%1</ZMin><ZMax>%2</ZMax>" ).arg( n( e.MinZ ), n( e.MaxZ ) );
					envelope += system.match( definition ).captured( 0 ) + QStringLiteral( "</Extent>" );
					definition.replace( empty, envelope );
					const QByteArray bytes = definition.toUtf8();
					OGR_F_SetFieldString( item, field, bytes.constData() );
					OGR_L_SetFeature( items, item );
				}
				OGR_F_Destroy( item );
			}
		}
		GDALClose( ds );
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
	GDALDatasetH ds = openGdb( path, error );
	if ( !ds ) return false;

	// ---- the coordinate system: the one asked for, else the scan's own ----
	OGRSpatialReferenceH srs = srsFor( epsg, srsWkt, QStringLiteral( "save the buildings as gdb, EPSG 3375" ), notes );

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
	if ( ok ) fillExtents( path );
	if ( ok )
	{
		layers << QStringLiteral( "%1 (%2 polygons at the ground)" ).arg( QString::fromUtf8( flatName ) ).arg( flatCount )
		       << QStringLiteral( "%1 (%2 blocks in 3D - multipatch)" ).arg( QString::fromUtf8( blockName ) ).arg( blockCount );
	}
	return ok;
}

// ---------------------------------------------------------------------------
// The model with its texture: Esri's textured multipatch (a "general multipatch" with texture coordinates and
// materials, the JPEGs inside the GDB), which GDAL cannot write. GDAL writes the layer with a stand-in feature (the
// model's box); the feature's geometry is then replaced in the table by the textured one. The layout was read off a
// GDB ArcGIS Pro wrote itself (the user's procedural multipatches: 287 materials, 285 JPEGs, 29 Oct 2026) and
// GDAL's reader (filegdbtable.cpp): the geometry as varints like GDAL's, then the texture coordinates (their count,
// 2, the count of each part but the last, then u v as floats) and the materials (their count, 3, 0, the length of
// each, then each: 01 R G B, 02 3 width height size 3 JPEG, 04 01); a part's material is its type >> 16
// ---------------------------------------------------------------------------
namespace
{
	void putVarUInt( QByteArray& b, quint64 v )
	{
		while ( v >= 0x80 )
		{
			b.append( static_cast<char>( ( v & 0x7F ) | 0x80 ) );
			v >>= 7;
		}
		b.append( static_cast<char>( v ) );
	}
	//! the File Geodatabase's signed varint: 6 bits and the sign (0x40) in the first byte, 7 bits in the others
	void putVarInt( QByteArray& b, qint64 v )
	{
		quint64 u     = static_cast<quint64>( v < 0 ? -v : v );
		quint8  first = static_cast<quint8>( ( u & 0x3F ) | ( v < 0 ? 0x40 : 0 ) );
		u >>= 6;
		if ( u ) first |= 0x80;
		b.append( static_cast<char>( first ) );
		while ( u )
		{
			quint8 c = static_cast<quint8>( u & 0x7F );
			u >>= 7;
			if ( u ) c |= 0x80;
			b.append( static_cast<char>( c ) );
		}
	}
	bool getVarUInt( const QByteArray& b, qint64& i, quint64& v )
	{
		v = 0;
		for ( int s = 0; i < b.size() && s < 64; s += 7 )
		{
			const quint8 c = static_cast<quint8>( b[static_cast<int>( i++ )] );
			v |= static_cast<quint64>( c & 0x7F ) << s;
			if ( !( c & 0x80 ) ) return true;
		}
		return false;
	}
	template <typename T> void putLE( QByteArray& b, T v )
	{
		char raw[sizeof( T )];
		std::memcpy( raw, &v, sizeof( T ) );
		b.append( raw, static_cast<int>( sizeof( T ) ) );
	}
	template <typename T> T getLE( const QByteArray& b, qint64 at )
	{
		T v{};
		if ( at >= 0 && at + static_cast<qint64>( sizeof( T ) ) <= b.size() ) std::memcpy( &v, b.constData() + at, sizeof( T ) );
		return v;
	}

	//! What a row needs from a table's field descriptions: the geometry's origin and scale, the nullable fields
	struct TableLayout
	{
		double xo = 0.0, yo = 0.0, xys = 1.0, zo = 0.0, zs = 1.0;
		int    nullable      = 0;
		bool   geometryFirst = false; //!< the geometry is the first field stored in a row (OBJECTID is not stored)
		bool   ok            = false;
	};
	TableLayout layoutOf( const QByteArray& t )
	{
		TableLayout l;
		qint64 i = getLE<qint64>( t, 32 ) + 8; // (the section's size and version)
		i += 4;                                  // layer flags
		const int fields = getLE<qint16>( t, i );
		i += 2;
		bool stored = false;
		for ( int f = 0; f < fields && i < t.size(); ++f )
		{
			i += 1 + 2 * static_cast<quint8>( t[static_cast<int>( i )] ); // name
			i += 1 + 2 * static_cast<quint8>( t[static_cast<int>( i )] ); // alias
			const int type = static_cast<quint8>( t[static_cast<int>( i++ )] );
			bool nullable = false;
			if ( type == 4 ) // string: max length, flag, default
			{
				i += 4;
				const quint8 flag = static_cast<quint8>( t[static_cast<int>( i++ )] );
				nullable = flag & 1;
				if ( flag & 4 )
				{
					quint64 n = 0;
					getVarUInt( t, i, n );
					i += static_cast<qint64>( n );
				}
			}
			else if ( type == 6 ) // OBJECTID
			{
				i += 2;
			}
			else if ( type == 7 ) // geometry
			{
				++i;
				nullable = static_cast<quint8>( t[static_cast<int>( i++ )] ) & 1;
				i += 2 + getLE<qint16>( t, i ); // its coordinate system
				const quint8 g    = static_cast<quint8>( t[static_cast<int>( i++ )] );
				const bool   hasM = g & 2, hasZ = g & 4;
				l.xo  = getLE<double>( t, i );
				l.yo  = getLE<double>( t, i + 8 );
				l.xys = getLE<double>( t, i + 16 );
				i += 24;
				if ( hasM ) i += 16;
				if ( hasZ )
				{
					l.zo = getLE<double>( t, i );
					l.zs = getLE<double>( t, i + 8 );
					i += 16;
				}
				i += 8 + ( hasM ? 8 : 0 ) + ( hasZ ? 8 : 0 ); // tolerances
				i += 32 + ( hasZ ? 16 : 0 );                   // extent
				const quint32 grid = getLE<quint32>( t, i + 1 );
				if ( hasM && !( t[static_cast<int>( i )] == 0 && grid >= 1 && grid <= 3 ) ) i += 16;
				++i;
				i += 4 + 8 * static_cast<qint64>( getLE<quint32>( t, i ) );
				l.geometryFirst = !stored;
				l.ok            = hasZ && l.xys > 0.0 && l.zs > 0.0;
			}
			else // the fixed ones: width, flag, a default
			{
				const quint8 flag = static_cast<quint8>( t[static_cast<int>( i + 1 )] );
				i += 2;
				nullable = flag & 1;
				if ( flag & 4 ) i += 1 + static_cast<quint8>( t[static_cast<int>( i )] );
			}
			if ( type != 6 ) stored = true;
			if ( nullable ) ++l.nullable;
		}
		return l;
	}

	//! The table of the layer 'layerName' in the GDB at 'gdbPath' ("a00000009"), from GDB_SystemCatalog; empty if none
	QString tableOf( const QString& gdbPath, const char* layerName )
	{
		const QByteArray file = QDir::toNativeSeparators( gdbPath ).toUtf8();
		const char* const options[] = { "LIST_ALL_TABLES=YES", nullptr };
		GDALDatasetH ds = GDALOpenEx( file.constData(), GDAL_OF_VECTOR, nullptr, options, nullptr );
		if ( !ds ) return QString();
		QString table;
		if ( OGRLayerH catalog = GDALDatasetGetLayerByName( ds, "GDB_SystemCatalog" ) )
		{
			OGR_L_ResetReading( catalog );
			while ( OGRFeatureH f = OGR_L_GetNextFeature( catalog ) )
			{
				if ( QString::fromUtf8( OGR_F_GetFieldAsString( f, OGR_F_GetFieldIndex( f, "Name" ) ) ).compare( QString::fromUtf8( layerName ), Qt::CaseInsensitive ) == 0 )
					table = QDir( gdbPath ).filePath( QString::asprintf( "a%08llx", static_cast<long long>( OGR_F_GetFID( f ) ) ) ); // (its ID is the FID)
				OGR_F_Destroy( f );
			}
		}
		GDALClose( ds );
		return table;
	}

	//! A JPEG of 'image' (JPEG or PNG bytes) and its size; false when it cannot be read
	bool jpegOf( const QByteArray& image, QByteArray& jpeg, int& width, int& height )
	{
		QBuffer in;
		in.setData( image );
		in.open( QIODevice::ReadOnly );
		QImageReader reader( &in );
		const QSize size = reader.size();
		if ( image.startsWith( "\xFF\xD8\xFF" ) && size.isValid() )
		{
			jpeg   = image;
			width  = size.width();
			height = size.height();
			return width > 0 && height > 0 && width <= 65535 && height <= 65535;
		}
		QImage picture = QImage::fromData( image );
		if ( picture.isNull() ) return false;
		picture = picture.convertToFormat( QImage::Format_RGB888 );
		QBuffer out( &jpeg );
		out.open( QIODevice::WriteOnly );
		if ( !picture.save( &out, "JPG", 92 ) ) return false;
		width  = picture.width();
		height = picture.height();
		return width <= 65535 && height <= 65535;
	}

	//! The textured multipatch of 'model' for a table laid out as 'l' (its geometry's origin and scale): one part of
	//! triangles each material, clockwise, a texture's corners as Esri reads them ((0,0) its top left: v turned over)
	QByteArray texturedGeometry( const GdbWriter::Model& model, const TableLayout& l, size_t& triangles, int& pictures )
	{
		const size_t nv = model.vertices.size(), nt = model.triangles.size();
		// the materials: each picture used (white, the picture on it), and a grey one for triangles without a picture
		std::vector<int> materialOfImage( model.images.size(), -1 );
		std::vector<QByteArray> records;
		std::vector<bool> textured;
		std::vector<std::vector<size_t>> trianglesOf;
		int grey = -1;
		for ( size_t t = 0; t < nt; ++t )
		{
			const auto& tri = model.triangles[t];
			if ( tri[0] >= nv || tri[1] >= nv || tri[2] >= nv || tri[0] == tri[1] || tri[1] == tri[2] || tri[0] == tri[2] ) continue;
			const int image = t < model.texture.size() ? model.texture[t] : -1;
			int m = -1;
			if ( image >= 0 && static_cast<size_t>( image ) < model.images.size() )
			{
				if ( materialOfImage[static_cast<size_t>( image )] == -1 )
				{
					QByteArray jpeg;
					int        w = 0, h = 0;
					if ( jpegOf( model.images[static_cast<size_t>( image )], jpeg, w, h ) )
					{
						QByteArray r;
						r.append( "\x01\xFF\xFF\xFF", 4 ); // the colour: white (the picture as it is)
						r.append( "\x02\x03", 2 );         // the texture: 3 bytes a pixel
						putLE<quint16>( r, static_cast<quint16>( w ) );
						putLE<quint16>( r, static_cast<quint16>( h ) );
						putLE<quint32>( r, static_cast<quint32>( jpeg.size() ) );
						putLE<quint32>( r, 3 ); // (JPEG)
						r.append( jpeg );
						r.append( "\x04\x01", 2 );
						materialOfImage[static_cast<size_t>( image )] = static_cast<int>( records.size() );
						records.push_back( r );
						textured.push_back( true );
						trianglesOf.emplace_back();
					}
					else
						materialOfImage[static_cast<size_t>( image )] = -2; // (unreadable: grey)
				}
				m = materialOfImage[static_cast<size_t>( image )];
			}
			if ( m < 0 )
			{
				if ( grey < 0 )
				{
					grey = static_cast<int>( records.size() );
					records.push_back( QByteArray( "\x01\xB4\xB4\xB4\x04\x01", 6 ) );
					textured.push_back( false );
					trianglesOf.emplace_back();
				}
				m = grey;
			}
			trianglesOf[static_cast<size_t>( m )].push_back( t );
		}
		// the parts (the materials that have triangles), their points clockwise (Esri's front side)
		struct Part
		{
			int    material;
			size_t first, count; // its points
			bool   textured;
		};
		std::vector<Part> parts;
		std::vector<std::array<double, 3>> points;
		std::vector<std::array<float, 2>>  uv;
		triangles = 0;
		pictures  = 0;
		for ( size_t m = 0; m < trianglesOf.size(); ++m )
		{
			if ( trianglesOf[m].empty() ) continue;
			parts.push_back( { static_cast<int>( m ), points.size(), 3 * trianglesOf[m].size(), textured[m] } );
			if ( textured[m] ) ++pictures;
			for ( size_t t : trianglesOf[m] )
				for ( int k : { 0, 2, 1 } )
				{
					points.push_back( model.vertices[model.triangles[t][static_cast<size_t>( k )]] );
					if ( textured[m] )
					{
						const auto& c = model.uv[3 * t + static_cast<size_t>( k )];
						uv.push_back( { c[0], 1.0f - c[1] } );
					}
				}
			triangles += trianglesOf[m].size();
		}
		if ( parts.empty() ) return QByteArray();
		// the materials actually used, numbered in the parts' order
		std::vector<int> number( records.size(), -1 );
		std::vector<QByteArray> used;
		for ( Part& p : parts )
		{
			number[static_cast<size_t>( p.material )] = static_cast<int>( used.size() );
			used.push_back( records[static_cast<size_t>( p.material )] );
			p.material = number[static_cast<size_t>( p.material )];
		}

		double lo[3], hi[3];
		for ( int k = 0; k < 3; ++k ) { lo[k] = std::numeric_limits<double>::max(); hi[k] = -lo[k]; }
		for ( const auto& p : points )
			for ( int k = 0; k < 3; ++k ) { lo[k] = std::min( lo[k], p[k] ); hi[k] = std::max( hi[k], p[k] ); }
		const quint64 np = points.size(), nparts = parts.size(), ntex = uv.size();
		quint64 materialBytes = 0;
		for ( const QByteArray& r : used ) materialBytes += static_cast<quint64>( r.size() );
		// the size of the same geometry as an (uncompressed) extended shape buffer, which the table also holds
		const quint64 shapeBuffer = 4 + 32 + 4 + 4 + 8 * nparts + 16 * np + 16 + 8 * np + 4 * ( 2 + nparts ) + 8 * ntex + 4 * ( 7 + used.size() ) + materialBytes;

		QByteArray b;
		b.reserve( static_cast<int>( std::min<quint64>( 1u << 30, 12 * np + 8 * ntex + materialBytes + 4096 ) ) );
		putVarUInt( b, 0x80000000u | 0x04000000u | 0x01000000u | 54u ); // a general multipatch: Z, texture coordinates, materials
		putVarUInt( b, np );
		putVarUInt( b, shapeBuffer );
		putVarUInt( b, nparts );
		putVarUInt( b, static_cast<quint64>( ( lo[0] - l.xo ) * l.xys + 0.5 ) );
		putVarUInt( b, static_cast<quint64>( ( lo[1] - l.yo ) * l.xys + 0.5 ) );
		putVarUInt( b, static_cast<quint64>( ( hi[0] - lo[0] ) * l.xys + 0.5 ) );
		putVarUInt( b, static_cast<quint64>( ( hi[1] - lo[1] ) * l.xys + 0.5 ) );
		for ( size_t p = 0; p + 1 < parts.size(); ++p ) putVarUInt( b, parts[p].count );
		for ( const Part& p : parts ) putVarUInt( b, 6u | ( static_cast<quint64>( p.material ) << 16 ) ); // triangles, its material
		qint64 lastX = 0, lastY = 0, lastZ = 0;
		for ( const auto& p : points )
		{
			const qint64 x = static_cast<qint64>( std::round( ( p[0] - l.xo ) * l.xys ) );
			const qint64 y = static_cast<qint64>( std::round( ( p[1] - l.yo ) * l.xys ) );
			putVarInt( b, x - lastX );
			putVarInt( b, y - lastY );
			lastX = x;
			lastY = y;
		}
		for ( const auto& p : points )
		{
			const qint64 z = static_cast<qint64>( std::round( ( p[2] - l.zo ) * l.zs ) );
			putVarInt( b, z - lastZ );
			lastZ = z;
		}
		// the texture coordinates: their count, 2 a corner, each part's count (0 without a picture) but the last
		putVarUInt( b, ntex );
		putVarUInt( b, 2 );
		for ( size_t p = 0; p + 1 < parts.size(); ++p ) putVarUInt( b, parts[p].textured ? parts[p].count : 0 );
		for ( const auto& c : uv )
		{
			putLE<float>( b, c[0] );
			putLE<float>( b, c[1] );
		}
		// the materials: their count, 3, 0, each one's length, then each
		putVarUInt( b, used.size() );
		putVarUInt( b, 3 );
		putVarUInt( b, 0 );
		for ( const QByteArray& r : used ) putVarUInt( b, static_cast<quint64>( r.size() ) );
		for ( const QByteArray& r : used ) b.append( r );
		return b;
	}

	//! The geometry of the first row of the layer 'layerName' replaced by 'geometry' (a File Geodatabase geometry blob):
	//! the row written again at the end of its table, the index pointed at it, the header's largest row and size updated
	bool replaceGeometry( const QString& gdbPath, const char* layerName, const QByteArray& geometry, QString& error )
	{
		const QString base = tableOf( gdbPath, layerName );
		QFile tableFile( base + ".gdbtable" ), indexFile( base + ".gdbtablx" );
		if ( base.isEmpty() || !tableFile.open( QIODevice::ReadOnly ) || !indexFile.open( QIODevice::ReadOnly ) )
		{
			error = QStringLiteral( "the layer's table was not found in the GDB" );
			return false;
		}
		QByteArray t = tableFile.readAll(), x = indexFile.readAll();
		tableFile.close();
		indexFile.close();
		const TableLayout l = layoutOf( t );
		const int offsetSize = getLE<qint32>( x, 12 );
		if ( !l.ok || !l.geometryFirst || getLE<qint32>( t, 0 ) != 3 || offsetSize < 4 || offsetSize > 6 || x.size() < 16 + offsetSize )
		{
			error = QStringLiteral( "the layer's table is not laid out as expected" );
			return false;
		}
		qint64 rowAt = 0;
		for ( int k = 0; k < offsetSize; ++k ) rowAt |= static_cast<qint64>( static_cast<quint8>( x[16 + k] ) ) << ( 8 * k );
		const qint64 rowLength = getLE<qint32>( t, rowAt );
		const int    bitmap    = l.nullable > 0 ? ( l.nullable + 7 ) / 8 : 0;
		qint64       i         = rowAt + 4 + bitmap;
		quint64      oldLength = 0;
		if ( rowAt <= 0 || rowAt + 4 + rowLength > t.size() || !getVarUInt( t, i, oldLength ) || i + static_cast<qint64>( oldLength ) > rowAt + 4 + rowLength )
		{
			error = QStringLiteral( "the layer's row could not be read" );
			return false;
		}
		const qint64 afterGeometry = i + static_cast<qint64>( oldLength );
		QByteArray row = t.mid( static_cast<int>( rowAt + 4 ), bitmap );
		putVarUInt( row, static_cast<quint64>( geometry.size() ) );
		row.append( geometry );
		row.append( t.mid( static_cast<int>( afterGeometry ), static_cast<int>( rowAt + 4 + rowLength - afterGeometry ) ) );
		const qint64 newAt = t.size();
		putLE<qint32>( t, static_cast<qint32>( row.size() ) );
		t.append( row );
		for ( int k = 0; k < offsetSize; ++k ) x[16 + k] = static_cast<char>( ( newAt >> ( 8 * k ) ) & 0xFF );
		const quint32 largest = std::max( getLE<quint32>( t, 8 ), static_cast<quint32>( row.size() ) );
		std::memcpy( t.data() + 8, &largest, 4 );
		const qint64 size = t.size();
		std::memcpy( t.data() + 24, &size, 8 );
		if ( !tableFile.open( QIODevice::WriteOnly | QIODevice::Truncate ) || tableFile.write( t ) != t.size() || !indexFile.open( QIODevice::WriteOnly | QIODevice::Truncate )
		     || indexFile.write( x ) != x.size() )
		{
			error = QStringLiteral( "the layer's table could not be written" );
			return false;
		}
		return true;
	}

	//! The layer 'layerName' (made anew) with 'model' and its texture, in the GDB at 'path' (closed); 'layers' gets it.
	//! False with 'error' (the GDB keeps its other layers)
	bool writeTexturedLayer( const QString& path, const GdbWriter::Model& model, const char* layerName, int epsg, const QString& srsWkt,
	                         QStringList& layers, QString& error )
	{
		// the stand-in: two triangles over the model's box (the layer's extent), with the model's name
		double lo[3], hi[3];
		for ( int k = 0; k < 3; ++k ) { lo[k] = std::numeric_limits<double>::max(); hi[k] = -lo[k]; }
		for ( const auto& p : model.vertices )
			for ( int k = 0; k < 3; ++k ) { lo[k] = std::min( lo[k], p[k] ); hi[k] = std::max( hi[k], p[k] ); }
		GDALDatasetH ds = openGdb( path, error );
		if ( !ds ) return false;
		QStringList ignored;
		OGRSpatialReferenceH srs = srsFor( epsg, srsWkt, QString(), ignored );
		OGRLayerH layer = newLayer( ds, layerName, srs, true );
		bool ok = layer != nullptr;
		if ( ok )
		{
			addField( layer, "NAME", OFTString );
			addField( layer, "TRIANGLES", OFTInteger );
			OGRGeometryH tin = OGR_G_CreateGeometry( wkbTINZ );
			const double corners[4][3] = { { lo[0], lo[1], lo[2] }, { hi[0], lo[1], hi[2] }, { hi[0], hi[1], lo[2] }, { lo[0], hi[1], hi[2] } };
			for ( const auto& tri : { std::array<int, 3>{ 0, 2, 1 }, std::array<int, 3>{ 0, 3, 2 } } )
			{
				OGRGeometryH ring = OGR_G_CreateGeometry( wkbLinearRing );
				for ( int k : { tri[0], tri[1], tri[2], tri[0] } ) OGR_G_AddPoint( ring, corners[k][0], corners[k][1], corners[k][2] );
				OGRGeometryH triangle = OGR_G_CreateGeometry( wkbTriangleZ );
				OGR_G_AddGeometryDirectly( triangle, ring );
				OGR_G_AddGeometryDirectly( tin, triangle );
			}
			OGRFeatureH feature = OGR_F_Create( OGR_L_GetLayerDefn( layer ) );
			const QByteArray name = model.name.toUtf8();
			OGR_F_SetFieldString( feature, OGR_F_GetFieldIndex( feature, "NAME" ), name.constData() );
			OGR_F_SetFieldInteger( feature, OGR_F_GetFieldIndex( feature, "TRIANGLES" ), static_cast<int>( model.triangles.size() ) );
			OGR_F_SetGeometryDirectly( feature, tin );
			ok = OGR_L_CreateFeature( layer, feature ) == OGRERR_NONE;
			OGR_F_Destroy( feature );
		}
		if ( !ok ) error = QStringLiteral( "the layer %1 could not be made: %2" ).arg( QString::fromUtf8( layerName ), lastGdalError() );
		GDALClose( ds );
		if ( srs ) OSRDestroySpatialReference( srs );
		if ( !ok ) return false;

		// the textured geometry in its place
		const QString base = tableOf( path, layerName );
		QFile tableFile( base + ".gdbtable" );
		if ( base.isEmpty() || !tableFile.open( QIODevice::ReadOnly ) )
		{
			error = QStringLiteral( "the layer's table was not found in the GDB" );
			return false;
		}
		const TableLayout l = layoutOf( tableFile.readAll() );
		tableFile.close();
		size_t triangles = 0;
		int    pictures  = 0;
		const QByteArray geometry = l.ok ? texturedGeometry( model, l, triangles, pictures ) : QByteArray();
		if ( geometry.isEmpty() )
		{
			error = QStringLiteral( "the textured model could not be made" );
			return false;
		}
		if ( !replaceGeometry( path, layerName, geometry, error ) ) return false;
		layers << QStringLiteral( "%1 (the model with its texture inside the GDB - %2 triangles, %3 picture%4)" )
		              .arg( QString::fromUtf8( layerName ), QLocale( QLocale::English ).toString( static_cast<qulonglong>( triangles ) ) )
		              .arg( pictures )
		              .arg( pictures == 1 ? "" : "s" );
		return true;
	}
}

bool GdbWriter::WriteModel( const QString& path, const Model& model, const char* layerName, int epsg, const QString& srsWkt, QStringList& layers,
                            QStringList& notes, QString& error )
{
	if ( !load() )
	{
		error = s_why;
		return false;
	}
	if ( model.triangles.empty() )
	{
		error = QStringLiteral( "The model has no triangles to put in the GDB." );
		return false;
	}
	CPLErrorReset();
	GDALDatasetH ds = openGdb( path, error );
	if ( !ds ) return false;
	OGRSpatialReferenceH srs = srsFor( epsg, srsWkt, QStringLiteral( "save the model as gdb, EPSG 32649" ), notes );
	bool ok = true;
	OGRLayerH layer = newLayer( ds, layerName, srs, true );
	if ( !layer )
	{
		error = QStringLiteral( "Could not make the layer %1 in the GDB: %2" ).arg( QString::fromUtf8( layerName ), lastGdalError() );
		ok = false;
	}
	else
	{
		addField( layer, "NAME", OFTString );
		addField( layer, "TRIANGLES", OFTInteger );
		// the whole model one feature: a TIN, which the multipatch keeps as triangles (as rings - the buildings' blocks -
		// a reader sorting rings into outlines and holes merged overlapping triangles: 29,295 of 49,999 read back)
		OGRGeometryH multi = OGR_G_CreateGeometry( wkbTINZ );
		size_t parts = 0;
		const size_t n = model.vertices.size();
		for ( const auto& t : model.triangles )
		{
			if ( t[0] >= n || t[1] >= n || t[2] >= n || t[0] == t[1] || t[1] == t[2] || t[0] == t[2] ) continue;
			// clockwise: Esri's front side of a multipatch triangle. The model's own are counter-clockwise from outside
			// (OpenGL's, glTF's): kept so, ArcGIS Pro lit every face from behind and the Yayasan Sarawak model was black
			OGRGeometryH ring = OGR_G_CreateGeometry( wkbLinearRing );
			for ( unsigned k : { t[0], t[2], t[1], t[0] } )
			{
				const auto& p = model.vertices[k];
				OGR_G_AddPoint( ring, p[0], p[1], p[2] );
			}
			OGRGeometryH triangle = OGR_G_CreateGeometry( wkbTriangleZ );
			OGR_G_AddGeometryDirectly( triangle, ring );
			if ( OGR_G_AddGeometryDirectly( multi, triangle ) == OGRERR_NONE ) ++parts;
		}
		OGRFeatureH feature = OGR_F_Create( OGR_L_GetLayerDefn( layer ) );
		const QByteArray name = model.name.toUtf8();
		OGR_F_SetFieldString( feature, OGR_F_GetFieldIndex( feature, "NAME" ), name.constData() );
		OGR_F_SetFieldInteger( feature, OGR_F_GetFieldIndex( feature, "TRIANGLES" ), static_cast<int>( parts ) );
		OGR_F_SetGeometryDirectly( feature, multi );
		if ( parts == 0 || OGR_L_CreateFeature( layer, feature ) != OGRERR_NONE )
		{
			error = QStringLiteral( "Could not write the model into the GDB: %1" ).arg( parts ? lastGdalError() : QStringLiteral( "no whole triangle in it" ) );
			ok = false;
		}
		OGR_F_Destroy( feature );
		if ( ok )
			layers << QStringLiteral( "%1 (the model in 3D - multipatch, %2 triangles, grey)" )
			              .arg( QString::fromUtf8( layerName ), QLocale( QLocale::English ).toString( static_cast<qulonglong>( parts ) ) );
	}
	GDALClose( ds );
	if ( srs ) OSRDestroySpatialReference( srs );
	// ... and the model with its texture, in a layer of its own beside it ("Model_3D_textured"): the GDB alone carries
	// it, nothing to run in ArcGIS Pro first ("make like this for GDB format ... it can saved the texture", 29 Oct 2026)
	if ( ok && !model.images.empty() && model.uv.size() == 3 * model.triangles.size() && model.texture.size() == model.triangles.size() )
	{
		QString texturedError;
		const QByteArray texturedName = QByteArray( layerName ) + "_textured";
		if ( !writeTexturedLayer( path, model, texturedName.constData(), epsg, srsWkt, layers, texturedError ) )
			notes << QStringLiteral( "the textured layer was not written (%1)" ).arg( texturedError );
	}
	if ( ok ) fillExtents( path );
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
	//! the system is not known - 'error' says why, or stays empty when no system was given at all. 'systemName': its name;
	//! 'metresPerUnit' (if given): a projected system's unit in metres, 0 for longitude / latitude
	OGRCoordinateTransformationH toLonLatFrom( int epsg, const QString& srsWkt, QString& systemName, QString& error, double* metresPerUnit = nullptr )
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
		if ( metresPerUnit ) *metresPerUnit = OSRIsProjected( from ) ? OSRGetLinearUnits( from, nullptr ) : 0.0;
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

bool LonLat::Transform( double* x, double* y, size_t count, size_t stride, int epsg, const QString& srsWkt, QString& systemName, QString& error,
                        const std::function<bool( double )>& progress, bool& stopped )
{
	stopped = false;
	if ( !load() )
	{
		error = s_why;
		error.replace( QStringLiteral( "Saving a GDB (Esri File Geodatabase)" ), QStringLiteral( "Placing it in longitude / latitude" ) );
		return false;
	}
	CPLErrorReset();
	OGRCoordinateTransformationH toLonLat = toLonLatFrom( epsg, srsWkt, systemName, error );
	if ( !toLonLat ) return false;

	// GDAL turns each point on its own, so parts of the list get the values one call over all of it gets, and one point
	// that fails anywhere makes it false, as in one call. A transformation is not to be shared between threads: each
	// helper thread makes its own from the same system, this thread uses the one above (14 Nov 2026, "can you improve
	// performance on leica": the 14.5 M points of DUN Kuching took about 3 s on one core, the window silent meanwhile)
	struct Owned
	{
		OGRCoordinateTransformationH ct = nullptr;
		~Owned()
		{
			if ( ct ) OCTDestroyCoordinateTransformation( ct );
		}
	};
	Owned               mainOne{ toLonLat };
	const size_t        part  = 65536;
	const size_t        parts = ( count + part - 1 ) / part;
	std::atomic<size_t> next{ 0 }, done{ 0 };
	std::atomic<bool>   failed{ false }, stop{ false };
	// part k (OCTTransform takes x and y as two plain lists: copied out and back when they are not)
	auto turn = [&]( OGRCoordinateTransformationH ct, std::vector<double>& xs, std::vector<double>& ys, size_t k )
	{
		const size_t a = k * part, m = std::min( part, count - a );
		bool ok;
		if ( stride == 1 ) ok = OCTTransform( ct, static_cast<int>( m ), x + a, y + a, nullptr ) != 0;
		else
		{
			xs.resize( m );
			ys.resize( m );
			for ( size_t j = 0; j < m; ++j )
			{
				xs[j] = x[( a + j ) * stride];
				ys[j] = y[( a + j ) * stride];
			}
			ok = OCTTransform( ct, static_cast<int>( m ), xs.data(), ys.data(), nullptr ) != 0;
			for ( size_t j = 0; j < m; ++j )
			{
				x[( a + j ) * stride] = xs[j];
				y[( a + j ) * stride] = ys[j];
			}
		}
		if ( !ok ) failed = true;
		done += m;
	};
	const unsigned cores   = std::max( 1u, std::min( 16u, std::thread::hardware_concurrency() ) );
	const size_t   helpers = parts > 1 ? std::min<size_t>( cores - 1, parts - 1 ) : 0;
	std::vector<std::exception_ptr> thrown( helpers );
	std::vector<std::thread>        threads;
	auto joinAll = [&]()
	{
		for ( std::thread& th : threads ) th.join();
		threads.clear();
	};
	for ( size_t t = 0; t < helpers; ++t )
	{
		try
		{
			threads.emplace_back( [&, t]()
			{
				try
				{
					CPLErrorReset();
					QString name, why;
					Owned   mine{ toLonLatFrom( epsg, srsWkt, name, why ) };
					if ( !mine.ct ) return; // (the other threads do its share)
					std::vector<double> xs, ys;
					for ( size_t k = 0; !failed && !stop && ( k = next++ ) < parts; ) turn( mine.ct, xs, ys, k );
				}
				catch ( ... )
				{
					thrown[t] = std::current_exception();
					stop      = true;
				}
			} );
		}
		catch ( ... ) // (no thread to be had: the others do the parts)
		{
			break;
		}
	}
	bool cancelled = false;
	try
	{
		std::vector<double> xs, ys;
		for ( size_t k = 0; !failed && !stop && ( k = next++ ) < parts; )
		{
			turn( toLonLat, xs, ys, k );
			if ( progress && !progress( static_cast<double>( done ) / static_cast<double>( count ) ) )
			{
				cancelled = true;
				stop      = true;
			}
		}
	}
	catch ( ... )
	{
		stop = true;
		joinAll();
		throw;
	}
	joinAll();
	for ( const std::exception_ptr& e : thrown )
		if ( e ) std::rethrow_exception( e );
	if ( cancelled )
	{
		stopped = true;
		return false;
	}
	if ( failed ) error = QStringLiteral( "Some points could not be turned into longitude / latitude from %1 - is that the scan's coordinate system?" ).arg( systemName );
	return !failed;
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
			                        "system, for example \"save as kmz, epsg 32649\" (WGS 84 / UTM 49N, Sarawak), \"epsg 3375\" (GDM2000 / Peninsula RSO) or "
			                        "\"epsg 3376\" (GDM2000 / East Malaysia BRSO)." );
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

bool KmzWriter::WriteModel( const QString& path, const QString& title, const GdbWriter::Model& model, int epsg, const QString& srsWkt,
                            QStringList& notes, QString& error, const Placement* placement )
{
	if ( !load() )
	{
		error = s_why;
		error.replace( QStringLiteral( "Saving a GDB (Esri File Geodatabase)" ), QStringLiteral( "Saving a KMZ (Google Earth)" ) );
		return false;
	}
	if ( model.triangles.empty() || model.vertices.empty() )
	{
		error = QStringLiteral( "The model has no triangles to put in the KMZ." );
		return false;
	}
	CPLErrorReset();
	// ---- where on Earth: the model's middle, at its lowest corner (that corner stands on Google Earth's ground) ----
	double lo[3], hi[3];
	for ( int k = 0; k < 3; ++k ) { lo[k] = std::numeric_limits<double>::max(); hi[k] = -lo[k]; }
	for ( const auto& p : model.vertices )
		for ( int k = 0; k < 3; ++k ) { lo[k] = std::min( lo[k], p[k] ); hi[k] = std::max( hi[k], p[k] ); }
	const double cx = 0.5 * ( lo[0] + hi[0] ), cy = 0.5 * ( lo[1] + hi[1] ), z0 = lo[2];
	QString systemName;
	double metresPerUnit = 0.0;
	OGRCoordinateTransformationH toLonLat = toLonLatFrom( epsg, srsWkt, systemName, error, &metresPerUnit );
	if ( !toLonLat )
	{
		if ( error.isEmpty() )
			error = QStringLiteral( "The scan does not say where on Earth it is, so Google Earth could not place the model. Ask again with its coordinate "
			                        "system, for example \"save the model as kmz, epsg 32649\" (WGS 84 / UTM 49N, Sarawak), \"epsg 3375\" (GDM2000 / Peninsula "
			                        "RSO) or \"epsg 3376\" (GDM2000 / East Malaysia BRSO)." );
		return false;
	}
	if ( !( metresPerUnit > 0.0 ) )
	{
		OCTDestroyCoordinateTransformation( toLonLat );
		error = QStringLiteral( "%1 is in degrees: a 3D model is placed from a coordinate system in metres or feet (UTM, for one)." ).arg( systemName );
		return false;
	}
	// the middle and a point 100 m up the grid from it: where the grid's north points, from true north (east of a zone's
	// middle meridian it turns east)
	double lon[2] = { cx, cx }, lat[2] = { cy, cy + 100.0 / metresPerUnit };
	const bool placed = OCTTransform( toLonLat, 2, lon, lat, nullptr ) != 0;
	OCTDestroyCoordinateTransformation( toLonLat );
	if ( !placed )
	{
		error = QStringLiteral( "The model's place could not be turned into longitude / latitude from %1 - is that the scan's coordinate system?" ).arg( systemName );
		return false;
	}
	const double pi = 3.14159265358979323846;
	double heading = std::atan2( ( lon[1] - lon[0] ) * std::cos( lat[0] * pi / 180.0 ), lat[1] - lat[0] ) * 180.0 / pi;
	// moved, turned or resized by hand (the preview tab): its place, its turn on top, its scale (x east, y north, z up)
	double scale[3] = { 1.0, 1.0, 1.0 };
	if ( placement )
	{
		lon[0]   = placement->lon;
		lat[0]   = placement->lat;
		heading += placement->turn;
		scale[0] = placement->sx;
		scale[1] = placement->sz;
		scale[2] = placement->sy;
	}
	heading = std::fmod( heading, 360.0 );
	if ( heading < 0.0 ) heading += 360.0;

	// ---- the model in COLLADA 1.4.1: x east, y north (the grid's), z up, in the file's units, from that corner ----
	const size_t nv = model.vertices.size(), nt = model.triangles.size();
	const bool textured = !model.images.empty() && model.uv.size() == 3 * nt && model.texture.size() == nt;
	std::vector<char> imageUsed( model.images.size(), 0 );
	bool plainUsed = !textured;
	if ( textured )
		for ( int image : model.texture )
		{
			if ( image >= 0 && static_cast<size_t>( image ) < model.images.size() ) imageUsed[static_cast<size_t>( image )] = 1;
			else plainUsed = true;
		}
	auto fileOf = [&]( size_t i )
	{
		const QString type = i < model.imageTypes.size() && !model.imageTypes[i].isEmpty() ? model.imageTypes[i] : QStringLiteral( "jpg" );
		return QStringLiteral( "texture%1.%2" ).arg( i + 1 ).arg( type );
	};
	QByteArray dae;
	dae.reserve( static_cast<int>( std::min<size_t>( 1u << 30, nv * 36 + nt * ( textured ? 64 : 24 ) + 4096 ) ) );
	auto num = [&]( double v, int decimals ) { dae.append( QByteArray::number( v, 'f', decimals ) ); };
	const QByteArray now = QDateTime::currentDateTimeUtc().toString( Qt::ISODate ).toUtf8();
	const QByteArray name = xmlText( title.isEmpty() ? QStringLiteral( "model" ) : title ).toUtf8();
	dae.append( "<?xml version=\"1.0\" encoding=\"utf-8\"?>\n<COLLADA xmlns=\"http://www.collada.org/2005/11/COLLADASchema\" version=\"1.4.1\">\n"
	            "<asset><contributor><authoring_tool>Leica Cloud Mapper</authoring_tool></contributor><created>" + now + "</created><modified>" + now +
	            "</modified><unit meter=\"" );
	num( metresPerUnit, 7 );
	dae.append( "\" name=\"" + QByteArray( std::fabs( metresPerUnit - 1.0 ) < 1e-9 ? "meter" : "unit" ) + "\"/><up_axis>Z_UP</up_axis></asset>\n" );
	// a lambert material each texture (and a grey one), shown from both sides in Google Earth
	static const QByteArray twoSided = "<extra><technique profile=\"GOOGLEEARTH\"><double_sided>1</double_sided></technique></extra>";
	dae.append( "<library_images>" );
	for ( size_t i = 0; i < imageUsed.size(); ++i )
		if ( imageUsed[i] ) dae.append( "<image id=\"image" + QByteArray::number( qulonglong( i ) ) + "\"><init_from>" + fileOf( i ).toUtf8() + "</init_from></image>" );
	dae.append( "</library_images>\n<library_effects>" );
	for ( size_t i = 0; i < imageUsed.size(); ++i )
	{
		if ( !imageUsed[i] ) continue;
		const QByteArray n = QByteArray::number( qulonglong( i ) );
		dae.append( "<effect id=\"effect" + n + "\"><profile_COMMON><newparam sid=\"surface" + n + "\"><surface type=\"2D\"><init_from>image" + n +
		            "</init_from></surface></newparam><newparam sid=\"sampler" + n + "\"><sampler2D><source>surface" + n +
		            "</source></sampler2D></newparam><technique sid=\"common\"><lambert><diffuse><texture texture=\"sampler" + n +
		            "\" texcoord=\"UVSET0\"/></diffuse></lambert></technique>" + twoSided + "</profile_COMMON></effect>" );
	}
	if ( plainUsed )
		dae.append( "<effect id=\"effectPlain\"><profile_COMMON><technique sid=\"common\"><lambert><diffuse><color>0.8 0.8 0.8 1</color></diffuse></lambert>"
		            "</technique>" + twoSided + "</profile_COMMON></effect>" );
	dae.append( "</library_effects>\n<library_materials>" );
	for ( size_t i = 0; i < imageUsed.size(); ++i )
		if ( imageUsed[i] )
			dae.append( "<material id=\"material" + QByteArray::number( qulonglong( i ) ) + "\"><instance_effect url=\"#effect" + QByteArray::number( qulonglong( i ) ) +
			            "\"/></material>" );
	if ( plainUsed ) dae.append( "<material id=\"materialPlain\"><instance_effect url=\"#effectPlain\"/></material>" );
	dae.append( "</library_materials>\n<library_geometries><geometry id=\"model\" name=\"" + name + "\"><mesh>\n<source id=\"model-positions\"><float_array id=\"model-positions-array\" count=\"" +
	            QByteArray::number( qulonglong( 3 * nv ) ) + "\">" );
	for ( const auto& p : model.vertices )
	{
		num( p[0] - cx, 3 ); dae.append( ' ' );
		num( p[1] - cy, 3 ); dae.append( ' ' );
		num( p[2] - z0, 3 ); dae.append( ' ' );
	}
	dae.append( "</float_array><technique_common><accessor source=\"#model-positions-array\" count=\"" + QByteArray::number( qulonglong( nv ) ) +
	            "\" stride=\"3\"><param name=\"X\" type=\"float\"/><param name=\"Y\" type=\"float\"/><param name=\"Z\" type=\"float\"/></accessor></technique_common></source>\n" );
	if ( textured )
	{
		dae.append( "<source id=\"model-uv\"><float_array id=\"model-uv-array\" count=\"" + QByteArray::number( qulonglong( 2 * model.uv.size() ) ) + "\">" );
		for ( const auto& uv : model.uv )
		{
			num( uv[0], 5 ); dae.append( ' ' );
			num( uv[1], 5 ); dae.append( ' ' );
		}
		dae.append( "</float_array><technique_common><accessor source=\"#model-uv-array\" count=\"" + QByteArray::number( qulonglong( model.uv.size() ) ) +
		            "\" stride=\"2\"><param name=\"S\" type=\"float\"/><param name=\"T\" type=\"float\"/></accessor></technique_common></source>\n" );
	}
	dae.append( "<vertices id=\"model-vertices\"><input semantic=\"POSITION\" source=\"#model-positions\"/></vertices>\n" );
	size_t written = 0;
	// the triangles, a list each material: a texture's with its corners' places on it
	auto triangles = [&]( int image )
	{
		std::vector<size_t> list;
		for ( size_t t = 0; t < nt; ++t )
		{
			const auto& tri = model.triangles[t];
			if ( tri[0] >= nv || tri[1] >= nv || tri[2] >= nv ) continue;
			const int own = textured ? model.texture[t] : -1;
			const bool plain = own < 0 || static_cast<size_t>( own ) >= model.images.size();
			if ( image < 0 ? plain : own == image ) list.push_back( t );
		}
		if ( list.empty() ) return;
		const bool withUv = image >= 0;
		dae.append( "<triangles material=\"" + ( withUv ? "material" + QByteArray::number( image ) : QByteArray( "materialPlain" ) ) + "\" count=\"" +
		            QByteArray::number( qulonglong( list.size() ) ) + "\"><input semantic=\"VERTEX\" source=\"#model-vertices\" offset=\"0\"/>" );
		if ( withUv ) dae.append( "<input semantic=\"TEXCOORD\" source=\"#model-uv\" offset=\"1\" set=\"0\"/>" );
		dae.append( "<p>" );
		for ( size_t t : list )
			for ( int k = 0; k < 3; ++k )
			{
				dae.append( QByteArray::number( model.triangles[t][static_cast<size_t>( k )] ) );
				dae.append( ' ' );
				if ( withUv )
				{
					dae.append( QByteArray::number( qulonglong( 3 * t + static_cast<size_t>( k ) ) ) );
					dae.append( ' ' );
				}
			}
		dae.append( "</p></triangles>\n" );
		written += list.size();
	};
	for ( size_t i = 0; i < imageUsed.size(); ++i )
		if ( imageUsed[i] ) triangles( static_cast<int>( i ) );
	if ( plainUsed ) triangles( -1 );
	dae.append( "</mesh></geometry></library_geometries>\n<library_visual_scenes><visual_scene id=\"scene\"><node id=\"node\" name=\"" + name +
	            "\"><instance_geometry url=\"#model\"><bind_material><technique_common>" );
	for ( size_t i = 0; i < imageUsed.size(); ++i )
		if ( imageUsed[i] )
			dae.append( "<instance_material symbol=\"material" + QByteArray::number( qulonglong( i ) ) + "\" target=\"#material" + QByteArray::number( qulonglong( i ) ) +
			            "\"><bind_vertex_input semantic=\"UVSET0\" input_semantic=\"TEXCOORD\" input_set=\"0\"/></instance_material>" );
	if ( plainUsed ) dae.append( "<instance_material symbol=\"materialPlain\" target=\"#materialPlain\"/>" );
	dae.append( "</technique_common></bind_material></instance_geometry></node></visual_scene></library_visual_scenes>\n"
	            "<scene><instance_visual_scene url=\"#scene\"/></scene>\n</COLLADA>\n" );
	if ( written == 0 )
	{
		error = QStringLiteral( "The model has no whole triangle to put in the KMZ." );
		return false;
	}

	// ---- the KML: the model standing on the ground there, a view of it, and its footprint ----
	const double extent = std::max( { hi[0] - lo[0], hi[1] - lo[1], hi[2] - lo[2] } ) * metresPerUnit * std::max( { scale[0], scale[1], scale[2] } );
	auto deg = []( double v ) { return QString::number( v, 'f', 8 ); };
	const QString lookAt = QStringLiteral( "<LookAt><longitude>%1</longitude><latitude>%2</latitude><altitude>0</altitude><heading>0</heading><tilt>60</tilt>"
	                                       "<range>%3</range><altitudeMode>relativeToGround</altitudeMode></LookAt>" )
	                           .arg( deg( lon[0] ), deg( lat[0] ), QString::number( std::max( 60.0, 2.5 * extent ), 'f', 0 ) );
	// the footprint: the model's box on the ground, turned as the model is (its heading, clockwise from north). A KMZ with
	// a model only has no extent in ArcGIS Pro (a point): its Zoom To Layer found nowhere to go - the footprint gives it
	// one. Drawn invisible (no line, no fill)
	QStringList corners;
	{
		const double h = heading * pi / 180.0, toRad = pi / 180.0;
		const double perLat = 110574.0, perLon = 111320.0 * std::cos( lat[0] * toRad );
		const double xs[] = { lo[0], hi[0], hi[0], lo[0], lo[0] }, ys[] = { lo[1], lo[1], hi[1], hi[1], lo[1] };
		for ( int k = 0; k < 5; ++k )
		{
			const double e = ( xs[k] - cx ) * metresPerUnit * scale[0], n = ( ys[k] - cy ) * metresPerUnit * scale[1];
			const double east = e * std::cos( h ) + n * std::sin( h ), north = -e * std::sin( h ) + n * std::cos( h );
			corners << QStringLiteral( "%1,%2,0" ).arg( deg( lon[0] + east / perLon ), deg( lat[0] + north / perLat ) );
		}
	}
	// the textures beside the model in the KMZ, named as in the model: Google Earth reads them from the model's folder,
	// readers that look from doc.kml find them there too (the ResourceMap says it as well)
	QString aliases;
	for ( size_t i = 0; i < imageUsed.size(); ++i )
		if ( imageUsed[i] ) aliases += QStringLiteral( "<Alias><targetHref>%1</targetHref><sourceHref>%1</sourceHref></Alias>" ).arg( fileOf( i ) );
	QString kml;
	QTextStream out( &kml );
	out << "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<kml xmlns=\"http://www.opengis.net/kml/2.2\">\n<Document>\n"
	    << "<name>" << xmlText( title ) << "</name>\n"
	    << "<description>Made by Leica Cloud Mapper from " << xmlText( systemName ) << "</description>\n"
	    << lookAt << "\n"
	    << "<Style id=\"footprint\"><LineStyle><color>00ffffff</color><width>0</width></LineStyle><PolyStyle><color>00ffffff</color><fill>0</fill>"
	    << "<outline>0</outline></PolyStyle></Style>\n"
	    << "<Placemark><name>" << xmlText( title ) << "</name>" << lookAt << "<Model><altitudeMode>relativeToGround</altitudeMode>"
	    << "<Location><longitude>" << deg( lon[0] ) << "</longitude><latitude>" << deg( lat[0] ) << "</latitude><altitude>0</altitude></Location>"
	    << "<Orientation><heading>" << QString::number( heading, 'f', 4 ) << "</heading><tilt>0</tilt><roll>0</roll></Orientation>"
	    << "<Scale><x>" << QString::number( scale[0], 'f', 6 ) << "</x><y>" << QString::number( scale[1], 'f', 6 ) << "</y><z>"
	    << QString::number( scale[2], 'f', 6 ) << "</z></Scale><Link><href>model.dae</href></Link>"
	    << ( aliases.isEmpty() ? QString() : QStringLiteral( "<ResourceMap>%1</ResourceMap>" ).arg( aliases ) ) << "</Model></Placemark>\n"
	    << "<Placemark><name>Footprint</name><description>Where the model stands (for Zoom To Layer)</description>" << lookAt
	    << "<styleUrl>#footprint</styleUrl><Polygon><tessellate>1</tessellate><altitudeMode>clampToGround</altitudeMode><outerBoundaryIs><LinearRing>"
	    << "<coordinates>" << corners.join( ' ' ) << "</coordinates></LinearRing></outerBoundaryIs></Polygon></Placemark>\n"
	    << "</Document>\n</kml>\n";
	out.flush();

	// ---- the KMZ: doc.kml first (the KML Google Earth reads), the model and its textures beside it (not in a models
	// folder: the textures are named from the model's folder, and ArcGIS Pro looked for them from doc.kml's) ----
	QFile::remove( path );
	const QByteArray zipName = QDir::fromNativeSeparators( QFileInfo( path ).absoluteFilePath() ).toUtf8();
	void* zip = CPLCreateZip( zipName.constData(), nullptr );
	if ( !zip )
	{
		error = QStringLiteral( "Could not write the KMZ %1: %2" ).arg( QDir::toNativeSeparators( path ), lastGdalError() );
		return false;
	}
	bool zipped = true;
	auto add = [&]( const QString& inside, const QByteArray& bytes )
	{
		if ( !zipped ) return;
		const QByteArray entry = inside.toUtf8();
		zipped = CPLCreateFileInZip( zip, entry.constData(), nullptr ) == CE_None
		         && ( bytes.isEmpty() || CPLWriteFileInZip( zip, bytes.constData(), static_cast<int>( bytes.size() ) ) == CE_None );
		if ( CPLCloseFileInZip( zip ) != CE_None ) zipped = false;
	};
	add( QStringLiteral( "doc.kml" ), kml.toUtf8() );
	add( QStringLiteral( "model.dae" ), dae );
	for ( size_t i = 0; i < imageUsed.size(); ++i )
		if ( imageUsed[i] ) add( fileOf( i ), model.images[i] );
	if ( CPLCloseZip( zip ) != CE_None ) zipped = false;
	if ( !zipped || !QFileInfo::exists( path ) )
	{
		QFile::remove( path );
		error = QStringLiteral( "Could not write the KMZ %1: %2" ).arg( QDir::toNativeSeparators( path ), lastGdalError() );
		return false;
	}
	const int textures = static_cast<int>( std::count( imageUsed.begin(), imageUsed.end(), 1 ) );
	notes << QStringLiteral( "the 3D model (%1 triangles, %2) standing on the ground at %3, %4" )
	             .arg( QLocale( QLocale::English ).toString( static_cast<qulonglong>( written ) ),
	                   textures > 0 ? QStringLiteral( "its texture" ) : QStringLiteral( "no texture: grey" ), deg( lat[0] ), deg( lon[0] ) );
	notes << ( placement ? QStringLiteral( "placed as set in the preview (from %1)" ).arg( systemName ) : QStringLiteral( "placed from %1" ).arg( systemName ) );
	return true;
}

bool LonLat::FromLonLat( std::vector<double>& x, std::vector<double>& y, int epsg, const QString& srsWkt, QString& error )
{
	if ( !load() )
	{
		error = s_why;
		error.replace( QStringLiteral( "Saving a GDB (Esri File Geodatabase)" ), QStringLiteral( "Placing it from longitude / latitude" ) );
		return false;
	}
	CPLErrorReset();
	OGRSpatialReferenceH to = OSRNewSpatialReference( nullptr );
	bool known = epsg > 0 && OSRImportFromEPSG( to, epsg ) == OGRERR_NONE;
	if ( !known && !srsWkt.isEmpty() )
	{
		const QByteArray wkt = srsWkt.toUtf8();
		known = OSRSetFromUserInput( to, wkt.constData() ) == OGRERR_NONE;
	}
	if ( !known )
	{
		OSRDestroySpatialReference( to );
		error = epsg > 0 ? QStringLiteral( "EPSG:%1 is not a coordinate system GDAL knows." ).arg( epsg ) : QStringLiteral( "The scan's coordinate system is not known." );
		return false;
	}
	OGRSpatialReferenceH wgs84 = OSRNewSpatialReference( nullptr );
	OSRImportFromEPSG( wgs84, 4326 );
	OSRSetAxisMappingStrategy( to, OAMS_TRADITIONAL_GIS_ORDER );
	OSRSetAxisMappingStrategy( wgs84, OAMS_TRADITIONAL_GIS_ORDER );
	OGRCoordinateTransformationH fromLonLat = OCTNewCoordinateTransformation( wgs84, to );
	OSRDestroySpatialReference( to );
	OSRDestroySpatialReference( wgs84 );
	if ( !fromLonLat )
	{
		error = QStringLiteral( "Could not turn longitude / latitude into the scan's coordinates: %1" ).arg( lastGdalError() );
		return false;
	}
	const bool ok = x.empty() || OCTTransform( fromLonLat, static_cast<int>( x.size() ), x.data(), y.data(), nullptr );
	OCTDestroyCoordinateTransformation( fromLonLat );
	if ( !ok ) error = QStringLiteral( "Some places could not be turned from longitude / latitude into the scan's coordinates." );
	return ok;
}

bool LonLat::PlaceOf( const GdbWriter::Model& model, int epsg, const QString& srsWkt, Place& place, QString& error )
{
	if ( !load() )
	{
		error = s_why;
		error.replace( QStringLiteral( "Saving a GDB (Esri File Geodatabase)" ), QStringLiteral( "Placing it in longitude / latitude" ) );
		return false;
	}
	if ( model.vertices.empty() )
	{
		error = QStringLiteral( "The model has no corners." );
		return false;
	}
	double lo[3], hi[3];
	for ( int k = 0; k < 3; ++k ) { lo[k] = std::numeric_limits<double>::max(); hi[k] = -lo[k]; }
	for ( const auto& p : model.vertices )
		for ( int k = 0; k < 3; ++k ) { lo[k] = std::min( lo[k], p[k] ); hi[k] = std::max( hi[k], p[k] ); }
	place.cx = 0.5 * ( lo[0] + hi[0] );
	place.cy = 0.5 * ( lo[1] + hi[1] );
	place.z0 = lo[2];
	CPLErrorReset();
	double metresPerUnit = 0.0;
	OGRCoordinateTransformationH toLonLat = toLonLatFrom( epsg, srsWkt, place.system, error, &metresPerUnit );
	if ( !toLonLat )
	{
		if ( error.isEmpty() ) error = QStringLiteral( "The scan does not say where on Earth it is." );
		return false;
	}
	if ( !( metresPerUnit > 0.0 ) )
	{
		OCTDestroyCoordinateTransformation( toLonLat );
		error = QStringLiteral( "%1 is in degrees: a 3D model is placed from a coordinate system in metres or feet." ).arg( place.system );
		return false;
	}
	double lon[2] = { place.cx, place.cx }, lat[2] = { place.cy, place.cy + 100.0 / metresPerUnit };
	const bool ok = OCTTransform( toLonLat, 2, lon, lat, nullptr ) != 0;
	OCTDestroyCoordinateTransformation( toLonLat );
	if ( !ok )
	{
		error = QStringLiteral( "The model's place could not be turned into longitude / latitude from %1." ).arg( place.system );
		return false;
	}
	const double pi = 3.14159265358979323846;
	place.heading = std::atan2( ( lon[1] - lon[0] ) * std::cos( lat[0] * pi / 180.0 ), lat[1] - lat[0] ) * 180.0 / pi;
	if ( place.heading < 0.0 ) place.heading += 360.0;
	place.lon           = lon[0];
	place.lat           = lat[0];
	place.metresPerUnit = metresPerUnit;
	place.east          = ( hi[0] - lo[0] ) * metresPerUnit;
	place.north         = ( hi[1] - lo[1] ) * metresPerUnit;
	place.up            = ( hi[2] - lo[2] ) * metresPerUnit;
	return true;
}

QString LonLat::EsriWkt( int epsg, QString* name )
{
	if ( epsg <= 0 || !load() ) return QString();
	OGRSpatialReferenceH srs = OSRNewSpatialReference( nullptr );
	QString wkt;
	if ( OSRImportFromEPSG( srs, epsg ) == OGRERR_NONE )
	{
		if ( name ) *name = QString::fromUtf8( OSRGetName( srs ) );
		char* text = nullptr;
		const char* const options[] = { "FORMAT=WKT1_ESRI", nullptr };
		if ( OSRExportToWktEx( srs, &text, options ) == OGRERR_NONE && text ) wkt = QString::fromUtf8( text );
		CPLFree( text );
	}
	OSRDestroySpatialReference( srs );
	return wkt;
}

bool LonLat::RasterMean( const QByteArray& raster, double& mean, QString& error )
{
	if ( !load() )
	{
		error = s_why;
		return false;
	}
	static int count = 0;
	const QByteArray name = QStringLiteral( "/vsimem/lcm_raster_%1.tif" ).arg( ++count ).toUtf8();
	VSILFILE* f = VSIFileFromMemBuffer( name.constData(), reinterpret_cast<GByte*>( const_cast<char*>( raster.constData() ) ), static_cast<vsi_l_offset>( raster.size() ), FALSE );
	if ( !f )
	{
		error = QStringLiteral( "the raster could not be read" );
		return false;
	}
	VSIFCloseL( f );
	bool ok = false;
	if ( GDALDatasetH ds = GDALOpen( name.constData(), GA_ReadOnly ) )
	{
		GDALRasterBandH band = GDALGetRasterBand( ds, 1 );
		const int w = GDALGetRasterXSize( ds ), h = GDALGetRasterYSize( ds );
		int hasNoData = 0;
		const double noData = band ? GDALGetRasterNoDataValue( band, &hasNoData ) : 0.0;
		std::vector<double> cells( static_cast<size_t>( std::max( 0, w ) ) * static_cast<size_t>( std::max( 0, h ) ) );
		if ( band && !cells.empty() && GDALRasterIO( band, GF_Read, 0, 0, w, h, cells.data(), w, h, GDT_Float64, 0, 0 ) == CE_None )
		{
			double sum = 0.0;
			size_t n   = 0;
			for ( double v : cells )
				if ( std::isfinite( v ) && !( hasNoData && v == noData ) && v > -1000.0 && v < 10000.0 ) { sum += v; ++n; }
			if ( n > 0 )
			{
				mean = sum / static_cast<double>( n );
				ok   = true;
			}
		}
		GDALClose( ds );
	}
	VSIUnlink( name.constData() );
	if ( !ok ) error = QStringLiteral( "no height in the raster" );
	return ok;
}

#else // no GDAL in this build

QString LonLat::EsriWkt( int, QString* )
{
	return QString();
}

bool LonLat::RasterMean( const QByteArray&, double&, QString& error )
{
	error = QStringLiteral( "This version of Leica Cloud Mapper cannot read rasters." );
	return false;
}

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

bool KmzWriter::WriteModel( const QString&, const QString&, const GdbWriter::Model&, int, const QString&, QStringList&, QString& error, const Placement* )
{
	error = QStringLiteral( "This version of Leica Cloud Mapper cannot save a KMZ (Google Earth)." );
	return false;
}

bool LonLat::FromLonLat( std::vector<double>&, std::vector<double>&, int, const QString&, QString& error )
{
	error = QStringLiteral( "This version of Leica Cloud Mapper cannot turn longitude / latitude into coordinates." );
	return false;
}

bool LonLat::PlaceOf( const GdbWriter::Model&, int, const QString&, Place&, QString& error )
{
	error = QStringLiteral( "This version of Leica Cloud Mapper cannot place a model in longitude / latitude." );
	return false;
}

bool GdbWriter::WriteModel( const QString&, const Model&, const char*, int, const QString&, QStringList&, QStringList&, QString& error )
{
	return Available( error );
}

bool LonLat::Transform( std::vector<double>&, std::vector<double>&, int, const QString&, QString&, QString& error )
{
	error = QStringLiteral( "This version of Leica Cloud Mapper cannot turn coordinates into longitude / latitude." );
	return false;
}

bool LonLat::Transform( double*, double*, size_t, size_t, int, const QString&, QString&, QString& error, const std::function<bool( double )>&, bool& stopped )
{
	stopped = false;
	error   = QStringLiteral( "This version of Leica Cloud Mapper cannot turn coordinates into longitude / latitude." );
	return false;
}

#endif

// ---------------------------------------------------------------------------
// The 3D model as a MultiPatch shapefile (no GDAL needed but for the .prj)
// ---------------------------------------------------------------------------
namespace
{
	void bigEndian32( QByteArray& b, qint32 v )
	{
		for ( int s = 24; s >= 0; s -= 8 ) b.append( static_cast<char>( ( static_cast<quint32>( v ) >> s ) & 0xFF ) );
	}
	void littleEndian32( QByteArray& b, qint32 v )
	{
		for ( int s = 0; s <= 24; s += 8 ) b.append( static_cast<char>( ( static_cast<quint32>( v ) >> s ) & 0xFF ) );
	}
	void littleEndianDouble( QByteArray& b, double v )
	{
		quint64 bits = 0;
		std::memcpy( &bits, &v, sizeof bits );
		for ( int s = 0; s < 64; s += 8 ) b.append( static_cast<char>( ( bits >> s ) & 0xFF ) );
	}
	bool writeFile( const QString& path, const QByteArray& data, QString& error )
	{
		QFile file( path );
		if ( !file.open( QIODevice::WriteOnly | QIODevice::Truncate ) || file.write( data ) != data.size() )
		{
			error = QStringLiteral( "Could not write %1." ).arg( QDir::toNativeSeparators( path ) );
			return false;
		}
		return true;
	}
}

bool ShpWriter::WriteModel( const QString& path, const GdbWriter::Model& model, int epsg, const QString& srsWkt, QStringList& notes, QString& error )
{
	// the whole triangles, each a part: its corners clockwise (Esri's front side; the model's are counter-clockwise from
	// outside - kept so, ArcGIS Pro lit every face from behind)
	const size_t n = model.vertices.size();
	std::vector<std::array<unsigned, 3>> triangles;
	triangles.reserve( model.triangles.size() );
	for ( const auto& t : model.triangles )
		if ( t[0] < n && t[1] < n && t[2] < n && t[0] != t[1] && t[1] != t[2] && t[0] != t[2] ) triangles.push_back( { t[0], t[2], t[1] } );
	if ( triangles.empty() )
	{
		error = QStringLiteral( "The model has no whole triangle to put in the shapefile." );
		return false;
	}
	const qint64 parts = static_cast<qint64>( triangles.size() ), points = 3 * parts;
	// content: type, box, parts, points, part starts, part types, X Y, Z range, Z (no M)
	const qint64 contentBytes = 4 + 32 + 8 + 8 * parts + 16 * points + 16 + 8 * points;
	if ( 100 + 8 + contentBytes > std::numeric_limits<qint32>::max() )
	{
		error = QStringLiteral( "The model is too big for a shapefile (2 GB at most): ask \"make the model lighter\" first." );
		return false;
	}
	double lo[3], hi[3];
	for ( int k = 0; k < 3; ++k ) { lo[k] = std::numeric_limits<double>::max(); hi[k] = -lo[k]; }
	for ( const auto& t : triangles )
		for ( unsigned v : t )
			for ( int k = 0; k < 3; ++k ) { lo[k] = std::min( lo[k], model.vertices[v][k] ); hi[k] = std::max( hi[k], model.vertices[v][k] ); }

	QByteArray content;
	content.reserve( static_cast<int>( contentBytes ) );
	littleEndian32( content, 31 ); // MultiPatch
	for ( double v : { lo[0], lo[1], hi[0], hi[1] } ) littleEndianDouble( content, v );
	littleEndian32( content, static_cast<qint32>( parts ) );
	littleEndian32( content, static_cast<qint32>( points ) );
	for ( qint64 p = 0; p < parts; ++p ) littleEndian32( content, static_cast<qint32>( 3 * p ) );
	for ( qint64 p = 0; p < parts; ++p ) littleEndian32( content, 0 ); // a triangle strip of 3 points: one triangle
	for ( const auto& t : triangles )
		for ( unsigned v : t )
		{
			littleEndianDouble( content, model.vertices[v][0] );
			littleEndianDouble( content, model.vertices[v][1] );
		}
	littleEndianDouble( content, lo[2] );
	littleEndianDouble( content, hi[2] );
	for ( const auto& t : triangles )
		for ( unsigned v : t ) littleEndianDouble( content, model.vertices[v][2] );

	// the main file and its index: the 100-byte header (lengths in 16-bit words), with the model's box and heights
	auto header = [&]( qint64 bytes )
	{
		QByteArray h;
		bigEndian32( h, 9994 );
		for ( int i = 0; i < 5; ++i ) bigEndian32( h, 0 );
		bigEndian32( h, static_cast<qint32>( bytes / 2 ) );
		littleEndian32( h, 1000 );
		littleEndian32( h, 31 );
		for ( double v : { lo[0], lo[1], hi[0], hi[1], lo[2], hi[2], 0.0, 0.0 } ) littleEndianDouble( h, v );
		return h;
	};
	QByteArray shp = header( 100 + 8 + content.size() );
	bigEndian32( shp, 1 );
	bigEndian32( shp, static_cast<qint32>( content.size() / 2 ) );
	shp.append( content );
	content.clear();
	QByteArray shx = header( 100 + 8 );
	bigEndian32( shx, 50 );
	bigEndian32( shx, static_cast<qint32>( ( shp.size() - 108 ) / 2 ) );

	// its attributes (dBase III): NAME, TRIANGLES
	QByteArray dbf;
	const QDate today = QDate::currentDate();
	dbf.append( static_cast<char>( 0x03 ) );
	dbf.append( static_cast<char>( today.year() - 1900 ) );
	dbf.append( static_cast<char>( today.month() ) );
	dbf.append( static_cast<char>( today.day() ) );
	littleEndian32( dbf, 1 );
	const int nameWidth = 80, countWidth = 10, headerLength = 32 + 2 * 32 + 1, recordLength = 1 + nameWidth + countWidth;
	dbf.append( static_cast<char>( headerLength & 0xFF ) );
	dbf.append( static_cast<char>( headerLength >> 8 ) );
	dbf.append( static_cast<char>( recordLength & 0xFF ) );
	dbf.append( static_cast<char>( recordLength >> 8 ) );
	dbf.append( QByteArray( 20, '\0' ) );
	auto field = [&]( const char* name, char type, int width )
	{
		QByteArray f( name );
		f.append( QByteArray( 11 - f.size(), '\0' ) );
		f.append( type );
		f.append( QByteArray( 4, '\0' ) );
		f.append( static_cast<char>( width ) );
		f.append( '\0' );
		f.append( QByteArray( 14, '\0' ) );
		dbf.append( f );
	};
	field( "NAME", 'C', nameWidth );
	field( "TRIANGLES", 'N', countWidth );
	dbf.append( static_cast<char>( 0x0D ) );
	dbf.append( ' ' );
	QByteArray name = model.name.toLatin1().left( nameWidth );
	dbf.append( name + QByteArray( nameWidth - name.size(), ' ' ) );
	const QByteArray count = QByteArray::number( parts ).right( countWidth );
	dbf.append( QByteArray( countWidth - count.size(), ' ' ) + count );
	dbf.append( static_cast<char>( 0x1A ) );

	const QString base = QFileInfo( path ).path() + "/" + QFileInfo( path ).completeBaseName();
	if ( !writeFile( base + ".shp", shp, error ) || !writeFile( base + ".shx", shx, error ) || !writeFile( base + ".dbf", dbf, error ) ) return false;

	// the coordinate system: the code asked for (any PROJ knows, as Esri writes it), else the scan's own WKT
	QString systemName;
	QString prj = epsg > 0 ? LonLat::EsriWkt( epsg, &systemName ) : QString();
	if ( prj.isEmpty() && !srsWkt.trimmed().isEmpty() && srsWkt.contains( '[' ) ) prj = srsWkt.trimmed();
	QFile::remove( base + ".prj" );
	if ( prj.isEmpty() )
		notes << ( epsg > 0 ? QStringLiteral( "no .prj: EPSG:%1 is not a coordinate system this build knows - set it in ArcGIS Pro with Define Projection" ).arg( epsg )
		                    : QStringLiteral( "no .prj (the scan did not say its coordinate system) - set it in ArcGIS Pro with Define Projection, or save again "
		                                      "with it, e.g. \"save the model as shp, epsg 32649\"" ) );
	else if ( writeFile( base + ".prj", prj.toUtf8(), error ) )
		notes << QStringLiteral( "coordinate system %1 (the .prj)" ).arg( systemName.isEmpty() ? ( epsg > 0 ? QStringLiteral( "EPSG:%1" ).arg( epsg ) : QStringLiteral( "of the scan" ) ) : systemName );
	else
		return false;
	notes << QStringLiteral( "%1 triangles in one MultiPatch feature, grey (a shapefile keeps no texture: the KMZ does)" )
	             .arg( QLocale( QLocale::English ).toString( static_cast<qulonglong>( parts ) ) );
	return true;
}
