//##########################################################################
//#                                                                        #
//#                 LEICA CLOUD MAPPER PLUGIN: qAniqAI                     #
//#                                                                        #
//##########################################################################

#ifndef CC_ROOF_CHECK_HEADER
#define CC_ROOF_CHECK_HEADER

// The roof lines' "second look" (25 Nov 2026, Aniq: "some of the line from the roof that u have to do redundant scan for
// that"): is there a crease or a step in the scan under each ridge, hip, valley or step? Plain C++ with no CloudCompare types.
//
// Every 0.5 m along a line, the roof's profile across it: its points within 0.25 m along and 2 m across, in 0.2 m bins, the
// top of each (90th percentile). Two models are fitted along the profile with their break at every place from 1.4 m on one
// side to 1.4 m on the other (0.1 m steps):
//   a crease: two straight pieces joined there (a ridge, hip or valley) - its slopes differ by 0.15 or more (9 degrees) and it
//             fits at least twice as well as one straight line (a 3 cm noise floor);
//   a step:   two straight pieces apart there - the jump is 0.3 m or more and it fits at least twice as well as one line.
// The piece is SUPPORTED when the best break of either kind lies within 0.4 m of the line, its height within 0.6 m of the
// line's; OFF ITS CREASE when the best break lies 0.4 to 1.4 m away (or within 0.4 m but over 0.6 m above or below it);
// UNSEEN when the profile has not three bins within 1.6 m on each side; else NONE (no crease or step within 1.4 m).
// A line (1.5 m of it seen at least) is SUPPORTED when half or more of its seen length is supported; else NEEDS_REVIEW when
// half or more is supported or off its crease (the crease is there, the line was drawn off it: kept, dashed); else NOT IN
// THE SCAN (left out). The control (tools/roof_check2.py and LCM_OUTLINE_DEBUG): the supported lines moved 1, 2 and 3 m to
// each side must never come out SUPPORTED - unless the copy lands on another of the roof's lines.
// Coordinates: local units (a metre = 'unit').

#include <array>
#include <cstdint>
#include <unordered_map>
#include <vector>

namespace RoofCheck
{
	using P3 = std::array<double, 3>;

	//! the roof's points, in 0.5 m columns
	class Points
	{
	public:
		Points( const std::vector<P3>& points, double unit );
		template <typename F> void near( double x, double y, double r, F&& f ) const;
		const std::vector<P3>& all() const { return m_points; }
		double unit() const { return m_unit; }

	private:
		int64_t key( int64_t ix, int64_t iy ) const { return ( ix << 32 ) ^ ( iy & 0xFFFFFFFF ); }
		std::vector<P3>                                    m_points;
		double                                             m_unit, m_cell;
		std::unordered_map<int64_t, std::vector<unsigned>> m_columns;
	};

	enum class Verdict
	{
		Real,        // SUPPORTED: a crease or a step under it along half or more of its seen length
		NeedsReview, // its crease or step 0.4-1.4 m from it along half or more of its seen length: drawn off it
		NotInScan,   // seen, and no crease or step within 1.4 m along half of it
		Unseen       // under 1.5 m of it seen
	};

	struct Result
	{
		Verdict verdict = Verdict::Unseen;
		double  supported = 0.0, offCrease = 0.0, unsupported = 0.0, unseen = 0.0; // m
	};

	//! the second look at one line (its path: x, y, z local, 2 points or more). heightOffMax (metres, 0: off): a crease or step found
	//! beside the line but standing more than this over or under it is not the line's - that place counts as unsupported, not as off
	//! its crease (30 Nov 2026: a hip of St Peter's MERGE scan ran from the transept's ridge down to 3 m over the ground, kept as
	//! NEEDS_REVIEW because its crease lay within 1.4 m in plan - 10 m over it)
	Result Check( const Points& points, const std::vector<P3>& line, double heightOffMax = 0.0 );

	//! a line drawn off its crease (NEEDS_REVIEW) moved onto it (30 Nov 2026, Aniq: "still the roof truss arent lining well"): along
	//! each segment, where a crease or step is found (on the line or 0.4-1.4 m off it), its place across the line and its height are
	//! fitted as straight lines; each point of the line goes onto them (between two segments: the mean of both). false - out not
	//! set - when under half of the seen places find one, a segment has under 3, or the places scatter (over 0.25 m RMS across,
	//! 0.4 m in height): no steady crease to move onto. The caller checks the moved line again
	bool Refit( const Points& points, const std::vector<P3>& line, double heightOffMax, std::vector<P3>& out );

	//! the line moved 'by' (local units) square to its ends' direction (for the control)
	std::vector<P3> Moved( const std::vector<P3>& line, double by );

	//! whether 'line' lies along one of 'others' (its middle within 'tol' of one of their segments, within 15 degrees of it):
	//! a moved copy landing on another of the roof's lines (for the control)
	bool Along( const std::vector<P3>& line, const std::vector<std::vector<P3>>& others, double tol );
}

#endif
