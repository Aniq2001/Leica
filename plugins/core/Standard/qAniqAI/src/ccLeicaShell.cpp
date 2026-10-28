//##########################################################################
//#                                                                        #
//#                 LEICA CLOUD MAPPER PLUGIN: qAniqAI                     #
//#                                                                        #
//##########################################################################

#include "ccLeicaShell.h"
#include "ccAiTheme.h"
#include "ccAniqAIDlg.h"
#include "ccBuildingOutlines.h"

// qCC
#include <ccGLWindowInterface.h>
#include <ccMainAppInterface.h>

// qCC_db
#include <ccGenericMesh.h>
#include <ccMesh.h>
#include <ccPointCloud.h>
#include <ccPolyline.h>

// Qt
#include <QAbstractItemView>
#include <QAction>
#include <QApplication>
#include <QButtonGroup>
#include <QCompleter>
#include <QDateTime>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QMainWindow>
#include <QMenu>
#include <QMenuBar>
#include <QMouseEvent>
#include <QPushButton>
#include <QRegularExpression>
#include <QSet>
#include <QSettings>
#include <QStandardItemModel>
#include <QStatusBar>
#include <QTimer>
#include <QToolBar>
#include <QVBoxLayout>

// system
#include <algorithm>
#include <cmath>
#include <functional>
#include <limits>
#include <memory>

namespace
{
	//! The 3D views (ccGLWindow, ccGLWindowStereo), told by their class name (FromQObject warns on anything else)
	bool isGLView( const QObject* o )
	{
		if ( !o ) return false;
		const char* cls = o->metaObject()->className();
		return qstrcmp( cls, "ccGLWindow" ) == 0 || qstrcmp( cls, "ccGLWindowStereo" ) == 0;
	}

	//! A menu entry's text as a tool's name: no "&", no "..."
	QString toolName( QString text )
	{
		text.remove( '&' );
		text = text.section( '\t', 0, 0 ).trimmed();
		while ( text.endsWith( '.' ) ) text.chop( 1 );
		return text.trimmed();
	}

	//! The points of a ring inside it (crossing number), X Y
	bool insideRing( const std::vector<CCVector2d>& ring, double x, double y )
	{
		bool in = false;
		for ( size_t i = 0, j = ring.size() - 1; i < ring.size(); j = i++ )
		{
			if ( ( ring[i].y > y ) != ( ring[j].y > y ) && x < ( ring[j].x - ring[i].x ) * ( y - ring[i].y ) / ( ring[j].y - ring[i].y ) + ring[i].x ) in = !in;
		}
		return in;
	}

	double ringArea( const std::vector<CCVector2d>& ring )
	{
		double a = 0.0;
		for ( size_t i = 0, j = ring.size() - 1; i < ring.size(); j = i++ ) a += ( ring[j].x * ring[i].y - ring[i].x * ring[j].y );
		return std::fabs( 0.5 * a );
	}

	constexpr const char* kExpertKey   = "qAniqAI/expertMode";
	constexpr const char* kToolbarsKey = "qAniqAI/expertToolbars";
}

LeicaShell::LeicaShell( ccMainAppInterface* app, ccAniqAIDlg* ai, QAction* aiAction, QObject* parent )
	: QObject( parent )
	, m_app( app )
	, m_ai( ai )
	, m_aiAction( aiAction )
{
	setObjectName( "LeicaShell" ); // (the test harness finds it by its name)
}

LeicaShell::~LeicaShell()
{
	if ( qApp ) qApp->removeEventFilter( this );
	clearArea();
}

QAction* LeicaShell::mainAction( const char* objectName ) const
{
	QMainWindow* window = m_app ? m_app->getMainWindow() : nullptr;
	return window ? window->findChild<QAction*>( QString::fromLatin1( objectName ) ) : nullptr;
}

bool LeicaShell::toolRunning() const
{
	// a tool over the 3D view (cut, pick points, cross section...) freezes the menus; a dialog is modal
	QMainWindow* window = m_app ? m_app->getMainWindow() : nullptr;
	return !window || ( window->menuBar() && !window->menuBar()->isEnabled() ) || QApplication::activeModalWidget();
}

