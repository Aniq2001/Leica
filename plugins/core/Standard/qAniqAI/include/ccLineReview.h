#pragma once

// The "Review" tab beside the assistant (2 Dec 2026, the owner's pick: "start what you recommended"): the roof lines the 3D outline's
// second look is unsure of (NEEDS_REVIEW, drawn 0.4-1.4 m off their crease - hidden in their own group) one at a time:
// Show it (selected and zoomed to in the 3D view), then Keep it (it joins the roof lines, ticked) or Drop it (taken out). What is
// decided also reaches the outline kept for saving (the DXF, the 2D drawings, GIS), through the callback the assistant gives.

#include <CCGeom.h>

#include <QStringList>
#include <QWidget>

#include <functional>
#include <vector>

class ccMainAppInterface;
class ccHObject;
class ccPolyline;
class QLabel;
class QListWidget;
class QPushButton;

class ccReviewPanel : public QWidget
{
	Q_OBJECT

public:
	explicit ccReviewPanel( ccMainAppInterface* app, QWidget* parent = nullptr );

	//! Called when a line is decided: its corners in real-world X Y Z, and whether it is kept (else dropped)
	using Decided = std::function<void( const std::vector<CCVector3d>& global, bool keep )>;
	void setDecided( Decided decided ) { m_decided = std::move( decided ); }

	//! The lines to review now, found in the tree again (a polyline whose extended data say AR.status = NEEDS_REVIEW)
	void refresh();
	int  count() const;
	//! (the test harness) show / keep / drop the line at that row; false: no such row
	bool showRow( int row );
	bool decideRow( int row, bool keep );
	//! The rows' text, one per line
	QStringList rows() const;
	int         kept() const { return m_kept; }
	int         dropped() const { return m_dropped; }

protected:
	void showEvent( QShowEvent* event ) override;

private:
	ccPolyline* lineAt( int row ) const;
	void        decide( bool keep );
	void        select( int row );
	void        tell();

	ccMainAppInterface* m_app = nullptr;
	Decided             m_decided;
	std::vector<unsigned> m_ids; //!< the DB ids of the rows' lines
	int                 m_kept = 0, m_dropped = 0;

	QListWidget* m_list   = nullptr;
	QPushButton* m_keep   = nullptr;
	QPushButton* m_drop   = nullptr;
	QPushButton* m_keepAll = nullptr;
	QPushButton* m_dropAll = nullptr;
	QLabel*      m_now    = nullptr;
};
