//##########################################################################
//#                                                                        #
//#                 LEICA CLOUD MAPPER PLUGIN: qAniqAI                     #
//#                                                                        #
//##########################################################################

#ifndef CC_RASTER_IO_HEADER
#define CC_RASTER_IO_HEADER

// Elevation rasters read without GDAL: GeoTIFF (and BigTIFF) as Pix4D, Agisoft Metashape, DJI Terra, QGIS,
// ArcGIS, Global Mapper and this plugin write them - one band of heights, 8/16/32/64-bit integers or 32/64-bit
// floats, strips or tiles, uncompressed, LZW, Deflate or PackBits, with or without a predictor - and Arc ASCII
// grids (.asc). Any other raster - Erdas IMG, VRT, SRTM HGT, USGS DEM, BIL / FLT, SAGA, Surfer GRD, netCDF, and a
// GeoTIFF compressed in a way the reader does not know - through GDAL (the one in the "gdal" folder), when built with it.

#include <QString>

#include <vector>

namespace RasterIO
{
	struct Raster
	{
		int    cols = 0, rows = 0;
		std::vector<float> values;  //!< row 0 = the top (north) row, NaN where there is no value
		double left = 0.0, top = 0.0; //!< the outer corner of the top-left cell
		double dx = 1.0, dy = 1.0;     //!< cell size in X and in Y (both positive; rows go south)
		bool   georeferenced = false;  //!< placed by the file (GeoTIFF tags / ASC header); else left = top = 0, cells of 1
		int    epsg = 0;               //!< the coordinate system's EPSG code when the file gives one
		bool   hasNoData = false;
		double noData = 0.0;
		int    bandsInFile = 1;        //!< bands in the file (the first one is read)
		QString kind;                  //!< "GeoTIFF", "BigTIFF", "Arc ASCII grid"
		QString compression;           //!< for the report
		size_t valid = 0;              //!< cells with a value
		float  minZ = 0.0f, maxZ = 0.0f;
	};

	//! Reads the first band of a GeoTIFF / BigTIFF (.tif, .tiff), an Arc ASCII grid (.asc) or (GDAL) any other raster. maxCells: refused
	//! above this (error says so). Returns false with 'error' in plain words.
	bool Read( const QString& path, Raster& out, QString& error, size_t maxCells = 400000000 );
}

#endif
