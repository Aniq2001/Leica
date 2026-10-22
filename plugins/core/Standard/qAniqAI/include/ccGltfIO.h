//##########################################################################
//#                                                                        #
//#                 LEICA CLOUD MAPPER - qAniqAI plugin                    #
//#                                                                        #
//#  Opening glTF 2.0 files (.gltf, binary .glb) in Leica: File > Open,    #
//#  drag and drop, the AI's "open". Registered by the plugin when it      #
//#  loads (the AI already saves GLB; this reads it back - and the GLB     #
//#  of any other program).                                                #
//#                                                                        #
//##########################################################################

#ifndef CC_GLTF_IO_HEADER
#define CC_GLTF_IO_HEADER

#include <FileIOFilter.h>

//! glTF 2.0 (.gltf with its .bin and pictures, or one binary .glb): every mesh of its scene (triangles with their
//! texture, colours and normals; points; lines), each node's move, turn and scale applied. glTF is Y up: turned to Z up
//! (x east, y north = -z, z up = y). A GLB written by Leica Cloud Mapper goes back to its real coordinates
//! (asset.extras.offset_xyz); large coordinates get Leica's usual global shift. Compressed geometry (Draco, meshopt) is
//! refused with a plain message
class GltfFilter : public FileIOFilter
{
public:
	GltfFilter();
	CC_FILE_ERROR loadFile( const QString& filename, ccHObject& container, LoadParameters& parameters ) override;
};

#endif