void LeicaShell::install()
{
	QMainWindow* window = m_app ? m_app->getMainWindow() : nullptr;
	if ( !window || !window->menuBar() ) return; // (the test harness has no main window)
	const AiTheme::Theme& t = AiTheme::Current();

	// the everyday toolbar (shown in Simple)
	m_essentials = buildEssentials();
	window->addToolBar( Qt::TopToolBarArea, m_essentials );

	// the search box and the Simple / Expert switch, at the right of the menu bar
	QWidget*     corner = new QWidget( window->menuBar() );
	QHBoxLayout* row    = new QHBoxLayout( corner );
	row->setContentsMargins( 0, 2, 8, 2 );
	row->setSpacing( 8 );
	m_search = new QLineEdit( corner );
	m_search->setObjectName( "LeicaToolSearch" );
	m_search->setPlaceholderText( QStringLiteral( "Search for a tool, or press Enter to ask the AI" ) );
	m_search->setClearButtonEnabled( true );
	m_search->setMinimumWidth( 300 );
	m_search->installEventFilter( this );
	row->addWidget( m_search );
	m_simpleButton = new QPushButton( QStringLiteral( "Simple" ), corner );
	m_expertButton = new QPushButton( QStringLiteral( "Expert" ), corner );
	m_simpleButton->setObjectName( "LeicaModeSimple" );
	m_expertButton->setObjectName( "LeicaModeExpert" );
	QButtonGroup* group = new QButtonGroup( corner );
	for ( QPushButton* b : { m_simpleButton.data(), m_expertButton.data() } )
	{
		b->setCheckable( true );
		b->setCursor( Qt::PointingHandCursor );
		group->addButton( b );
	}
	m_simpleButton->setToolTip( QStringLiteral( "The everyday tools only: open, save, undo, the views, cut, measure and the AI" ) );
	m_expertButton->setToolTip( QStringLiteral( "Every toolbar, as before" ) );
	QHBoxLayout* pair = new QHBoxLayout;
	pair->setSpacing( 0 );
	pair->addWidget( m_simpleButton );
	pair->addWidget( m_expertButton );
	row->addLayout( pair );
	corner->setStyleSheet( QStringLiteral(
	    "QLineEdit#LeicaToolSearch { background: %1; color: %2; border: 1px solid %3; border-radius: 5px; padding: 2px 8px; }"
	    "QLineEdit#LeicaToolSearch:focus { border-color: %4; }"
	    "QPushButton { background: %5; color: %2; border: 1px solid %3; padding: 2px 12px; }"
	    "QPushButton:checked { background: %4; color: %6; border-color: %4; }"
	    "QPushButton#LeicaModeSimple { border-top-left-radius: 5px; border-bottom-left-radius: 5px; }"
	    "QPushButton#LeicaModeExpert { border-top-right-radius: 5px; border-bottom-right-radius: 5px; border-left: none; }" )
	                          .arg( t.input, t.text, t.line, t.accent, t.cardAlt, t.onAccent ) );
	// (the 3D view's own buttons, when it already fills the window: kept, beside the switch - see eventFilter)
	if ( QWidget* other = window->menuBar()->cornerWidget( Qt::TopRightCorner ) )
	{
		row->addWidget( other );
		other->show();
	}
	window->menuBar()->setCornerWidget( corner, Qt::TopRightCorner );
	corner->show();
	m_corner    = corner;
	m_cornerRow = row;
	connect( m_simpleButton, &QPushButton::clicked, this, [this]() { setExpert( false, true ); } );
	connect( m_expertButton, &QPushButton::clicked, this, [this]() { setExpert( true, true ); } );

	// the search: every menu entry (and the AI's everyday jobs), by any word of its name or its menu
	m_tools     = new QStandardItemModel( this );
	m_completer = new QCompleter( m_tools, this );
	m_completer->setCaseSensitivity( Qt::CaseInsensitive );
	m_completer->setFilterMode( Qt::MatchContains );
	m_completer->setCompletionMode( QCompleter::PopupCompletion );
	m_completer->setMaxVisibleItems( 14 );
	m_search->setCompleter( m_completer );
	// (a click on the list, or Enter on it: both may come for one choice, the tool runs once)
	connect( m_completer, QOverload<const QString&>::of( &QCompleter::activated ), this, [this]( const QString& text ) { runTool( text ); } );
	connect( m_search, &QLineEdit::returnPressed, this, &LeicaShell::runSearch );

	// Simple or Expert, as last time (Simple the first time)
	QSettings settings;
	setExpert( settings.value( kExpertKey, false ).toBool(), false );

	// right clicks in the 3D views
	qApp->installEventFilter( this );
}

QToolBar* LeicaShell::buildEssentials()
{
	QMainWindow* window = m_app->getMainWindow();
	QToolBar*    bar    = new QToolBar( QStringLiteral( "Leica: everyday tools" ), window );
	bar->setObjectName( "LeicaEssentialsToolbar" );
	bar->setIconSize( window->iconSize() );
	auto add = [&]( const char* name )
	{
		if ( QAction* a = mainAction( name ) ) bar->addAction( a );
	};
	add( "actionOpen" );
	add( "actionSave" );
	if ( m_ai )
	{
		QAction* undo = bar->addAction( QStringLiteral( "↶ Undo" ) );
		undo->setToolTip( QStringLiteral( "Undo the last change (Ctrl+Z)" ) );
		connect( undo, &QAction::triggered, m_ai, &ccAniqAIDlg::onUndo );
	}
	bar->addSeparator();
	add( "actionSetViewTop" );
	add( "actionSetViewIso1" );
	add( "actionGlobalZoom" );
	bar->addSeparator();
	add( "actionSegment" );
	add( "actionPointPicking" );
	bar->addSeparator();
	if ( m_aiAction ) bar->addAction( m_aiAction );
	return bar;
}

void LeicaShell::setExpert( bool expert, bool store )
{
	QMainWindow* window = m_app ? m_app->getMainWindow() : nullptr;
	if ( !window ) return;
	QSettings settings;
	QList<QToolBar*> bars;
	for ( QToolBar* bar : window->findChildren<QToolBar*>( QString(), Qt::FindDirectChildrenOnly ) )
		if ( bar != m_essentials ) bars << bar;
	if ( !expert )
	{
		// the toolbars Expert shows: the ones shown now, when coming from Expert (or the first time)
		if ( m_expert || !settings.contains( kToolbarsKey ) )
		{
			QStringList shown;
			for ( QToolBar* bar : bars )
				if ( bar->isVisible() || ( !store && !bar->isHidden() ) ) shown << bar->objectName();
			if ( !shown.isEmpty() ) settings.setValue( kToolbarsKey, shown );
		}
		for ( QToolBar* bar : bars ) bar->hide();
		if ( m_essentials ) m_essentials->show();
	}
	else
	{
		const QStringList shown = settings.value( kToolbarsKey ).toStringList();
		for ( QToolBar* bar : bars )
			if ( shown.isEmpty() || shown.contains( bar->objectName() ) ) bar->show();
		if ( m_essentials ) m_essentials->hide();
	}
	m_expert = expert;
	if ( m_simpleButton ) m_simpleButton->setChecked( !expert );
	if ( m_expertButton ) m_expertButton->setChecked( expert );
	if ( store ) settings.setValue( kExpertKey, expert );
}

