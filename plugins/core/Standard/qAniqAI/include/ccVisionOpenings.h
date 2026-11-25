//##########################################################################
//#                                                                        #
//#                 LEICA CLOUD MAPPER PLUGIN: qAniqAI                     #
//#                                                                        #
//##########################################################################

#ifndef CC_VISION_OPENINGS_HEADER
#define CC_VISION_OPENINGS_HEADER

// A TRIAL (25 Nov 2026, developer edition only, off by default: "vision_openings": true): the windows, doors and arches of a
// scan found by a vision finder outside Leica - today the shared cmvision step cm_openings.py (SAM 2 on wall pictures drawn from
// the scan), run offline with the local Python of C:\cc-git\deps\cmvision-env - to be merged with the 3D outline's own openings.
// The finder sits behind this one call, so another one (PostTerra's openings.py) can be put in its place.
// Nothing is sent anywhere: the scan is written to a temporary LAS, the finder runs on this PC (its GPU, under the shared GPU
// lock), its DXF is read back and the temporary files deleted.

#include <CCGeom.h>

#include <QString>

#include <vector>

class ccPointCloud;

namespace VisionOpenings
{
	struct Box
	{
		int kind = 0;                       //!< 0 window, 1 door, 2 arch
		std::vector<CCVector3d> corners;    //!< the closed box, real X Y Z
	};

	struct Settings
	{
		QString python;   //!< LCM_VISION_PYTHON, else C:\cc-git\deps\cmvision-env\Scripts\python.exe
		QString script;   //!< LCM_VISION_SCRIPT, else C:\cc-git\deps\cmvision-code\cm_openings.py
		QString weights;  //!< LCM_VISION_WEIGHTS, else C:\cc-git\deps\cmvision-weights\sam2.1_hiera_small.pt
		QString gpuLock;  //!< LCM_GPU_LOCK, else C:\cc-git\deps\cmvision-gpu.lock (created only for the run, waited for while another job holds it)
		size_t  maxPoints = 8000000; //!< the scan thinned to this many points at most
		double  px = 0.0;            //!< the wall pictures' pixel (m); 0: by the scan's density (LCM_VISION_PX)
		int     timeoutMinutes = 40;
	};
	Settings Defaults();

	//! Runs the finder on the cloud; 'note' says what happened (or why nothing was found) in plain words
	bool Run( const ccPointCloud* cloud, const Settings& settings, std::vector<Box>& boxes, QString& note );
}

#endif
