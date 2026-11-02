#pragma once

// Leica Cloud Mapper AI plugin
// How the AI opens in Leica (the user, 2 Nov 2026: "list 5 style of assistant button ... like shopee agent", then "keep the
// old one and build everything but u can change it"): the docked panel as before, or a floating chat button, a round
// button with a greeting, a tab on the right edge, an "Ask AI" button in the toolbar, or a command bar (Ctrl+K - in every
// way). Chosen in the panel's Style menu, or by right-clicking the launcher

#include <QObject>
#include <QPointer>
#include <QRect>
#include <QString>

#include <functional>

class QAction;
class QDockWidget;
class QMainWindow;
class QMenu;
class QToolBar;
class QWidget;
class ccAniqAIDlg;

class AiLauncher : public QObject
{
public:
	enum Mode
	{
		Docked = 0,   //!< the panel on the right, opened by the AI button (as before)
		Floating = 1, //!< a round chat button over the 3D view's corner, the panel popping up over it (Shopee style)
		Greeting = 2, //!< the same, with a "Hi, I'm Leica AI" card and three quick jobs when Leica opens
		EdgeTab = 3,  //!< a red "AI ASSISTANT" tab on the right edge that slides the panel out
		AskAi = 4,    //!< an "Ask AI" button in the toolbar, its box and suggestions dropping down
		Command = 5,  //!< only the command bar (Ctrl+K) over the view
	};
	static int     ModeCount() { return 6; }
	static QString ModeName( int mode );
	static int     SavedMode();
	//! the six ways as checkable entries of 'menu' (the one in use ticked); 'chosen' gets the one picked
	static void    AddModeEntries( QMenu* menu, std::function<void( int )> chosen );

	AiLauncher( QMainWindow* window, ccAniqAIDlg* dialog );
	~AiLauncher() override;

	void setMode( int mode, bool store = true );
	int  mode() const { return m_mode; }
	//! an answer came while the panel was closed: the button's badge counts it
	void noteAnswer();
	//! the command bar over the view (Ctrl+K)
	void showCommandBar();
	//! the button or tab put away (its x, or its right-click menu) / back (the AI button in the toolbar)
	void hideLauncher();
	void unhide();

protected:
	bool eventFilter( QObject* watched, QEvent* event ) override;

private:
	QDockWidget* dock() const;
	bool         panelOpen() const;
	void         togglePanel();
	void         openPanel();
	void         ask( const QString& prompt );
	void         place();          //!< the launcher's windows where they belong over the view
	QRect        viewRect() const; //!< the 3D view's area, screen coordinates
	void         clear();          //!< the launcher's windows away
	void         modeMenuAt( const QPoint& global );
	void         showAskBox();     //!< Ask AI: the box under the toolbar button

	QMainWindow*         m_window = nullptr;
	ccAniqAIDlg*         m_dialog = nullptr;
	int                  m_mode   = Docked;
	int                  m_unread = 0;
	QPointer<QWidget>    m_button;   //!< the round chat button
	QPointer<QWidget>    m_card;     //!< the greeting
	QPointer<QWidget>    m_tab;      //!< the edge tab
	QPointer<QWidget>    m_peek;     //!< the strip left by the button put away
	QPointer<QWidget>    m_pill;     //!< Ask AI
	QAction*             m_pillAction = nullptr;
	QPointer<QToolBar>   m_pillBar;
	bool                 m_greeted = false;
	bool                 m_hidden  = false; //!< put away until the AI button in the toolbar is clicked
};