void LeicaShell::refreshSearch()
{
	QMainWindow* window = m_app ? m_app->getMainWindow() : nullptr;
	if ( !window || !m_tools ) return;
	m_tools->clear();
	QSet<QAction*> seen;
	std::function<void( const QList<QAction*>&, const QString& )> walk = [&]( const QList<QAction*>& actions, const QString& path )
	{
		for ( QAction* a : actions )
		{
			if ( a->isSeparator() || !a->isVisible() ) continue;
			const QString name = toolName( a->text() );
			if ( name.isEmpty() ) continue;
			if ( a->menu() )
			{
				walk( a->menu()->actions(), path + QStringLiteral( " > " ) + name );
				continue;
			}
			if ( seen.contains( a ) ) continue;
			seen.insert( a );
			QStandardItem* item = new QStandardItem( a->icon(), QStringLiteral( "%1     %2" ).arg( name, path ) );
			item->setData( QVariant::fromValue<QObject*>( a ), Qt::UserRole );
			item->setToolTip( a->toolTip() );
			m_tools->appendRow( item );
		}
	};
	for ( QAction* top : window->menuBar()->actions() )
		if ( top->menu() ) walk( top->menu()->actions(), toolName( top->text() ) );
	// and the toolbars' buttons that are in no menu (Top View, the other standard views, plugins' own buttons), hidden
	// toolbars too (Simple hides them; Test 30: "top view" found nothing)
	for ( QToolBar* bar : window->findChildren<QToolBar*>() )
	{
		if ( bar == m_essentials ) continue;
		walk( bar->actions(), toolName( bar->windowTitle() ) );
	}
	// the AI's everyday jobs
	if ( m_ai )
		for ( const auto& job : ccAniqAIDlg::standardQuickPrompts() )
		{
			QStandardItem* item = new QStandardItem( m_aiAction ? m_aiAction->icon() : QIcon(), QStringLiteral( "%1     AI" ).arg( job.first ) );
			item->setData( job.second, Qt::UserRole + 1 );
			m_tools->appendRow( item );
		}
}

bool LeicaShell::runTool( const QString& text )
{
	if ( !m_tools || !m_search ) return false;
	const QList<QStandardItem*> found = m_tools->findItems( text, Qt::MatchExactly );
	if ( found.isEmpty() ) return false;
	QTimer::singleShot( 0, m_search, [this]() { if ( m_search ) { m_search->clear(); m_search->clearFocus(); } } );
	// (the second signal of the same choice)
	const qint64 now = QDateTime::currentMSecsSinceEpoch();
	if ( text == m_lastTool && now - m_lastToolAt < 800 ) return true;
	m_lastTool   = text;
	m_lastToolAt = now;
	QStandardItem* item = found.first();
	if ( QAction* action = qobject_cast<QAction*>( item->data( Qt::UserRole ).value<QObject*>() ) )
	{
		if ( action->isEnabled() ) action->trigger();
		else if ( m_app && m_app->getMainWindow() && m_app->getMainWindow()->statusBar() )
			m_app->getMainWindow()->statusBar()->showMessage( QStringLiteral( "\"%1\" can't be used now: select what it works on first" ).arg( toolName( action->text() ) ), 8000 );
	}
	else if ( m_ai )
	{
		const QString prompt = item->data( Qt::UserRole + 1 ).toString();
		if ( !prompt.isEmpty() ) m_ai->ask( prompt, true );
	}
	return true;
}

void LeicaShell::runSearch()
{
	if ( !m_search ) return;
	const QString text = m_search->text().trimmed();
	if ( text.isEmpty() ) return;
	// an entry of the list (chosen in it, or typed in full), or the only one that fits, runs; anything else asks the AI
	if ( runTool( m_search->text() ) ) return;
	if ( m_completer && m_completer->completionCount() == 1 && m_completer->setCurrentRow( 0 ) && runTool( m_completer->currentCompletion() ) ) return;
	if ( text == m_lastTool && QDateTime::currentMSecsSinceEpoch() - m_lastToolAt < 800 ) return;
	m_search->clear();
	m_search->clearFocus();
	if ( m_ai ) m_ai->ask( text, true );
}

bool LeicaShell::eventFilter( QObject* watched, QEvent* event )
{
	const QEvent::Type type = event->type();
	if ( type == QEvent::FocusIn && watched == m_search.data() ) refreshSearch();
	// the 3D view filling the window puts its own buttons (minimise, restore, close) in the menu bar's right corner, in
	// place of the search box and the switch (28 Oct, first take of Test 30): they are taken into the corner beside them
	if ( ( type == QEvent::ChildAdded || type == QEvent::LayoutRequest ) && m_corner && !m_cornerCheck && m_app && m_app->getMainWindow()
	     && watched == m_app->getMainWindow()->menuBar() )
	{
		m_cornerCheck = true;
		QTimer::singleShot( 0, this, [this]()
		{
			m_cornerCheck = false;
			QMenuBar* bar = m_app && m_app->getMainWindow() ? m_app->getMainWindow()->menuBar() : nullptr;
			if ( !bar || !m_corner || !m_cornerRow ) return;
			QWidget* other = bar->cornerWidget( Qt::TopRightCorner );
			if ( other == m_corner ) return;
			if ( other )
			{
				m_cornerRow->addWidget( other ); // (the view's own code takes them back out when it stops filling the window)
				other->show();
			}
			bar->setCornerWidget( m_corner, Qt::TopRightCorner );
			m_corner->show();
		} );
	}
	// a tool over the 3D view greys the menus and Leica's toolbars: the everyday toolbar too
	if ( type == QEvent::EnabledChange && m_essentials && m_app && m_app->getMainWindow() && watched == m_app->getMainWindow()->menuBar() )
		m_essentials->setEnabled( m_app->getMainWindow()->menuBar()->isEnabled() );
	if ( ( type == QEvent::MouseButtonPress || type == QEvent::MouseButtonRelease ) && isGLView( watched ) )
	{
		const QMouseEvent* mouse = static_cast<const QMouseEvent*>( event );
		if ( mouse->button() == Qt::RightButton )
		{
			if ( type == QEvent::MouseButtonPress )
			{
				m_rightPress = mouse->pos();
				m_rightDown  = !toolRunning();
			}
			else if ( m_rightDown )
			{
				m_rightDown = false;
				// a click, not a drag (a right drag pans the view)
				if ( ( mouse->pos() - m_rightPress ).manhattanLength() <= 4 && !toolRunning() )
				{
					ccGLWindowInterface* win = ccGLWindowInterface::FromQObject( watched );
					QWidget* widget = qobject_cast<QWidget*>( watched );
					const QPoint local = mouse->pos();
					const QPoint global = mouse->globalPosition().toPoint();
					if ( win ) QTimer::singleShot( 0, this, [this, win, widget, local, global]() { showViewMenu( win, widget, local, global ); } );
				}
			}
		}
	}
	return QObject::eventFilter( watched, event );
}

