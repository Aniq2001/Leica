#pragma once

//##########################################################################
//#  Leica Cloud Mapper AI - IFC (BIM) files for architects: Revit,         #
//#  ArchiCAD, Tekla, ArcGIS Pro and the free IFC viewers (4 Nov 2026)      #
//##########################################################################
//
// IFC 4 written as text (ISO 10303-21), no library. A building measured from a scan (its outline, courtyards, ground and
// roof heights, storeys when the outline job found them) becomes an IfcBuilding with its storeys, its outside walls
// (one IfcWall per side, 20 cm thick, inside the measured outline), a floor slab per storey and a flat roof - the
// simplest true building (LOD1), with its measures (height, footprint area, floor area, volume, each wall's length and
// area) where architects look for them (the Qto_ quantity sets). Any other 3D model (a scan's model, a building from
// photos) goes in as it is - triangles, its colour - as a wall / roof / window / door / slab / column when its name
// says so, else a building element proxy. Coordinates are written from a whole-metre corner under everything; with
// the coordinate system known, IfcMapConversion places the file on the map (Revit, ArcGIS Pro) and IfcSite has its
// latitude / longitude.

#include "ccGdbWriter.h"

#include <QString>
#include <QStringList>

#include <vector>

namespace IfcWriter
{
	//! A 3D model put in as it is
	struct Model
	{
		QString               name;
		std::vector<double>   xyz;       //!< x, y, z of each corner (real-world)
		std::vector<unsigned> triangles; //!< three corners each
		unsigned char         r = 190, g = 190, b = 190;
	};

	//! Where the file is on Earth (all of it optional)
	struct Place
	{
		int     epsg = 0;   //!< its projected coordinate system (EPSG:32649...)
		QString crsName;    //!< ... or the name a WKT gives it
		bool    lonLatKnown = false;
		double  longitude = 0.0, latitude = 0.0; //!< of the origin (Origin())
	};

	//! The corner the file is written from: whole metres under all the buildings and models (real-world)
	void Origin( const std::vector<GdbWriter::Building>& buildings, const std::vector<Model>& models, double& x, double& y, double& z );

	//! Writes 'path' (IFC 4). 'buildings' and 'models' in real-world coordinates (metres). 'notes': what is in it, in plain
	//! words. False with 'error' when nothing could be written
	bool Write( const QString& path, const QString& title, const std::vector<GdbWriter::Building>& buildings, const std::vector<Model>& models,
	            const Place& place, QStringList& notes, QString& error );
}
