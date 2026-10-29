#pragma once

// Esri File Geodatabase (.gdb) of the building outlines, through GDAL's OpenFileGDB driver - for ArcGIS Pro and the
// web GIS tools that take a GDB. GDAL is delay-loaded from the "gdal" folder beside the application the first time a
// GDB is written (the plugin loads without it). Built without GDAL (LCM_WITH_GDAL unset), write() says so.

#include <QString>
#include <QStringList>

#include <array>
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

	//! Writes a KMZ of a 3D model: a COLLADA model with its textures, its lowest corner on Google Earth's ground where
	//! X Y in 'epsg' (or 'srsWkt', a projected system) put it - for Google Earth, and SketchUp's File > Import (KMZ)
	bool WriteModel( const QString& path, const QString& title, const GdbWriter::Model& model, int epsg, const QString& srsWkt,
	                 QStringList& notes, QString& error );
}

// Longitude / latitude (WGS 84) through the same GDAL - for a GeoJSON, which ArcGIS Online, QGIS and web maps read as
// longitude / latitude (RFC 7946)
namespace LonLat
{
	//! Turns real-world X Y in 'epsg' (or 'srsWkt') into longitude / latitude in place (x = longitude). False when the
	//! system is not known or GDAL is not there: 'error' says why, or stays empty when no system was given at all.
	//! 'systemName': the system's own name, for the report
	bool Transform( std::vector<double>& x, std::vector<double>& y, int epsg, const QString& srsWkt, QString& systemName, QString& error );
}