bool LeicaShell::pick( ccGLWindowInterface* win, QWidget*, const QPoint& local, CCVector3d& P ) const
{
	if ( !win ) return false;
	// (the view's "3D position under the mouse", as a double click uses it for the pivot: protected, so reached through a
	// class that makes it public - legal C++, nothing copied)
	struct Access : ccGLWindowInterface
	{
		using ccGLWindowInterface::getClick3DPos;
	};
	bool ( ccGLWindowInterface::*click3D )( int, int, CCVector3d&, bool ) = &Access::getClick3DPos;
	const qreal ratio = win->getDevicePixelRatio();
	return ( win->*click3D )( static_cast<int>( local.x() * ratio ), static_cast<int>( local.y() * ratio ), P, false );
}

ccHObject* LeicaShell::entityAt( const CCVector3d& P ) const
{
	// the biggest cloud or mesh shown whose box holds the point (in plan)
	ccHObject* root = m_app ? m_app->dbRootObject() : nullptr;
	if ( !root ) return nullptr;
	ccHObject::Container all;
	root->filterChildren( all, true, CC_TYPES::POINT_CLOUD, false );
	root->filterChildren( all, true, CC_TYPES::MESH, true );
	ccHObject* best = nullptr;
	unsigned   most = 0;
	for ( ccHObject* o : all )
	{
		if ( !o->isEnabled() || !o->isBranchEnabled() ) continue;
		const ccHObject* parent = o->getParent();
		if ( o->isA( CC_TYPES::POINT_CLOUD ) && parent && parent->isKindOf( CC_TYPES::MESH ) ) continue; // (a mesh's vertices)
		const ccBBox box = o->getOwnBB();
		if ( !box.isValid() ) continue;
		const double m = 0.5;
		if ( P.x < box.minCorner().x - m || P.x > box.maxCorner().x + m || P.y < box.minCorner().y - m || P.y > box.maxCorner().y + m ) continue;
		const unsigned size = o->isKindOf( CC_TYPES::MESH ) ? static_cast<ccGenericMesh*>( o )->getAssociatedCloud()->size()
		                                                    : static_cast<ccGenericPointCloud*>( o )->size();
		if ( size > most ) { most = size; best = o; }
	}
	return best;
}

void LeicaShell::selectOnly( ccHObject* entity, std::function<void()> then )
{
	// (kept as it is when the scan is selected already, with others or not: the user chose those)
	const auto isSelected = [this, entity]()
	{
		const ccHObject::Container& selected = m_app->getSelectedEntities();
		return std::find( selected.begin(), selected.end(), entity ) != selected.end();
	};
	if ( !entity || !m_app || isSelected() )
	{
		if ( then ) then();
		return;
	}
	const ccHObject::Container selected = m_app->getSelectedEntities();
	for ( ccHObject* o : selected ) m_app->setSelectedInDB( o, false );
	m_app->setSelectedInDB( entity, true );
	if ( !then ) return;
	// Leica takes the new selection in a moment later (a queued signal): a tool started at once still saw nothing selected
	// and did not open (28 Oct, Test 30: "Cut out by hand" left the scissors to be pressed). Up to 1.5 s, then it runs anyway
	QTimer* wait = new QTimer( this );
	auto tries = std::make_shared<int>( 0 );
	connect( wait, &QTimer::timeout, this, [wait, tries, isSelected, then]()
	{
		if ( !isSelected() && ++*tries < 50 ) return;
		wait->stop();
		wait->deleteLater();
		then();
	} );
	wait->start( 30 );
}

void LeicaShell::showViewMenu( ccGLWindowInterface* win, QWidget* widget, const QPoint& local, const QPoint& global )
{
	if ( !win || toolRunning() ) return;
	CCVector3d P;
	const bool hit = pick( win, widget, local, P );
	ccHObject* entity = hit ? entityAt( P ) : nullptr;

	QMenu menu( widget );
	QAction* zoom = menu.addAction( QStringLiteral( "Zoom here" ) );
	zoom->setEnabled( hit );
	QAction* top = menu.addAction( QStringLiteral( "Top view" ) );
	if ( QAction* a = mainAction( "actionSetViewTop" ) ) top->setIcon( a->icon() );
	menu.addSeparator();
	QAction* cutArea = menu.addAction( QStringLiteral( "Cut out this area" ) );
	cutArea->setToolTip( QStringLiteral( "The building under the mouse: its size first, measure if you like, then keep inside or outside" ) );
	cutArea->setEnabled( hit && entity );
	QAction* cutHand = menu.addAction( QStringLiteral( "Cut out by hand" ) );
	cutHand->setToolTip( QStringLiteral( "Leica's cut tool (the scissors, T): draw the area yourself" ) );
	if ( QAction* a = mainAction( "actionSegment" ) ) { cutHand->setIcon( a->icon() ); cutArea->setIcon( a->icon() ); }
	QAction* measure = menu.addAction( QStringLiteral( "Measure" ) );
	if ( QAction* a = mainAction( "actionPointPicking" ) ) measure->setIcon( a->icon() );
	menu.addSeparator();
	QAction* outline = menu.addAction( QStringLiteral( "Outline the buildings" ) );
	QAction* askAI   = menu.addAction( QStringLiteral( "Ask the AI about this" ) );
	if ( m_aiAction ) { askAI->setIcon( m_aiAction->icon() ); outline->setIcon( m_aiAction->icon() ); }
	outline->setEnabled( m_ai );
	askAI->setEnabled( m_ai );
	menu.setToolTipsVisible( true );

	QAction* chosen = menu.exec( global );
	if ( !chosen ) return;
	if ( chosen == zoom )
	{
		// centred on the point, 3 times closer than now (a fixed 40 m was far too close on a big building, Test 30)
		const double across = win->computeActualPixelSize() * std::max( 1, win->glWidth() );
		const double half   = across > 0.0 ? across / 6.0 : 20.0;
		ccBBox box( CCVector3( static_cast<PointCoordinateType>( P.x - half ), static_cast<PointCoordinateType>( P.y - half ), static_cast<PointCoordinateType>( P.z - half ) ),
		            CCVector3( static_cast<PointCoordinateType>( P.x + half ), static_cast<PointCoordinateType>( P.y + half ), static_cast<PointCoordinateType>( P.z + half ) ), true );
		win->setPivotPoint( P, true, false );
		win->updateConstellationCenterAndZoom( &box );
		win->redraw();
	}
	else if ( chosen == top )
	{
		if ( QAction* a = mainAction( "actionSetViewTop" ) ) a->trigger();
	}
	else if ( chosen == cutArea )
	{
		cutThisArea( win, widget, P );
	}
	else if ( chosen == cutHand )
	{
		// the scan under the mouse selected, then Leica's own cut tool, with every button it has
		selectOnly( entity, [this]() { if ( QAction* a = mainAction( "actionSegment" ) ) a->trigger(); } );
	}
	else if ( chosen == measure )
	{
		selectOnly( entity, [this]() { if ( QAction* a = mainAction( "actionPointPicking" ) ) a->trigger(); } );
	}
	else if ( chosen == outline && m_ai )
	{
		selectOnly( entity, [this]() { if ( m_ai ) m_ai->ask( QStringLiteral( "get the building outlines" ), true ); } );
	}
	else if ( chosen == askAI && m_ai )
	{
		CCVector3d G = P;
		if ( ccGenericPointCloud* c = entity ? ( entity->isKindOf( CC_TYPES::MESH ) ? static_cast<ccGenericMesh*>( entity )->getAssociatedCloud()
		                                                                          : static_cast<ccGenericPointCloud*>( entity ) )
		                                     : nullptr )
			G = c->toGlobal3d( P );
		const QString about = hit ? QStringLiteral( "About the point at X %1, Y %2, Z %3: " ).arg( G.x, 0, 'f', 2 ).arg( G.y, 0, 'f', 2 ).arg( G.z, 0, 'f', 2 ) : QString();
		selectOnly( entity, [this, about]() { if ( m_ai ) m_ai->ask( about, false ); } );
	}
}

