//##########################################################################
//#                                                                        #
//#                 LEICA CLOUD MAPPER PLUGIN: qAniqAI                     #
//#                                                                        #
//##########################################################################

#ifndef CC_LINE_SEEN_HEADER
#define CC_LINE_SEEN_HEADER

// Which pieces of a drawn line have the scan under them (25 Nov 2026, Aniq: "some of the line arent accurate"): a 3D
// outline's line is cut into pieces of 0.25 m, and a piece with no scan point within 0.3 m of its middle is RECONSTRUCTED -
// drawn by the rules (a wall's foot inside the aisle beside it, a frame's corner behind a lower roof), not measured - and
// dashed in the DXF. Plain C++ with no CloudCompare types.

#include <array>
#include <cstdint>
#include <unordered_map>
#include <vector>

namespace LineSeen
{
	using P3 = std::array<double, 3>;

	//! a piece of a line: part of its segment 'segment' (vertex segment to segment + 1; the closing one last) from t0 to t1
	struct Piece
	{
		size_t segment = 0;
		double t0 = 0.0, t1 = 1.0;
	};

	//! the line cut into pieces: each segment (and the closing one when 'closed') in equal pieces of at most 'piece'
	std::vector<Piece> Cut( const std::vector<P3>& line, bool closed, double piece );

	//! a point of the line: on segment 'segment' at 't'
	P3 At( const std::vector<P3>& line, size_t segment, double t );

	//! the line's points from the start of piece 'first' to the end of piece 'last' (every vertex passed between)
	std::vector<P3> Points( const std::vector<P3>& line, const std::vector<Piece>& pieces, size_t first, size_t last );

	//! a scan point within 'radius' of each of the places asked about: the places first (want), then the scan's points (offer)
	class Near
	{
	public:
		explicit Near( double radius );
		//! a place to be asked about: its number
		size_t want( const P3& p );
		//! a scan point
		void offer( double x, double y, double z );
		//! whether place 'i' has a scan point within the radius
		bool seen( size_t i ) const { return i < m_seen.size() && m_seen[i]; }
		size_t places() const { return m_places.size(); }

	private:
		int64_t key( int64_t ix, int64_t iy, int64_t iz ) const;
		double                                         m_radius;
		std::vector<P3>                                m_places;
		std::vector<unsigned char>                     m_seen;
		std::unordered_map<int64_t, std::vector<size_t>> m_cells; // each cell: the places within a cell of it
	};

	//! the marks cleaned: a run of one piece between two runs of the other kind takes theirs (unseen runs first)
	void Clean( std::vector<unsigned char>& seen );

	//! the runs of pieces seen or not: [first, last] and which
	struct Run
	{
		size_t first = 0, last = 0;
		bool   seen  = true;
	};
	std::vector<Run> Runs( const std::vector<unsigned char>& seen );
}

#endif
