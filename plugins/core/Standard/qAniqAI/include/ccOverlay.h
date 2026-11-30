//##########################################################################
//#                                                                        #
//#                 LEICA CLOUD MAPPER PLUGIN: qAniqAI                     #
//#                                                                        #
//##########################################################################

#ifndef CC_OVERLAY_HEADER
#define CC_OVERLAY_HEADER

// A 3D model (a GLB, an OBJ, a mesh made from photos) or another scan laid over a scan (30 Nov 2026, Aniq: "can you make my
// AI can do overlap the size of GLB or any file" - his St Peter church GLB came out of Leica City Builder 1 m wide at 0,0,
// the church's scan 75 m long at its map coordinates). The model is made the scan's size, turned and moved onto it:
//   1. the scan's building: the scan on a 0.5 m grid, the ground under it (the lowest points, opened over 20 m: under
//      a building as wide as 40 m), the cells standing 2 m or more over it; the biggest patch of them is the building;
//   2. the model's footprint (seen from above) and the building's: their areas give its size, their long sides its turn
//      (four ways round); every size from 0.8 to 1.2 times that, every turn 8 degrees either side and every shift 6 m
//      round is tried on a 1 m grid, the footprints' overlap (shared area / area of either) kept best, then again
//      finer (0.5 m, 0.5 degree);
//   3. its base put on the ground under it;
//   4. then a 3D fit: each model point paired with the nearest scan point (2 m at first, down to 0.5 m), the closest
//      70 % of the pairs kept, the size, turn (round the vertical only - the model stays upright) and move that bring
//      them together worked out, 30 times over.
// Plain C++ with no CloudCompare types. The model: any units (its size is found); the scan: local units, 'unit' to the metre.

#include <array>
#include <string>
#include <vector>

namespace Overlay
{
	using P3 = std::array<double, 3>;

	struct Options
	{
		bool   resize   = true;  //!< false: the model keeps its size (it is already in metres), only turned and moved
		bool   stretch  = true;  //!< the length, width and height each sized on their own (0.75-1.33 times), kept when it fits better
		bool   upright  = true;  //!< tried also stood up from Y up (glTF, FBX, COLLADA, Blender) - the better fit kept
		bool   onGround = true;  //!< its base on the scan's ground (else its height comes from the 3D fit alone)
		double minHeight = 2.0;  //!< m: what stands this much over the ground is the building
	};

	struct Result
	{
		bool        ok = false;
		std::string why;          //!< when not ok: in plain words
		double      m[12] = { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0 }; //!< p' = M p (3 rows of 4: rotation x size, then the move)
		double      scale = 1.0, turnDeg = 0.0;                     //!< the model's size factor and its turn (degrees, anticlockwise)
		double      footprintFit = 0.0;   //!< the footprints' overlap after the fit (0-1: shared area / area of either)
		double      within05 = 0.0;       //!< share of the model's points within 0.5 m of the scan after the fit
		double      scanCovered = 0.0;    //!< share of the building's scan points within 0.5 m of the model
		double      rms = 0.0;            //!< m, the closest 70 % of the pairs
		double      modelHeight = 0.0, scanHeight = 0.0; //!< m, after the fit: the model's height and the building's (over the ground)
		double      buildingArea = 0.0;   //!< m2, the building's footprint in the scan
		size_t      scanPoints = 0;       //!< the building's points in the scan used for the 3D fit
		int         iterations = 0;
		bool        stoodUp = false;   //!< it came lying on its side (Y up) and was stood up
		std::vector<P3>    comparePoints; //!< the building's scan points round the model (scan coordinates)...
		std::vector<float> compareDist;   //!< ... and each one's distance to the model (m, 3 = 3 m or more)
		double      compareClose = 0.0, compareNear = 0.0, compareFar = 0.0; //!< shares within 0.3 m, 0.3-1 m, over 1 m
		bool        stretched = false;                                    //!< sized on its own along each way (else one size for all)
		double      sizeLength = 1.0, sizeWidth = 1.0, sizeHeight = 1.0; //!< the size factors along its long side, across it, up
		double      oneSizeFootprint = 0.0, oneSizeWithin = 0.0, oneSizeCovered = 0.0; //!< the fit with one size for all, for the report
	};

	//! the model's points (vertices and points spread over its faces), the scan's points; both Z up
	Result Fit( const std::vector<P3>& model, const std::vector<P3>& scan, double unit, const Options& options = Options() );

	//! the point moved by the result's matrix
	inline P3 Apply( const Result& r, const P3& p )
	{
		return { r.m[0] * p[0] + r.m[1] * p[1] + r.m[2] * p[2] + r.m[3], r.m[4] * p[0] + r.m[5] * p[1] + r.m[6] * p[2] + r.m[7],
		         r.m[8] * p[0] + r.m[9] * p[1] + r.m[10] * p[2] + r.m[11] };
	}
}

#endif