bool LeicaShell::findArea( ccHObject* entity, const CCVector3d& P )
{
	m_ring.clear();
	if ( !entity ) return false;
	ccGenericPointCloud* cloud = entity->isKindOf( CC_TYPES::MESH ) ? static_cast<ccGenericMesh*>( entity )->getAssociatedCloud()
	                                                                 : static_cast<ccGenericPointCloud*>( entity );
	if ( !cloud || cloud->size() == 0 ) return false;
	QApplication::setOverrideCursor( Qt::WaitCursor );
	struct RestoreCursor { ~RestoreCursor() { QApplication::restoreOverrideCursor(); } } restoreCursor;

	// the distances below are metres; a model in units of its own (a 3D model from photos, 1 unit across) is under 20
	// across: everything is scaled to it, a hundredth of its size for a metre (28 Oct: the user's model.obj got a 20 m
	// square over all of it - "all of model is inside the line")
	const ccBBox own = entity->getOwnBB();
	const double across = own.isValid() ? std::max( own.maxCorner().x - own.minCorner().x, own.maxCorner().y - own.minCorner().y ) : 0.0;
	const double u = ( across > 0.0 && across < 20.0 ) ? across / 100.0 : 1.0;
	m_unit = u;

	// the points round P (in plan) on a grid of their tops: 50 m round it first, then 100 and 200 m while the roof under the
	// mouse runs off the grid (a long building clicked at one end)
	unsigned near = 0;
	for ( unsigned i = 0; i < cloud->size(); ++i )
	{
		const CCVector3* Q = cloud->getPoint( i );
		if ( std::fabs( Q->x - P.x ) <= 50.0 * u && std::fabs( Q->y - P.y ) <= 50.0 * u ) ++near;
	}
	double cs0 = std::sqrt( 1.0e4 / std::max( 1u, near ) * 3.0 ); // (about three points a cell, in metres)
	cs0        = u * std::min( 2.0, std::max( 0.25, std::round( cs0 / 0.05 ) * 0.05 ) );
	const float NaN = std::numeric_limits<float>::quiet_NaN();
	std::vector<float> top, regionTops;
	double cs = cs0, ox = 0.0, oy = 0.0, ground = 0.0;
	int    cols = 0, rows = 0;
	bool   onBuilding = false;
	for ( double R = 50.0 * u; R <= 200.0 * u * 1.0001; R *= 2.0 )
	{
		cs   = std::max( cs0, u * std::ceil( 2.0 * R / u / 1600.0 / 0.05 ) * 0.05 ); // (at most 1,600 cells across)
		cols = static_cast<int>( std::ceil( 2.0 * R / cs ) ) + 1;
		rows = cols;
		ox   = P.x - R;
		oy   = P.y - R;
		top.assign( static_cast<size_t>( cols ) * rows, NaN );
		for ( unsigned i = 0; i < cloud->size(); ++i )
		{
			const CCVector3* Q = cloud->getPoint( i );
			const int cx = static_cast<int>( std::floor( ( Q->x - ox ) / cs ) ), cy = static_cast<int>( std::floor( ( Q->y - oy ) / cs ) );
			if ( cx < 0 || cy < 0 || cx >= cols || cy >= rows ) continue;
			float& z = top[static_cast<size_t>( cy ) * cols + cx];
			if ( std::isnan( z ) || Q->z > z ) z = Q->z;
		}
		if ( R < 51.0 * u )
		{
			// the ground near P: the lowest tops round it
			std::vector<float> tops;
			for ( float z : top ) if ( !std::isnan( z ) ) tops.push_back( z );
			if ( tops.size() < 10 ) return false;
			std::nth_element( tops.begin(), tops.begin() + static_cast<long>( tops.size() / 20 ), tops.end() );
			ground = tops[tops.size() / 20];
		}
		m_ring.clear();
		regionTops.clear();
		bool offGrid = false;

		// roofs: the cells flat enough (as the building outlines find them - a tree's crown is rough)
		const std::vector<float> rough = BuildingOutlines::Roughness( top, cols, rows, cs );
		size_t roughCells = 0, greenCells = 0;
		const std::vector<unsigned char> flat = BuildingOutlines::Classify( top, rough, std::vector<float>(), 0.3 * u, 0.1, roughCells, greenCells );
		auto roof = [&]( size_t c ) { return !std::isnan( top[c] ) && top[c] >= ground + 2.0 * u && c < flat.size() && flat[c]; };

		// the cell under the mouse (or the nearest roof cell, or the nearest one with points)
		int sx = static_cast<int>( ( P.x - ox ) / cs ), sy = static_cast<int>( ( P.y - oy ) / cs );
		for ( int pass = 0; pass < 2; ++pass )
		{
			const size_t c0 = static_cast<size_t>( sy ) * cols + sx;
			if ( pass == 0 ? roof( c0 ) : !std::isnan( top[c0] ) ) break;
			bool found = false;
			for ( int r = 1; r <= 4 && !found; ++r )
				for ( int dy = -r; dy <= r && !found; ++dy )
					for ( int dx = -r; dx <= r && !found; ++dx )
					{
						const int x = sx + dx, y = sy + dy;
						if ( x < 0 || y < 0 || x >= cols || y >= rows ) continue;
						const size_t c = static_cast<size_t>( y ) * cols + x;
						if ( pass == 0 ? roof( c ) : !std::isnan( top[c] ) ) { sx = x; sy = y; found = true; }
					}
			if ( found ) break;
		}
		const size_t start = static_cast<size_t>( sy ) * cols + sx;
		onBuilding = roof( start );
		if ( onBuilding )
		{
			// the roof under the mouse: the cells joined to it, 2 m or more above the ground, with no step of over 2.5 m
			std::vector<unsigned char> region( top.size(), 0 );
			std::vector<size_t> stack{ start };
			region[start] = 1;
			while ( !stack.empty() )
			{
				const size_t c = stack.back();
				stack.pop_back();
				regionTops.push_back( top[c] );
				const int x = static_cast<int>( c % cols ), y = static_cast<int>( c / cols );
				if ( x == 0 || y == 0 || x == cols - 1 || y == rows - 1 ) offGrid = true;
				const int nx[4] = { x - 1, x + 1, x, x }, ny[4] = { y, y, y - 1, y + 1 };
				for ( int k = 0; k < 4; ++k )
				{
					if ( nx[k] < 0 || ny[k] < 0 || nx[k] >= cols || ny[k] >= rows ) continue;
					const size_t n = static_cast<size_t>( ny[k] ) * cols + nx[k];
					if ( region[n] || !roof( n ) || std::fabs( top[n] - top[c] ) > 2.5 * u ) continue;
					region[n] = 1;
					stack.push_back( n );
				}
			}
			// its outline as the building outlines draw it (straight sides, square corners where it is square)
			BuildingOutlines::Params prm;
			prm.cellSize      = cs;
			prm.unit          = u;
			prm.closeCells    = std::max( 1, static_cast<int>( std::lround( 0.5 * u / cs ) ) );
			prm.openCells     = 1;
			prm.smoothing     = 2;
			prm.minArea       = 4.0 * u * u;
			prm.holeArea      = 1.0e9; // (the whole roof: no courtyards cut out)
			prm.splitByHeight = false;
			prm.square        = true;
			prm.rightAngles   = true;
			std::vector<int> labels;
			BuildingOutlines::Stats stats;
			std::vector<BuildingOutlines::Building> found = BuildingOutlines::Extract( region, top, cols, rows, ox, oy, prm, labels, stats );
			// (the one under the mouse; else the biggest)
			const int want = labels.size() == top.size() ? labels[start] : 0;
			const BuildingOutlines::Building* best = nullptr;
			for ( const BuildingOutlines::Building& b : found )
			{
				if ( b.outer.size() < 3 ) continue;
				if ( want > 0 && b.label == want ) { best = &b; break; }
				if ( !best || b.area > best->area ) best = &b;
			}
			if ( best )
				for ( const BuildingOutlines::Point& p : best->outer ) m_ring.push_back( CCVector2d( p.x, p.y ) );
			if ( m_ring.size() > 40 )
			{
				// a ragged outline (a roof the squaring could not make sense of): the building's hull, a line round all of it
				std::vector<CCVector2d> pts( m_ring );
				std::sort( pts.begin(), pts.end(), []( const CCVector2d& a, const CCVector2d& b ) { return a.x < b.x || ( a.x == b.x && a.y < b.y ); } );
				auto cross = []( const CCVector2d& o, const CCVector2d& a, const CCVector2d& b ) { return ( a.x - o.x ) * ( b.y - o.y ) - ( a.y - o.y ) * ( b.x - o.x ); };
				std::vector<CCVector2d> hull( 2 * pts.size() );
				size_t k = 0;
				for ( size_t i = 0; i < pts.size(); ++i )
				{
					while ( k >= 2 && cross( hull[k - 2], hull[k - 1], pts[i] ) <= 0 ) --k;
					hull[k++] = pts[i];
				}
				for ( size_t i = pts.size() - 1, t = k + 1; i > 0; --i )
				{
					while ( k >= t && cross( hull[k - 2], hull[k - 1], pts[i - 1] ) <= 0 ) --k;
					hull[k++] = pts[i - 1];
				}
				hull.resize( k > 1 ? k - 1 : k );
				if ( hull.size() >= 3 ) m_ring.swap( hull );
			}
			m_found = QStringLiteral( "Building" );
		}
		if ( !offGrid || R >= 199.0 * u ) break;
	}
	if ( m_ring.size() < 3 )
	{
		// the ground, or nothing squared: a 20 m square round the point
		const double h = 10.0 * u;
		m_ring = { CCVector2d( P.x - h, P.y - h ), CCVector2d( P.x + h, P.y - h ), CCVector2d( P.x + h, P.y + h ), CCVector2d( P.x - h, P.y + h ) };
		m_found = onBuilding ? QStringLiteral( "The area round the point" ) : QStringLiteral( "The ground round the point" );
		regionTops.clear();
		for ( size_t c = 0; c < top.size(); ++c )
		{
			const int x = static_cast<int>( c % cols ), y = static_cast<int>( c / cols );
			const double X = ox + ( x + 0.5 ) * cs, Y = oy + ( y + 0.5 ) * cs;
			if ( !std::isnan( top[c] ) && std::fabs( X - P.x ) <= h && std::fabs( Y - P.y ) <= h ) regionTops.push_back( top[c] );
		}
	}
	double highest = P.z;
	if ( !regionTops.empty() )
	{
		std::nth_element( regionTops.begin(), regionTops.begin() + static_cast<long>( 0.95 * ( regionTops.size() - 1 ) ), regionTops.end() );
		highest = regionTops[static_cast<size_t>( 0.95 * ( regionTops.size() - 1 ) )];
	}
	m_height   = std::max( 0.0, highest - ground );
	m_ringZ    = highest + 0.3 * u;
	m_targetID = entity->getUniqueID();
	return m_ring.size() >= 3;
}

