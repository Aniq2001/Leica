#pragma once

// Esri File Geodatabase (.gdb) of the building outlines, through GDAL's OpenFileGDB driver - for ArcGIS Pro and the
// web GIS tools that take a GDB. GDAL is delay-loaded from the "gdal" folder beside the application the first time a
// GDB is written (the plugin loads without it). Built without GDAL (LCM_WITH_GDAL unset), write() says so.

#include <QString>
#include <QStringList>

#include <array>
#include <functional>
#include <limits>
#include <vector>

namespace GdbWriter
{
	//! One building (or footprint) to write: its outline and courtyards in real-world X Y (the file's units), its
	//! levels and measurements
	struct Building
	{
		int id    = 0;
		int block = 0; // the block (joined buildings) a shophouse unit is part of (0: none)
		int unit  = 0; // the unit's number along its block (0: a whole building)
		std::vector<std::vector<std::pair<double, double>>> rings; // the outline first, then any courtyards (not closed)
		double baseZ      = 0.0; // the ground at its foot (the file's units)
		double roofZ      = 0.0; // its roof
		double heightM    = 0.0; // roof above ground, in metres
		double area       = 0.0; // m2
		double perimeter  = 0.0; // m
		int    storeys    = 0;   // 0: not looked for
		bool   floorsSeen = false;
		double floorArea  = 0.0; // gross floor area, m2
		QString name;            // its own name (the IFC file's; empty: "Building <id>")
	};

	//! True when GDAL can be loaded (error: why not, in plain words)
	bool Available( QString& error );

	//! Writes 'buildings' into the GDB at 'path' (a folder ending in .gdb; created, or added to when it is one already -
	//! its layers of the same names are replaced): a layer of footprints (polygons at the ground, with the measurements)
	//! and a layer of 3D blocks (multipatch: ground, walls and roof - ArcGIS Pro shows them in 3D). The coordinate
	//! system: 'epsg' when given, else 'srsWkt' (the scan's own), else none (notes says so). 'layers' gets the layer
	//! names written with their feature counts, for the report.
	bool Write( const QString& path, const std::vector<Building>& buildings, int epsg, const QString& srsWkt, bool footprints,
	            QStringList& layers, QStringList& notes, QString& error );

	//! The EPSG code a coordinate system's WKT names (its own AUTHORITY, or one PROJ recognises); 0 when none
	int EpsgOfWkt( const QString& wkt );

	//! A 3D model (a mesh) for a GDB or a KMZ: its corners in real-world X Y Z (the file's units) and its triangles; for
	//! a KMZ also its textures (encoded images) and where each triangle's corners sit on them
	struct Model
	{
		QString name;
		std::vector<std::array<double, 3>>   vertices;
		std::vector<std::array<unsigned, 3>> triangles;  // indexes into vertices
		std::vector<std::array<float, 2>>    uv;         // 3 per triangle, v from the image's bottom (empty: no texture)
		std::vector<int>                     texture;    // per triangle: its image (-1: none)
		std::vector<QByteArray>              images;     // JPEG or PNG bytes
		std::vector<QString>                 imageTypes; // "jpg" / "png"
	};

	//! Writes 'model' into the GDB at 'path' (made, or added to) as one multipatch feature of the layer 'layer' (replaced
	//! when there): its triangles in 3D, without the texture - a textured multipatch only ArcGIS writes. 'layers' gets
	//! the layer written, for the report
	bool WriteModel( const QString& path, const Model& model, const char* layer, int epsg, const QString& srsWkt, QStringList& layers,
	                 QStringList& notes, QString& error );
}

// A 3D model as an Esri shapefile: a MultiPatch (.shp, .shx, .dbf, and the .prj of its coordinate system). Written here
// byte by byte (the .prj from GDAL / PROJ for codes other than WGS 84 and UTM)
namespace ShpWriter
{
	//! 'model' (real-world X Y Z) at 'path': one feature, each triangle a part (a 3-point triangle strip, the 1998
	//! shapefile specification's own), clockwise - Esri's front side. 'epsg' / 'srsWkt': the .prj (none when neither is
	//! known: 'notes' says so). A shapefile keeps no texture. False with 'error'
	bool WriteModel( const QString& path, const GdbWriter::Model& model, int epsg, const QString& srsWkt, QStringList& notes, QString& error );
}

// Google Earth's KMZ (a zipped KML) - through the same GDAL: the coordinates turned to longitude / latitude (WGS 84), the
// KML zipped
namespace KmzWriter
{
	//! A line to draw: real-world X Y Z (the file's units); closed: an outline (drawn as an area)
	struct Line
	{
		std::vector<std::array<double, 3>> points;
		bool    closed = false;
		QString name;
	};

