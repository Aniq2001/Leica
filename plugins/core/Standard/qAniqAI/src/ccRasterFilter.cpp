//##########################################################################
//#                                                                        #
//#                 LEICA CLOUD MAPPER - qAniqAI plugin                    #
//#                                                                        #
//#  Elevation rasters opened as point clouds                              #
//#                                                                        #
//##########################################################################

#include "ccRasterFilter.h"

#include <ccLog.h>
#include <ccPointCloud.h>
#include <ccScalarField.h>

#include <QFileInfo>
#include <QLocale>

#include <cmath>
#include <limits>
#include <vector>

ccPointCloud* RasterCloud::Make( const RasterIO::Raster& r, const QString& path, double maxPoints, Made& made, QString& error )
{
	made = Made();
	// a point per cell; blocks of cells (their highest) when there would be too many points
	int stride = 1;
	while ( static_cast<double>( r.valid ) / ( static_cast<double>( stride ) * stride ) > maxPoints ) ++stride;
	const int bc = ( r.cols + stride - 1 ) / stride, br = ( r.rows + stride - 1 ) / stride;
	std::vector<float> block( static_cast<size_t>( bc ) * br, std::numeric_limits<float>::quiet_NaN() );
	for ( int y = 0; y < r.rows; ++y )
		for ( int x = 0; x < r.cols; ++x )
		{
			const float v = r.values[static_cast<size_t>( y ) * r.cols + x];
			if ( std::isnan( v ) ) continue;
			float& b = block[static_cast<size_t>( y / stride ) * bc + x / stride];
			if ( std::isnan( b ) || v > b ) b = v;
		}
	size_t count = 0;
	for ( float v : block ) count += std::isnan( v ) ? 0 : 1;
	// shifted as Leica Cloud Mapper does with large coordinates (kept in the file's real coordinates)
	const double cx = r.left + 0.5 * r.cols * r.dx, cy = r.top - 0.5 * r.rows * r.dy;
	CCVector3d shift( 0.0, 0.0, 0.0 );
	if ( std::fabs( cx ) > 1.0e4 || std::fabs( cy ) > 1.0e4 ) shift = CCVector3d( -std::round( cx / 1000.0 ) * 1000.0, -std::round( cy / 1000.0 ) * 1000.0, 0.0 );
	if ( std::fabs( r.maxZ ) > 1.0e4 ) shift.z = -std::round( r.maxZ / 1000.0 ) * 1000.0;
	ccPointCloud* cloud = new ccPointCloud( QFileInfo( path ).completeBaseName() );
	ccScalarField* elevation = new ccScalarField( "Elevation" );
	if ( !cloud->reserve( static_cast<unsigned>( count ) ) || !elevation->reserveSafe( static_cast<unsigned>( count ) ) )
	{
		elevation->release();
		delete cloud;
		error = QStringLiteral( "not enough memory for %1 points" ).arg( QLocale( QLocale::English ).toString( static_cast<qulonglong>( count ) ) );
		return nullptr;
	}
	const double bdx = r.dx * stride, bdy = r.dy * stride;
	for ( int y = 0; y < br; ++y )
		for ( int x = 0; x < bc; ++x )
		{
			const float v = block[static_cast<size_t>( y ) * bc + x];
			if ( std::isnan( v ) ) continue;
			const double gx = r.left + ( x + 0.5 ) * bdx, gy = r.top - ( y + 0.5 ) * bdy;
			cloud->addPoint( CCVector3( static_cast<PointCoordinateType>( gx + shift.x ), static_cast<PointCoordinateType>( gy + shift.y ),
			                            static_cast<PointCoordinateType>( v + shift.z ) ) );
			elevation->addElement( static_cast<ScalarType>( v ) );
		}
	elevation->computeMinAndMax();
	const int sf = cloud->addScalarField( elevation );
	cloud->setCurrentDisplayedScalarField( sf );
	cloud->showSF( true );
	cloud->setGlobalShift( shift );
	cloud->setGlobalScale( 1.0 );
	// what the DSM to DTM needs to line its grid up with the raster's cells
	cloud->setMetaData( "LCM.rasterCell", 0.5 * ( bdx + bdy ) );
	cloud->setMetaData( "LCM.rasterPath", path );
	if ( r.epsg > 0 ) cloud->setMetaData( "LCM.epsg", r.epsg );
	made.stride = stride;
	made.points = count;
	made.cell   = bdx;
	return cloud;
}

RasterFilter::RasterFilter()
    : FileIOFilter( { "_Elevation raster Filter (GDAL)",
                      DEFAULT_PRIORITY,
                      QStringList{ "img", "vrt", "hgt", "dem", "bil", "flt", "sdat", "grd", "nc" },
                      "img",
                      QStringList{ "Elevation raster - DSM / DTM (*.img *.vrt *.hgt *.dem *.bil *.flt *.sdat *.grd *.nc)" },
                      QStringList(),
                      Import } )
{
}

CC_FILE_ERROR RasterFilter::loadFile( const QString& filename, ccHObject& container, LoadParameters& )
{
	RasterIO::Raster r;
	QString error;
	if ( !RasterIO::Read( filename, r, error, 250000000 ) )
	{
		ccLog::Error( QStringLiteral( "[Raster] %1: %2" ).arg( QFileInfo( filename ).fileName(), error ) );
		return CC_FERR_READING;
	}
	RasterCloud::Made made;
	ccPointCloud* cloud = RasterCloud::Make( r, filename, 50.0e6, made, error );
	if ( !cloud )
	{
		ccLog::Error( QStringLiteral( "[Raster] %1: %2" ).arg( QFileInfo( filename ).fileName(), error ) );
		return CC_FERR_NOT_ENOUGH_MEMORY;
	}
	container.addChild( cloud );
	ccLog::Print( QStringLiteral( "[Raster] %1: %2, %3 x %4 cells of %5%6; heights %7 to %8; %9 points%10" )
	                  .arg( QFileInfo( filename ).fileName(), r.kind ).arg( r.cols ).arg( r.rows ).arg( r.dx, 0, 'g', 6 )
	                  .arg( r.epsg > 0 ? QStringLiteral( ", EPSG:%1" ).arg( r.epsg ) : QString() )
	                  .arg( r.minZ, 0, 'f', 2 ).arg( r.maxZ, 0, 'f', 2 ).arg( made.points )
	                  .arg( made.stride > 1 ? QStringLiteral( " (one per %1 x %1 cells)" ).arg( made.stride ) : QString() ) );
	if ( !r.georeferenced ) ccLog::Warning( QStringLiteral( "[Raster] %1 has no position: opened with cells of 1 at 0, 0" ).arg( QFileInfo( filename ).fileName() ) );
	return CC_FERR_NO_ERROR;
}
