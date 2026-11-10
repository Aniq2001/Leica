#pragma once

// OGC 3D Tiles (github.com/CesiumGS/3d-tiles) of point clouds and 3D models - for Skyline TerraExplorer (Layers > Load 3D
// Mesh > Import 3D Tiles Layer turns a 3D Tiles mesh into its own 3DML layer; 7.3 and later also load a .3tz directly),
// Cesium (CesiumJS, Cesium ion, Cesium for Unreal / Unity), ArcGIS Pro and web viewers that take 3D Tiles.
//
// Written here byte by byte from the 3D Tiles 1.0 specification, in the tile formats every reader takes (3D Tiles 1.1
// keeps them, as legacy formats): Batched 3D Model (.b3dm: glTF 2.0 inside, one batch id a model) for 3D models, Point
// Cloud (.pnts) for points. A tileset.json with the tree of tiles (levels of detail: big data is cut into tiles, the
// coarse ones shown from afar) and the tiles in a "tiles" folder beside it - or all of it in one .3tz (the 3D Tiles
// Archive Format 1.3: a zip, stored, its "@3dtilesIndex1@" index last).
//
// Placed on the globe exactly: the root tile's transform takes the tiles' local metres (east, north, up from the middle
// of the data) to WGS 84 Earth-centred coordinates (ECEF, EPSG:4978), every point and corner turned there from its
// longitude / latitude / height, no flat-Earth shortcut. Heights are above the WGS 84 ellipsoid (what ECEF is):
// GeoidHeight turns a height above sea level into one.
//
// Plain C++ and Qt: no CloudCompare types (the file filter in ccAniqAIDlg.cpp makes the inputs).

#include <QByteArray>
#include <QString>
#include <QStringList>

#include <array>
#include <cstdint>
#include <functional>
#include <vector>

namespace Tiles3D
{
	//! Progress: 'percent' done, the step in plain words; false cancels
	using Progress = std::function<bool( int percent, const QString& step )>;

	//! Points on the globe
	struct PointCloud
	{
		QString               name;
		QString               description;  //!< what it was made from (in the tileset's asset.extras)
		std::vector<double>   lonLatHeight; //!< 3 per point: longitude, latitude (degrees, WGS 84), height above the WGS 84 ellipsoid (metres)
		std::vector<uint8_t>  rgb;          //!< 3 per point (8 bits each), or empty
		std::vector<uint16_t> intensity;    //!< 1 per point, or empty
		std::vector<uint8_t>  classes;      //!< LAS classes, 1 per point, or empty
	};

	//! One model of a Mesh: a feature (its own batch id: Cesium shows its name when it is clicked)
	struct MeshFeature
	{
		QString                              name;
		std::vector<std::array<double, 3>>   vertices;  //!< longitude, latitude (degrees, WGS 84), height above the ellipsoid (metres)
		std::vector<std::array<unsigned, 3>> triangles; //!< indexes into vertices
		std::vector<std::array<float, 2>>    uv;        //!< 3 per triangle, v from the picture's bottom (empty: no texture)
		std::vector<int>                     texture;   //!< per triangle: its picture in Mesh::images (-1: its colours)
		std::vector<std::array<uint8_t, 3>>  colours;   //!< per vertex, for the triangles without a picture (empty: 'colour')
		std::array<uint8_t, 3>               colour = { { 200, 200, 200 } }; //!< the triangles with neither
	};

	//! 3D models on the globe
	struct Mesh
	{
		QString                  name;
		QString                  description;
		std::vector<MeshFeature> features;
		std::vector<QByteArray>  images; //!< encoded pictures (JPEG / PNG), the right way up
	};

	//! True when 'path' is written as one archive (.3tz); else 'path' is the tileset JSON, its tiles in "tiles" beside it
	inline bool IsArchive( const QString& path ) { return path.endsWith( QLatin1String( ".3tz" ), Qt::CaseInsensitive ); }

	//! Writes 'cloud' as a 3D Tiles point cloud (pnts tiles, additive refinement: every point once - a tile holds an even
	//! sample of what is under it, its children the rest). Its lonLatHeight is used up (turned into the tiles' metres in
	//! place, to spare the memory). 'notes' gets what the tileset holds, for the report
	bool WritePointCloud( const QString& path, PointCloud& cloud, const Progress& progress, QStringList& notes, QString& error );

	//! Writes 'mesh' as 3D Tiles (b3dm tiles, every one textured: the models' own pictures, cut to what each tile shows,
	//! and the colours painted on a picture of each tile's own - TerraExplorer's 3DML takes textures, not colours). A big
	//! mesh is cut into tiles under coarser copies of itself (replacement refinement). Its vertices are used up as above
	bool WriteMesh( const QString& path, Mesh& mesh, const Progress& progress, QStringList& notes, QString& error );

	//! The EGM96 geoid's height above the WGS 84 ellipsoid at a place, in metres (bilinear on the 15' grid, as PROJ): a
	//! height above sea level + this = the height above the ellipsoid. NaN when the grid is not in this build
	double GeoidHeight( double latitude, double longitude );
}