QString LeicaShell::areaText() const
{
	BuildingOutlines::Ring ring, rect;
	for ( const CCVector2d& p : m_ring ) ring.push_back( { p.x, p.y } );
	double a = 0.0, b = 0.0;
	if ( BuildingOutlines::BoundingRectangle( ring, rect ) && rect.size() == 4 )
	{
		a = std::hypot( rect[1].x - rect[0].x, rect[1].y - rect[0].y );
		b = std::hypot( rect[2].x - rect[1].x, rect[2].y - rect[1].y );
	}
	const QLocale english( QLocale::English );
	return QStringLiteral( "<table cellspacing='3'>"
	                       "<tr><td>Found</td><td align='right'><b>%1</b></td></tr>"
	                       "<tr><td>Size</td><td align='right'><b>%2 x %3 m</b></td></tr>"
	                       "<tr><td>Area</td><td align='right'><b>%4 m&sup2;</b></td></tr>"
	                       "<tr><td>Height</td><td align='right'><b>%5 m</b></td></tr></table>" )
	    .arg( m_found )
	    .arg( std::max( a, b ), 0, 'f', std::max( a, b ) < 2.0 ? 2 : 1 ).arg( std::min( a, b ), 0, 'f', std::max( a, b ) < 2.0 ? 2 : 1 )
	    .arg( english.toString( ringArea( m_ring ), 'f', ringArea( m_ring ) < 1.0 ? 3 : ringArea( m_ring ) < 10.0 ? 1 : 0 ) )
	    .arg( m_height, 0, 'f', 1 );
}

