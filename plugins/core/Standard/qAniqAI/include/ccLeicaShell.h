#ifndef CC_LEICA_SHELL_HEADER
#define CC_LEICA_SHELL_HEADER

//##########################################################################
//#                                                                        #
//#                 LEICA CLOUD MAPPER PLUGIN: qAniqAI                     #
//#                                                                        #
//##########################################################################

#include <QObject>
#include <QPoint>
#include <QPointer>
#include <QStringList>

#include <CCGeom.h>

#include <functional>
#include <vector>

class ccMainAppInterface;
class ccAniqAIDlg;
class ccGLWindowInterface;
class ccHObject;
class ccPolyline;
class QAction;
class QCompleter;
class QFrame;
class QHBoxLayout;
class QLabel;
class QLineEdit;
class QPushButton;
class QStandardItemModel;
class QToolBar;

//! Leica Cloud Mapper's tidier window (28 Oct 2026: the user's choice of styles 6, 7 and 8):
//! - a Simple / Expert switch at the right of the menu bar: Simple shows one toolbar of the everyday tools (open, save,
//!   undo, the views, cut, measure, the AI), Expert every toolbar as before;
//! - a search box beside it: any menu entry by a word of its name (the entry runs), or Enter to ask the AI;
//! - a right-click menu in the 3D view (a right click without a drag: a right drag still pans): zoom here, top view,
//!   cut out this area (the building under the mouse, outlined with its size - measure first if you like, then keep
//!   inside or outside), cut out by hand (Leica's own cut tool, every button of it), measure, the building outlines,
//!   and a question to the AI about the point.
class LeicaShell : public QObject
{
	Q_OBJECT

public:
	LeicaShell( ccMainAppInterface* app, ccAniqAIDlg* ai, QAction* aiAction, QObject* parent );
	~LeicaShell() override;

	//! Puts the switch and the search box on the menu bar, the everyday toolbar in the window, and starts watching the
	//! 3D views for right clicks. Called once the main window has set itself up
	void install();

	//! (test harness, --cut-area) "Cut out this area" at a point of the view (X Y Z as shown) without the view: what the
	//! card would say and the outline's corners; with 'keep' "inside" / "outside", the cut made too
	Q_INVOKABLE QString testCutArea( double x, double y, double z, const QString& keep );
	//! (test harness, --test-search) what the tool search lists for this text: how many entries, and the first ones
	Q_INVOKABLE QString testSearch( const QString& text );

protected:
	bool eventFilter( QObject* watched, QEvent* event ) override;

private:
	void setExpert( bool expert, bool store );
	QToolBar* buildEssentials();
	void refreshSearch();
	void runSearch();
	//! Runs the search list's entry with this text (a menu entry, or one of the AI's jobs); false when there is none
	bool runTool( const QString& text );
	//! The search box empty and in use: the tools used last, in the list (the full list again as soon as a letter is typed)
	void showRecent();
	void showViewMenu( ccGLWindowInterface* win, QWidget* widget, const QPoint& local, const QPoint& global );
	bool pick( ccGLWindowInterface* win, QWidget* widget, const QPoint& local, CCVector3d& P ) const;
	ccHObject* entityAt( const CCVector3d& P ) const;
	//! The scan right-clicked selected, alone (Leica's tools and the AI work on the selection); 'then' runs once Leica has
	//! taken the new selection in (it does so a moment later)
	void selectOnly( ccHObject* entity, std::function<void()> then );
	QAction* mainAction( const char* objectName ) const;
	bool toolRunning() const;

	//! "Cut out this area": the building under the mouse found, outlined in the 3D view, and the card shown; 'add': one more
	//! building to the areas on the card (the right-click menu while the card is open)
	void cutThisArea( ccGLWindowInterface* win, QWidget* widget, const CCVector3d& P, bool add = false );
	//! The building under P (its roof's cells, outlined as the building outlines are), or a 20 m square round P on the
	//! ground: m_ring, m_ringZ, m_height, m_groundZ, m_found, m_targetID. False when there is nothing there
	bool findArea( ccHObject* entity, const CCVector3d& P );
	//! The card's table: what was found, its size, area and height (all the areas together)
	QString areaText() const;
	void showPreview();
	void clearArea();
	//! The areas cut ("inside": kept, "outside": taken out), or their outline kept as lines ("outline"); 'saveAs' (a format):
	//! the part kept saved too (the save window as for "save as ...")
	void applyCut( const QString& mode, const QString& saveAs = QString() );

	ccMainAppInterface* m_app = nullptr;
	QPointer<ccAniqAIDlg> m_ai;
	QPointer<QAction>     m_aiAction;
	QPointer<QToolBar>    m_essentials;
	QPointer<QLineEdit>   m_search;
	QCompleter*           m_completer = nullptr;
	QStandardItemModel*   m_tools     = nullptr;
	QPointer<QPushButton> m_simpleButton, m_expertButton;
	QPointer<QWidget>     m_corner;               //!< the search box and the switch, in the menu bar's right corner
	QHBoxLayout*          m_cornerRow  = nullptr;
	bool                  m_cornerCheck = false;  //!< a look at the corner is waiting (the view's buttons may have taken it)
	bool                  m_expert    = false;
	QString               m_lastTool;       //!< the entry run last, and when (one choice can send two signals)
	qint64                m_lastToolAt = 0;
	QStandardItemModel*   m_recent = nullptr; //!< the tools used last (qAniqAI/recentTools), shown while the box is empty

	// the right click in a 3D view: where it was pressed (a release there, not dragged, opens the menu)
	QPoint m_rightPress;
	bool   m_rightDown = false;

	// the area being cut ("Cut out this area")
	ccGLWindowInterface*        m_cutWin = nullptr;
	QPointer<QObject>           m_cutWinObj;
	QPointer<QFrame>            m_card;
	QLabel*                     m_cardText = nullptr;
	std::vector<ccPolyline*>    m_previews;
	unsigned                    m_targetID = 0;
	std::vector<CCVector2d>     m_ring;    //!< the area just found: its outline (the 3D view's coordinates, X Y)
	double                      m_ringZ = 0.0, m_height = 0.0, m_groundZ = 0.0;
	//! The areas on the card (one, or more added with the right-click menu)
	struct Area
	{
		std::vector<CCVector2d> ring;
		double                  top = 0.0, ground = 0.0, height = 0.0;
		QString                 found;
	};
	std::vector<Area>           m_areas;
	double                      m_unit  = 1.0; //!< a metre in the scan's units (a hundredth of a small model's size)
	QString                     m_found;   //!< what was found ("Building", "the area")
};

#endif
