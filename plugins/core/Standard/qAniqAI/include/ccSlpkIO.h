#pragma once

// Esri Scene Layer Packages (.slpk, the I3S standard - github.com/Esri/i3s-spec) of point clouds: ArcGIS Pro and
// ArcGIS Online open them directly, without "Create Point Cloud Scene Layer Package" first. Written here byte by byte:
// an I3S 2.0 Point Cloud Scene Layer (an octree of nodes, each with its points LEPCC-compressed - Esri's own LEPCC code
// in extern/lepcc - and their colours, intensity and LAS classes), in a ZIP64 archive stored without compression, the
// layout and the hash table Esri's own packages have. Read back the same way. 3D models: an I3S 1.8 3D Object or
// Integrated Mesh layer (WriteMesh / ReadMesh below), laid out as Esri's sample packages on ArcGIS Online.
// Plain C++ and Qt: no CloudCompare types (the file filter in ccAniqAIDlg.cpp turns a cloud into a PointCloud).

#include <QString>
#include <QStringList>

#include <QByteArray>

#include <array>
#include <cstdint>
#include <functional>
#include <vector>

namespace Slpk
{
	//! A point cloud in the layer's coordinate system
	struct PointCloud
	{
		QString               name;
		QString               description; //!< (the layer's "desc": what it was made from, its source EPSG code)
		std::vector<double>   xyz;         //!< 3 per point: longitude, latitude (degrees), height (metres) when global (wkid 4326); else X Y Z of 'wkid' / 'wkt'
		std::vector<uint8_t>  rgb;         //!< 3 per point (8 bits each), or empty
		std::vector<uint16_t> intensity;   //!< 1 per point, or empty
		std::vector<uint8_t>  classes;     //!< LAS classes, 1 per point, or empty
		int                   wkid = 4326; //!< the layer's coordinate system (0: 'wkt')
		QString               wkt;
		double                unitsPerMetre = 1.0; //!< a local layer: its X Y Z units per metre (US feet: 3.2808)
		QString               heightUnit    = QStringLiteral( "meter" );
		int                   vcsWkid       = 0;    //!< the heights' system (5773: EGM96, above sea level; 0: not said)
		QString               vertCRS;              //!< its name in heightModelInfo ("EGM96_Geoid")
	};

	//! True for a global layer: longitude / latitude on WGS 84 (ArcGIS's global scenes, ArcGIS Online)
	inline bool IsGlobal( int wkid ) { return wkid == 4326 || wkid == 4979; }

	//! Progress: 'percent' done, the step in plain words; false cancels
	using Progress = std::function<bool( int percent, const QString& step )>;

	//! Writes 'cloud' as an I3S Point Cloud Scene Layer package at 'path'. 'maxErrorMetres': how far a point may move
	//! (LEPCC keeps every point within it; Esri's tools use 1 cm). 'notes' gets what the file holds, for the report
	bool WritePointCloud( const QString& path, const PointCloud& cloud, double maxErrorMetres, const Progress& progress, QStringList& notes, QString& error );

	//! What a read found
	struct ReadInfo
	{
		QString layerType;        //!< "PointCloud", "IntegratedMesh", "3DObject", ...
		size_t  nodes  = 0;       //!< nodes in the package
		size_t  leaves = 0;       //!< nodes read (the most detailed ones: they hold every point)
		QString version;          //!< the layer's I3S version
		QStringList attributes;   //!< the attributes it has
	};

	//! Reads the points of an I3S point cloud package (the leaves of its node tree: every point once, the coarser copies
	//! of the inner nodes left out) with their colours, intensity and classes when it has them
	bool ReadPointCloud( const QString& path, PointCloud& cloud, const Progress& progress, ReadInfo& info, QString& error );

	// ---- 3D models: an I3S 1.8 3D Object layer (each model a feature: clickable, with its name) or an Integrated Mesh
	// (one continuous surface), laid out as Esri's own packages (Montreal_Buildings_v18, Rancho_Mesh_v18 on ArcGIS
	// Online): node pages, uncompressed geometry buffers, JPEG textures, the 1.6 documents beside them ----

	//! One model (a feature of a 3D Object layer; the whole mesh of an Integrated Mesh)
	struct MeshFeature
	{
		QString                              name;
		std::vector<std::array<double, 3>>   vertices;  //!< in the layer's system (as PointCloud::xyz)
		std::vector<std::array<unsigned, 3>> triangles; //!< indexes into vertices
		std::vector<std::array<float, 2>>    uv;        //!< 3 per triangle, v from the picture's bottom (empty: no texture)
		std::vector<int>                     texture;   //!< per triangle: its picture in Mesh::images (-1: none)
	};

	//! 3D models in the layer's system
	struct Mesh
	{
		QString                  name;
		QString                  description;
		bool                     integrated = false; //!< an Integrated Mesh (one surface, no features), else 3D objects
		std::vector<MeshFeature> features;
		std::vector<QByteArray>  images;             //!< encoded pictures (JPEG / PNG), the right way up
		int                      wkid = 4326;
		QString                  wkt;
		double                   unitsPerMetre = 1.0;
		QString                  heightUnit    = QStringLiteral( "meter" );
		int                      vcsWkid       = 0; //!< as PointCloud::vcsWkid
		QString                  vertCRS;
	};

	//! Writes 'mesh' as an I3S 3D Object or Integrated Mesh scene layer package at 'path'
	bool WriteMesh( const QString& path, const Mesh& mesh, const Progress& progress, QStringList& notes, QString& error );

	//! The layer type in a package ("PointCloud", "3DObject", "IntegratedMesh"...), empty when it cannot be read
	QString LayerTypeOf( const QString& path, QString& error );

	//! Reads the models of a 3D Object / Integrated Mesh package (its most detailed nodes): each feature one model (an
	//! Integrated Mesh one), its vertices merged where they are the same in a node, its textures
	bool ReadMesh( const QString& path, Mesh& mesh, const Progress& progress, ReadInfo& info, QString& error );

	//! WGS 84 longitude / latitude (degrees) to UTM metres of 'zone' (1-60; south: the southern hemisphere's false
	//! northing), in place - the reader's fallback when GDAL is not there (accurate to well under a millimetre)
	void LonLatToUtm( std::vector<double>& x, std::vector<double>& y, int zone, bool south );

	//! The UTM zone of a longitude
	inline int UtmZoneOf( double lon ) { int z = static_cast<int>( ( lon + 180.0 ) / 6.0 ) + 1; return z < 1 ? 1 : ( z > 60 ? 60 : z ); }
}
