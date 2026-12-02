#pragma once

// The CAD engine (2 Dec 2026, the owner: "add CAD engine inside my cloud mapper"): a drawing of 3D lines with the editing a CAD
// program has - add, erase, move, rotate, move / insert / delete a corner, split, join, offset (parallel), trim / extend to another
// line, set the height - each one undoable and redoable, and snapping (end, middle, nearest, perpendicular, intersection, the scan's
// own points) with ortho and parallel locks. No screen code: the Review tab and the tools in the 3D view call it, and the
// outline's lines come in and go out through Drawing (ccAniqAIDlg.cpp: cadImport / cadExport). Plan geometry is X Y; Z follows.

#include <CCGeom.h>

#include <QString>

#include <functional>
#include <optional>
#include <vector>

namespace Cad
{
	using P3 = CCVector3d;

	//! One line of the drawing: an open or closed run of 3D corners on a layer
	struct Entity
	{
		unsigned                   id = 0;
		QString                    layer;           //!< ROOF_LINES, ROOF_STEPS, SIDES, FRAME, TOWERS, WINDOWS, DOORS, ARCHES, COLUMNS, USER...
		int                        group = 0;       //!< the building (its outline record's id) it belongs to
		std::vector<P3>            pts;
		bool                       closed = false;
		bool                       review = false;  //!< the outline's second look is unsure of it (NEEDS_REVIEW)
		bool                       userMade = false;
		std::vector<unsigned char> seen;            //!< per 0.25 m piece: a scan point within 0.3 m (1) or none (0); empty: not checked (solid)
	};

	//! What one command did to one entity: before (none: it was added) and after (none: it was erased)
	struct Change
	{
		unsigned               id = 0;
		size_t                 pos = 0;         //!< where in the drawing it stood (an erased one comes back to the same place)
		std::optional<Entity>  before, after;
	};
	using Transaction = std::vector<Change>;

	// ---- plan geometry (X Y; Z is carried along) ----
	//! The nearest point of the segment a-b to p (Z along it), and how far along it is (0-1)
	P3     closestOnSegment( const P3& a, const P3& b, const P3& p, double* along = nullptr );
	//! Where the lines a-b and c-d cross in plan (as lines, not segments): false when parallel. ta, tb: how far along each
	bool   intersectLines( const P3& a, const P3& b, const P3& c, const P3& d, P3& out, double* ta = nullptr, double* tb = nullptr );
	double planLength( const std::vector<P3>& pts, bool closed );

	//! The point on the line a-b nearest the cursor, held to a direction: ortho (90 degrees steps from 'from') / parallel to 'dir'
	P3 orthoPoint( const P3& from, const P3& cursor );
	P3 parallelPoint( const P3& from, const P3& cursor, const P3& dir );

	// ---- the drawing ----
	class Drawing
	{
	public:
		const std::vector<Entity>& entities() const { return m_entities; }
		const Entity*              find( unsigned id ) const;
		size_t                     size() const { return m_entities.size(); }
		//! An entity as the drawing is loaded with it: no undo step (the outline coming in)
		unsigned load( Entity e );
		void     clearHistory() { m_undo.clear(); m_redo.clear(); }

		// ---- the commands: each one step of undo; the new entities' ids (or the ones changed) back, empty when nothing was done ----
		unsigned              add( const QString& layer, int group, std::vector<P3> pts, bool closed = false );
		bool                  erase( const std::vector<unsigned>& ids );
		bool                  move( const std::vector<unsigned>& ids, const P3& delta );
		bool                  rotate( const std::vector<unsigned>& ids, const P3& centre, double radians );
		bool                  moveVertex( unsigned id, size_t index, const P3& to );
		bool                  insertVertex( unsigned id, const P3& at );               //!< on the nearest segment
		bool                  deleteVertex( unsigned id, size_t index );
		//! Split an open line at the point nearest 'at' into two (the first keeps the id): the second's id, 0 when it was not possible
		unsigned              split( unsigned id, const P3& at );
		//! Join two open lines whose nearest ends are within 'tol' (m): the first keeps the id and the second is gone
		bool                  join( unsigned a, unsigned b, double tol );
		//! A parallel copy 'distance' m to the left (positive) or right of the line in plan: the copy's id, 0 when not possible
		unsigned              offset( unsigned id, double distance );
		//! The end of 'id' (0: first corner, 1: last) taken to where its last segment, run on, crosses 'boundary': trims or extends
		bool                  trimExtend( unsigned id, int end, unsigned boundary );
		bool                  setHeight( const std::vector<unsigned>& ids, double z );

		bool canUndo() const { return !m_undo.empty(); }
		bool canRedo() const { return !m_redo.empty(); }
		bool undo();
		bool redo();
		size_t undoSteps() const { return m_undo.size(); }

	private:
		Entity* findMutable( unsigned id );
		bool    commit( Transaction t );
		static void apply( std::vector<Entity>& all, const Transaction& t, bool forward );

		std::vector<Entity>      m_entities;
		unsigned                 m_next = 1;
		std::vector<Transaction> m_undo, m_redo;
	};

	// ---- snapping ----
	enum SnapMode
	{
		SnapEnd          = 1,
		SnapMiddle       = 2,
		SnapNearest      = 4,
		SnapPerpendicular = 8,
		SnapIntersection = 16,
		SnapScan         = 32,
		SnapAll          = 63
	};
	struct Snap
	{
		bool     hit = false;
		P3       point;
		int      kind = 0;      //!< the SnapMode that won
		unsigned entity = 0;    //!< the entity it is on (0: the scan)
		size_t   index = 0;     //!< its corner / segment
	};
	//! The scan's nearest point to 'near' within 'radius' (m): out, true when found - given by the caller, which owns the scan
	using ScanProbe = std::function<bool( const P3& near, double radius, P3& out )>;

	//! The best snap for the cursor within 'tolerance' (m in plan): ends first, then middles, intersections, perpendicular
	//! (to the line from 'from', when given), nearest on a line, and last the scan's point. 'skip': an entity left out (the one being drawn)
	Snap snapAt( const Drawing& d, const P3& cursor, double tolerance, int modes, const P3* from = nullptr, const ScanProbe& scan = ScanProbe(), unsigned skip = 0 );

	//! The engine's own check: every command, undo and redo on a small drawing; one line per check, "ok ..." or "FAILED ..."
	std::vector<QString> selfTest();
}
