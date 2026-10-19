#pragma once

// Esri File Geodatabase (.gdb) of the building outlines, through GDAL's OpenFileGDB driver - for ArcGIS Pro and the
// web GIS tools that take a GDB. GDAL is delay-loaded from the "gdal" folder beside the application the first time a
// GDB is written (the plugin loads without it). Built without GDAL (LCM_WITH_GDAL unset), write() says so.

#include <QString>
#include <QStringList>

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
}
