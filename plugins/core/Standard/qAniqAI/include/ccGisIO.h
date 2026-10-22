//##########################################################################
//#                                                                        #
//#                 LEICA CLOUD MAPPER - qAniqAI plugin                    #
//#                                                                        #
//#  Opening GIS vector files in Leica through GDAL (the one in the        #
//#  "gdal" folder beside the application, also used to save GDB):        #
//#  File > Open, drag and drop. Registered by the plugin when it loads.   #
//#                                                                        #
//##########################################################################

#ifndef CC_GIS_IO_HEADER
#define CC_GIS_IO_HEADER

#include <FileIOFilter.h>

//! Esri File Geodatabase (.gdb - a folder: dropped on Leica, or any .gdbtable file in it chosen in File > Open),
//! GeoPackage, GeoJSON, KML / KMZ, GML, FlatGeobuf, MapInfo (TAB, MIF), GPX, and a zip holding one of them. Every layer
//! a group: points as a cloud (numeric attributes as scalar fields), lines and flat polygons as polylines (the
//! attributes in their properties), 3D surfaces (multipatch: walls, sloped roofs) as a mesh. Longitude / latitude goes
//! to the UTM zone of the data (metres, like the scans); large coordinates get Leica's usual global shift
class GisFilter : public FileIOFilter
{
public:
	GisFilter();
	CC_FILE_ERROR loadFile( const QString& filename, ccHObject& container, LoadParameters& parameters ) override;
};

#endif
