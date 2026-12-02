#pragma once

// The "Edit" tab beside the assistant (2 Dec 2026, the owner: "go ahead build it"): the outline's 3D lines as a CAD drawing
// (ccCadEngine) that is edited by clicking in the 3D view - pick a line, move it, move a corner, draw a line, split, join, offset
// (parallel), trim / extend, erase - with snapping to the line ends, middles, crossings, perpendiculars and the scan's own
// points, ortho, and Undo / Redo. "Apply" puts the drawing back into the outline kept for saving: a DXF saved afterwards has it.

#include "ccCadEngine.h"

#include <ccPickingListener.h>

#include <QStringList>
#include <QWidget>

#include <functional>
#include <set>
#include <vector>

class ccMainAppInterface;
class ccHObject;
class QCheckBox;
class QComboBox;
class QLabel;
class QPushButton;

class ccCadPanel : public QWidget, public ccPickingListener
{
	Q_OBJECT

public:
	explicit ccCadPanel( ccMainAppInterface* app, QWidget* parent = nullptr );
	~ccCadPanel() override;

	//! What the assistant gives: the outline kept for saving into a drawing (its real-world coordinates and the view's shift and
	//! scale for drawing them; the tree's ids to hide while the drawing stands in for them), and the drawing back into it
	struct Source
	{
		CCVector3d            shift{ 0.0, 0.0, 0.0 };
		double                scale = 1.0;
		std::vector<unsigned> hide;
		bool                  ok = false;
		QString               why;
	};
	using Load  = std::function<Source( Cad::Drawing& )>;
	using Apply = std::function<QString( const Cad::Drawing& )>;
	void setCallbacks( Load load, Apply apply ) { m_load = std::move( load ); m_apply = std::move( apply ); }

	enum class Tool { Select, Draw, Move, Corner, Split, Join, Offset, Trim, Erase };
	void setTool( Tool tool );
	//! Clicking in the 3D view edits only while the tab is shown
	void setActive( bool on );

	//! Take the outline kept for saving into the drawing and show it (what "Load outline" does)
	bool loadOutline();
	//! Put the drawing back into the outline kept for saving
	QString apply();
	bool undo();
	bool redo();
	void finishLine();
	void eraseSelected();

	void onItemPicked( const PickedItem& pi ) override;
	//! (the test harness) a click at real-world X Y Z (the point on the scan or on a line)
	void pickGlobal( const CCVector3d& point );
	//! (the test harness) pick the n-th line of a layer by a click on its middle
	bool pickLine( const QString& layer, int n );
	bool setToolByName( const QString& name );

	Cad::Drawing&       drawing() { return m_drawing; }
	const Cad::Drawing& drawing() const { return m_drawing; }
	QString             status() const;
	std::vector<unsigned> selected() const { return std::vector<unsigned>( m_selected.begin(), m_selected.end() ); }

private:
	void       click( const CCVector3d& raw );
	Cad::Snap  snapped( const CCVector3d& raw, bool lineOnly = false );
	void       refreshView();
	void       preview();
	void       say( const QString& text );
	void       removeGroup();
	Cad::P3    lastPoint() const { return m_points.empty() ? Cad::P3( 0, 0, 0 ) : m_points.back(); }
	void       endTool();

	ccMainAppInterface* m_app = nullptr;
	Load                m_load;
	Apply               m_apply;
	Cad::Drawing        m_drawing;
	Source              m_source;
	Tool                m_tool = Tool::Select;
	bool                m_active = false, m_listening = false, m_loaded = false;
	std::set<unsigned>  m_selected;
	std::vector<Cad::P3> m_points;     //!< the clicks of the command being made (real-world)
	unsigned            m_pickedId = 0;//!< the line a two-click command started on
	size_t              m_pickedIndex = 0;
	unsigned            m_groupId = 0, m_previewId = 0;

	QPushButton* m_tools[9] = { nullptr };
	QPushButton* m_undoButton = nullptr;
	QPushButton* m_redoButton = nullptr;
	QPushButton* m_finish = nullptr;
	QCheckBox*   m_ortho = nullptr;
	QComboBox*   m_layer = nullptr;
	QLabel*      m_help = nullptr;
	QLabel*      m_now = nullptr;
};