QString LeicaShell::testCutArea( double x, double y, double z, const QString& keep )
{
	const CCVector3d P( x, y, z );
	ccHObject* entity = entityAt( P );
	if ( !entity ) return QStringLiteral( "NOTHING AT %1, %2" ).arg( x ).arg( y );
	if ( !findArea( entity, P ) ) return QStringLiteral( "NO AREA in \"%1\"" ).arg( entity->getName() );
	QString text = areaText();
	text.replace( QRegularExpression( "<[^>]*>" ), " " ).replace( "&sup2;", "2" );
	text = QStringLiteral( "\"%1\": %2; %3 corners:" ).arg( entity->getName(), text.simplified() ).arg( m_ring.size() );
	for ( const CCVector2d& p : m_ring ) text += QStringLiteral( " %1,%2" ).arg( p.x, 0, 'f', 2 ).arg( p.y, 0, 'f', 2 );
	if ( keep == "inside" || keep == "outside" ) applyCut( keep == "inside" );
	return text;
}

QString LeicaShell::testSearch( const QString& text )
{
	refreshSearch();
	if ( !m_completer || !m_tools ) return QStringLiteral( "NO SEARCH (no main window)" );
	m_completer->setCompletionPrefix( text );
	QStringList first;
	for ( int i = 0; i < std::min( 8, m_completer->completionCount() ); ++i )
	{
		m_completer->setCurrentRow( i );
		first << m_completer->currentCompletion().simplified();
	}
	return QStringLiteral( "%1 of %2 entries: %3" ).arg( m_completer->completionCount() ).arg( m_tools->rowCount() ).arg( first.join( " | " ) );
}