	//! Writes a KMZ (a .kml path: the KML itself) for Google Earth / Google Earth Pro / Google My Maps: 'buildings' as 3D
	//! blocks standing their measured height on Google's ground (extruded) with their measurements, plus a folder of their
	//! footprints; 'lines' (contours, sections, outlines) laid on the ground. X Y are in 'epsg' (or 'srsWkt'); without
	//! either the file cannot be placed and nothing is written. 'notes' gets what the file holds, for the report.
	bool Write( const QString& path, const QString& title, const std::vector<GdbWriter::Building>& buildings, const std::vector<Line>& lines,
	            int epsg, const QString& srsWkt, QStringList& notes, QString& error );

	//! A 3D model's place set by hand (the preview tab): its middle in longitude / latitude, a turn (degrees clockwise,
	//! on top of where the scan put it) and a scale along x east, y up, z north
	struct Placement
	{
		double lat = 0.0, lon = 0.0, turn = 0.0;
		double sx = 1.0, sy = 1.0, sz = 1.0;
		//! the model's lowest corner at this height, in the file's units (the GDB and the shapefile - a KMZ stands on
		//! Google Earth's ground by itself); NaN: as the scan has it
		double base = std::numeric_limits<double>::quiet_NaN();
	};

	//! Writes a KMZ of a 3D model: a COLLADA model with its textures, its lowest corner on Google Earth's ground where
	//! X Y in 'epsg' (or 'srsWkt', a projected system) put it - or 'placement', when given - for Google Earth, and
	//! SketchUp's File > Import (KMZ)
	bool WriteModel( const QString& path, const QString& title, const GdbWriter::Model& model, int epsg, const QString& srsWkt,
	                 QStringList& notes, QString& error, const Placement* placement = nullptr );
}

// Longitude / latitude (WGS 84) through the same GDAL - for a GeoJSON, which ArcGIS Online, QGIS and web maps read as
// longitude / latitude (RFC 7946)
namespace LonLat
{
	//! Turns real-world X Y in 'epsg' (or 'srsWkt') into longitude / latitude in place (x = longitude). False when the
	//! system is not known or GDAL is not there: 'error' says why, or stays empty when no system was given at all.
	//! 'systemName': the system's own name, for the report
	bool Transform( std::vector<double>& x, std::vector<double>& y, int epsg, const QString& srsWkt, QString& systemName, QString& error );

	//! The same for 'count' points 'stride' doubles apart from 'x' and 'y' (a list of x y z: x = &list[0], y = &list[1],
	//! stride 3), in place - the values one call of Transform gives, worked out in parts on every core, each part with a
	//! transformation of its own. 'progress' (if given) is told the share done (0 to 1) on this thread between parts; when
	//! it says false the work stops: false, with 'stopped' set
	bool Transform( double* x, double* y, size_t count, size_t stride, int epsg, const QString& srsWkt, QString& systemName, QString& error,
	                const std::function<bool( double share )>& progress, bool& stopped );

	//! Longitude / latitude (x, y) into X Y of 'epsg' (or 'srsWkt'), in place
	bool FromLonLat( std::vector<double>& x, std::vector<double>& y, int epsg, const QString& srsWkt, QString& error );

	//! Where a 3D model stands: its middle (cx, cy, at its lowest corner z0) in the file's X Y and in longitude /
	//! latitude, the grid's north from true north there (degrees clockwise), the system's unit in metres, and its size
	//! in metres (east, north, up)
	struct Place
	{
		double  cx = 0.0, cy = 0.0, z0 = 0.0;
		double  lat = 0.0, lon = 0.0, heading = 0.0, metresPerUnit = 1.0;
		double  east = 0.0, north = 0.0, up = 0.0;
		QString system;
	};
	bool PlaceOf( const GdbWriter::Model& model, int epsg, const QString& srsWkt, Place& place, QString& error );

	//! The coordinate system 'epsg' as Esri writes it in a shapefile's .prj (any code PROJ knows: GDM2000 / Peninsula
	//! RSO, a state's Cassini grid...), and its 'name'. Empty when not known or GDAL is not there
	QString EsriWkt( int epsg, QString* name = nullptr );

	//! The mean of a raster's first band (a GeoTIFF in memory, e.g. heights from Esri's World Elevation), its no-data
	//! cells left out. False with 'error' when it cannot be read (or GDAL is not there)
	bool RasterMean( const QByteArray& raster, double& mean, QString& error );
}
