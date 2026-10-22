//##########################################################################
//#                                                                        #
//#                 LEICA CLOUD MAPPER - qAniqAI plugin                    #
//#                                                                        #
//#  Elevation rasters (DSM, DTM, DEM) opened as point clouds: the AI's   #
//#  "open the dsm" and, through GDAL, File > Open and drag and drop of   #
//#  Erdas IMG, VRT, SRTM HGT, USGS DEM, BIL / FLT, SAGA, Surfer GRD,    #
//#  netCDF                                                               #
//#                                                                        #
//##########################################################################

#ifndef CC_RASTER_FILTER_HEADER
#define CC_RASTER_FILTER_HEADER

#include "ccRasterIO.h"

#include <FileIOFilter.h>

class ccPointCloud;

namespace RasterCloud
{
	struct Made
	{
		int    stride = 1;   //!< 1: a point per cell; n: one per n x n cells (the highest)
		size_t points = 0;
		double cell   = 0.0; //!< the spacing of the points
	};

	//! The raster as a cloud named after 'path': a point per cell at its height (the highest of n x n cells when there would
	//! be more than maxPoints), an "Elevation" scalar field shown, large coordinates shifted as Leica does, and what the
	//! DSM to DTM needs (LCM.rasterCell, LCM.rasterPath, LCM.epsg). nullptr with 'error' when there is not enough memory
	ccPointCloud* Make( const RasterIO::Raster& r, const QString& path, double maxPoints, Made& made, QString& error );
}

//! File > Open and drag and drop of the elevation rasters Leica has no reader for (GeoTIFF and ASC have their own way in:
//! the AI's "open the dsm"); read with GDAL, made a cloud as the AI does
class RasterFilter : public FileIOFilter
{
public:
	RasterFilter();
	CC_FILE_ERROR loadFile( const QString& filename, ccHObject& container, LoadParameters& parameters ) override;
};

#endif