void LeicaShell::cutThisArea( ccGLWindowInterface* win, QWidget* widget, const CCVector3d& P )
{
	clearArea();
	if ( !findArea( entityAt( P ), P ) ) return;
	m_cutWin    = win;
	m_cutWinObj = win->asQObject();
	showPreview();

	// the card: what was found, its size; measure first, then keep inside or outside
	const AiTheme::Theme& t = AiTheme::Current();
	QWidget* host = widget ? widget : m_app->getMainWindow();
	m_card = new QFrame( host );
	m_card->setObjectName( "LeicaCutCard" );
	m_card->setStyleSheet( QStringLiteral( "QFrame#LeicaCutCard { background: %1; border: 1px solid %2; border-radius: 8px; }"
	                                       "QLabel { color: %3; background: transparent; border: none; }"
	                                       "QPushButton { background: %4; color: %3; border: 1px solid %5; border-radius: 5px; padding: 4px 8px; }"
	                                       "QPushButton:hover { border-color: %2; }"
	                                       "QPushButton#keepIn { background: %2; color: %6; border-color: %2; }" )
	                           .arg( t.card, t.accent, t.text, t.cardAlt, t.line, t.onAccent ) );
	QVBoxLayout* box = new QVBoxLayout( m_card );
	box->setContentsMargins( 12, 10, 12, 10 );
	QLabel* title = new QLabel( QStringLiteral( "<b>Cut out this area</b>" ), m_card );
	box->addWidget( title );
	m_cardText = new QLabel( m_card );
	m_cardText->setTextFormat( Qt::RichText );
	m_cardText->setText( areaText() );
	box->addWidget( m_cardText );
	QGridLayout* buttons = new QGridLayout;
	buttons->setSpacing( 5 );
	QPushButton* measure = new QPushButton( QStringLiteral( "Measure first" ), m_card );
	QPushButton* keepIn  = new QPushButton( QStringLiteral( "Keep inside" ), m_card );
	keepIn->setObjectName( "keepIn" );
	QPushButton* keepOut = new QPushButton( QStringLiteral( "Keep outside" ), m_card );
	QPushButton* bigger  = new QPushButton( QStringLiteral( "Bigger area" ), m_card );
	QPushButton* cancel  = new QPushButton( QStringLiteral( "Cancel" ), m_card );
	measure->setToolTip( QStringLiteral( "Leica's point picking: click points on the scan to measure between them, then close it to come back here" ) );
	keepIn->setToolTip( QStringLiteral( "Keep what is inside the red line (the rest hidden, nothing deleted; Ctrl+Z puts it back)" ) );
	keepOut->setToolTip( QStringLiteral( "Take out what is inside the red line, keep the rest (nothing deleted; Ctrl+Z puts it back)" ) );
	bigger->setToolTip( QStringLiteral( "Grow the area by 2 m all round" ) );
	buttons->addWidget( measure, 0, 0, 1, 2 );
	buttons->addWidget( keepIn, 1, 0 );
	buttons->addWidget( keepOut, 1, 1 );
	buttons->addWidget( bigger, 2, 0 );
	buttons->addWidget( cancel, 2, 1 );
	box->addLayout( buttons );
	connect( keepIn, &QPushButton::clicked, this, [this]() { applyCut( true ); } );
	connect( keepOut, &QPushButton::clicked, this, [this]() { applyCut( false ); } );
	connect( cancel, &QPushButton::clicked, this, [this]() { clearArea(); } );
	connect( bigger, &QPushButton::clicked, this, [this]()
	{
		// 2 m more all round (a small model in units of its own: a fiftieth of its size): each corner moved out from the middle
		double cx = 0.0, cy = 0.0;
		for ( const CCVector2d& p : m_ring ) { cx += p.x; cy += p.y; }
		cx /= m_ring.size();
		cy /= m_ring.size();
		for ( CCVector2d& p : m_ring )
		{
			const double dx = p.x - cx, dy = p.y - cy, d = std::hypot( dx, dy );
			if ( d > 0.0 ) { p.x += 2.0 * m_unit * dx / d; p.y += 2.0 * m_unit * dy / d; }
		}
		showPreview();
	} );
	connect( measure, &QPushButton::clicked, this, [this]()
	{
		QAction* picking = mainAction( "actionPointPicking" );
		if ( !picking || !m_card ) return;
		m_card->hide();
		picking->trigger();
		// back when the point picking is closed (the menus come back)
		QTimer* watch = new QTimer( this );
		auto started = std::make_shared<bool>( false );
		auto waited  = std::make_shared<int>( 0 );
		connect( watch, &QTimer::timeout, this, [this, watch, started, waited]()
		{
			const bool running = toolRunning();
			if ( running ) *started = true;
			if ( ( *started && !running ) || ( !*started && ++*waited > 10 ) )
			{
				watch->stop();
				watch->deleteLater();
				if ( m_card ) { m_card->show(); m_card->raise(); }
			}
		} );
		watch->start( 300 );
	} );
	m_card->adjustSize();
	m_card->setMinimumWidth( 250 );
	m_card->adjustSize();
	m_card->move( std::max( 0, host->width() - m_card->width() - 12 ), 12 );
	m_card->show();
	m_card->raise();
}

void LeicaShell::showPreview()
{
	if ( !m_cutWin || !m_cutWinObj || m_ring.size() < 3 ) return;
	if ( m_preview )
	{
		m_cutWin->removeFromOwnDB( m_preview );
		delete m_preview;
		m_preview = nullptr;
	}
	ccPointCloud* corners = new ccPointCloud( "corners" );
	if ( !corners->reserve( static_cast<unsigned>( m_ring.size() ) ) ) { delete corners; return; }
	for ( const CCVector2d& p : m_ring )
		corners->addPoint( CCVector3( static_cast<PointCoordinateType>( p.x ), static_cast<PointCoordinateType>( p.y ), static_cast<PointCoordinateType>( m_ringZ ) ) );
	m_preview = new ccPolyline( corners );
	m_preview->addChild( corners );
	if ( !m_preview->reserve( static_cast<unsigned>( m_ring.size() ) ) ) { delete m_preview; m_preview = nullptr; return; }
	m_preview->addPointIndex( 0, static_cast<unsigned>( m_ring.size() ) );
	m_preview->setClosed( true );
	m_preview->setColor( ccColor::Rgb( 255, 60, 90 ) );
	m_preview->showColors( true );
	m_preview->setWidth( 3 );
	m_cutWin->addToOwnDB( m_preview );
	m_cutWin->redraw();

	// the card's numbers: the rectangle round the area, its area, its height
	if ( m_cardText )
	{
		m_cardText->setText( areaText() );
		if ( m_card ) m_card->adjustSize();
	}
}

void LeicaShell::clearArea()
{
	if ( m_preview )
	{
		if ( m_cutWin && m_cutWinObj )
		{
			m_cutWin->removeFromOwnDB( m_preview );
			m_cutWin->redraw();
		}
		delete m_preview;
		m_preview = nullptr;
	}
	if ( m_card )
	{
		m_card->hide();
		m_card->deleteLater();
	}
	m_card     = nullptr;
	m_cardText = nullptr;
}

void LeicaShell::applyCut( bool inside )
{
	if ( !m_ai || m_ring.size() < 3 ) return;
	QJsonArray polygon;
	for ( const CCVector2d& p : m_ring ) polygon.append( QJsonArray{ p.x, p.y } );
	QJsonObject action{ { "operation", "cut_area" }, { "keep", inside ? "inside" : "outside" }, { "entity", static_cast<double>( m_targetID ) },
	                    { "polygon", polygon }, { "what", m_found } };
	clearArea();
	QString error;
	if ( !m_ai->runNow( action, error, QStringLiteral( "3D view" ) ) )
	{
		m_ai->showDocked(); // (why not, in plain words, in the panel)
		return;
	}
	if ( m_app && m_app->getMainWindow() && m_app->getMainWindow()->statusBar() )
		m_app->getMainWindow()->statusBar()->showMessage( inside ? QStringLiteral( "Kept what is inside the line. Ctrl+Z puts it back as it was." )
		                                                         : QStringLiteral( "Took out what is inside the line. Ctrl+Z puts it back as it was." ), 10000 );
}
