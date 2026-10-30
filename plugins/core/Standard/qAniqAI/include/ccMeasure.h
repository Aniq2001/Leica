#pragma once

// The "Measure" tab beside the assistant: distances, heights and areas clicked in the 3D view - no AI, no typing (the
// user, 30 Oct 2026: "very very useful for the user instead using AI"). Each one a line in the view with its value on
// it (in the group "Measurements" of the DB tree) and a row here; Save writes them all as a table Excel opens (CSV).

#include <ccPickingListener.h>

#include <CCGeom.h>

#include <QStringList>
#include <QWidget>

#include <vector>

class ccMainAppInterface;
class ccPolyline;
class QLabel;
class QListWidget;
class QPushButton;

class ccMeasurePanel : public QWidget, public ccPickingListener
{
	Q_OBJECT

public:
	explicit ccMeasurePanel( ccMainAppInterface* app, QWidget* parent = nullptr );
	~ccMeasurePanel() override;

	enum class Mode
	{
		Distance, //!< two points: the distance, flat and up
		Height,   //!< the ground, then the top: how high
		Area      //!< the corners, then Finish area: the area on the map and as drawn, the perimeter
	};
	void setMode( Mode mode );
	//! Clicking in the 3D view measures (the tab shown) or not (hidden)
	void setActive( bool on );
	//! The area's corners clicked so far closed into an area
	void finishArea();
	//! The last point clicked taken back
	void undoPoint();

	void onItemPicked( const PickedItem& pi ) override;
	//! (the test harness) a point clicked at real-world X Y Z on the entity 'on' (its shift used for the lines)
	void pickGlobal( const CCVector3d& point, ccHObject* on );

	//! The measurements so far, one line each (the list's text)
	QStringList results() const;
	//! All of them as a table (CSV, for Excel)
	bool saveCsv( const QString& path, QString& error ) const;

private:
	struct Result
	{
		QString                 kind; //!< "Distance", "Height", "Area"
		double                  value = 0.0, flat = 0.0, up = 0.0, surface = 0.0, perimeter = 0.0;
		std::vector<CCVector3d> points;
		QString                 text;
	};

	void addPoint( const CCVector3d& global );
	void done( Result r, std::vector<CCVector3d> drawn, bool closed ); // (a copy: the points being clicked are cleared first)
	void showLine( const std::vector<CCVector3d>& points, bool closed );
	ccHObject* group( bool make );
	void clearAll();
	void tell();
	void saveAsked();

	ccMainAppInterface*     m_app = nullptr;
	Mode                    m_mode = Mode::Distance;
	bool                    m_active = false, m_listening = false;
	std::vector<CCVector3d> m_points;           //!< the one being measured (real-world)
	CCVector3d              m_shift{ 0.0, 0.0, 0.0 };
	double                  m_scale = 1.0;
	unsigned                m_lineId = 0;      //!< its line being drawn
	unsigned                m_groupId = 0;     //!< "Measurements" in the DB tree
	std::vector<Result>     m_results;

	QPushButton* m_modeButtons[3] = { nullptr, nullptr, nullptr };
	QPushButton* m_finish = nullptr;
	QPushButton* m_undo   = nullptr;
	QLabel*      m_help   = nullptr;
	QLabel*      m_now    = nullptr;
	QListWidget* m_list   = nullptr;
};
