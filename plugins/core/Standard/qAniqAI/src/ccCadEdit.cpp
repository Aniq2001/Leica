#include "ccCadEdit.h"

//CCPluginAPI
#include <ccMainAppInterface.h>
#include <ccPickingHub.h>

//qCC_db
#include <ccHObject.h>
#include <ccHObjectCaster.h>
#include <ccPointCloud.h>
#include <ccPolyline.h>

#include <QCheckBox>
#include <QComboBox>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>

namespace
{
	const double kTolerance = 0.6;   // m in plan: how near a click must be to a line or corner to take it
	const double kJoinTol   = 1.0;   // m: the ends of two lines joined

	const char* kToolNames[9] = { "Select", "Draw", "Move", "Corner", "Split", "Join", "Offset", "Trim", "Erase" };
	const char* kToolKeys[9]  = { "select", "draw", "move", "corner", "split", "join", "offset", "trim", "erase" };
	const char* kToolHelp[9]  = {
		"Select: click a line to pick it (click again to let it go). Then Move, or Erase.",
		"Draw: click the corners of a new line (they snap to line ends, middles, crossings and the scan), then Finish.",
		"Move: pick lines with Select, then click a base point and a point to move it to. With nothing picked, the first click picks a line.",
		"Corner: click a corner of a line, then click where it goes.",
		"Split: click a line where it is to be cut in two.",
		"Join: click one line, then another whose end is within 1 m of its end.",
		"Offset: click a line, then click a point on the side where its parallel copy goes (how far it is is the copy's distance).",
		"Trim / extend: click a line near the end to change, then click the line it is to reach.",
		"Erase: click a line to take it out." };

	ccColor::Rgb layerColour( const QString& layer )
	{
		if ( layer == QLatin1String( "ROOF_LINES" ) ) return ccColor::Rgb( 255, 200, 0 );
		if ( layer == QLatin1String( "ROOF_STEPS" ) ) return ccColor::Rgb( 120, 200, 255 );
		if ( layer == QLatin1String( "FRAME" ) || layer == QLatin1String( "TOWERS" ) ) return ccColor::Rgb( 60, 200, 120 );
		if ( layer == QLatin1String( "WINDOWS" ) ) return ccColor::Rgb( 90, 200, 255 );
		if ( layer == QLatin1String( "DOORS" ) ) return ccColor::Rgb( 255, 150, 40 );
		if ( layer == QLatin1String( "ARCHES" ) ) return ccColor::Rgb( 170, 110, 255 );
		if ( layer == QLatin1String( "COLUMNS" ) ) return ccColor::Rgb( 255, 120, 0 );
		return ccColor::Rgb( 170, 170, 170 );
	}
}

ccCadPanel::ccCadPanel( ccMainAppInterface* app, QWidget* parent )
	: QWidget( parent )
	, m_app( app )
{
	setObjectName( "LeicaCad" );
	setAttribute( Qt::WA_StyledBackground, true );
	QVBoxLayout* layout = new QVBoxLayout( this );
	layout->setContentsMargins( 10, 8, 10, 8 );
	layout->setSpacing( 6 );

	QLabel* title = new QLabel( QStringLiteral( "Edit the outline" ), this );
	title->setObjectName( "aiTitle" );
	layout->addWidget( title );
	QLabel* about = new QLabel( QStringLiteral( "CAD tools for the 3D outline's lines. Load the outline, edit it by clicking in the 3D view, then Apply: "
	                                            "a DXF saved afterwards has your edits." ),
	                            this );
	about->setObjectName( "aiMapDim" );
	about->setWordWrap( true );
	layout->addWidget( about );

	QPushButton* load = new QPushButton( QStringLiteral( "Load the outline" ), this );
	load->setObjectName( "aiSend" );
	load->setAutoDefault( false );
	load->setMinimumHeight( 30 );
	connect( load, &QPushButton::clicked, this, [this]() { loadOutline(); } );
	layout->addWidget( load );

	QGridLayout* grid = new QGridLayout;
	grid->setSpacing( 4 );
	for ( int k = 0; k < 9; ++k )
	{
		QPushButton* b = new QPushButton( QString::fromLatin1( kToolNames[k] ), this );
		b->setCheckable( true );
		b->setAutoDefault( false );
		b->setMinimumHeight( 28 );
		b->setStyleSheet( QStringLiteral( "QPushButton:checked { background: #ec1d42; color: white; border: 1px solid #ec1d42; font-weight: bold; }" ) );
		connect( b, &QPushButton::clicked, this, [this, k]() { setTool( static_cast<Tool>( k ) ); } );
		grid->addWidget( b, k / 3, k % 3 );
		m_tools[k] = b;
	}
	layout->addLayout( grid );

	m_help = new QLabel( this );
	m_help->setWordWrap( true );
	layout->addWidget( m_help );

	QHBoxLayout* options = new QHBoxLayout;
	m_ortho = new QCheckBox( QStringLiteral( "Right angles" ), this );
	m_ortho->setToolTip( QStringLiteral( "Draw: each new corner is held square to the one before" ) );
	options->addWidget( m_ortho );
	m_layer = new QComboBox( this );
	for ( const char* l : { "ROOF_LINES", "ROOF_STEPS", "SIDES_OPEN", "TOWERS", "COLUMNS" } ) m_layer->addItem( QString::fromLatin1( l ) );
	m_layer->setToolTip( QStringLiteral( "The layer a new line goes on" ) );
	options->addWidget( m_layer, 1 );
	layout->addLayout( options );

	QHBoxLayout* steps = new QHBoxLayout;
	steps->setSpacing( 4 );
	m_finish = new QPushButton( QStringLiteral( "Finish" ), this );
	m_finish->setAutoDefault( false );
	connect( m_finish, &QPushButton::clicked, this, &ccCadPanel::finishLine );
	steps->addWidget( m_finish );
	m_undoButton = new QPushButton( QStringLiteral( "Undo" ), this );
	m_undoButton->setAutoDefault( false );
	connect( m_undoButton, &QPushButton::clicked, this, [this]() { undo(); } );
	steps->addWidget( m_undoButton );
	m_redoButton = new QPushButton( QStringLiteral( "Redo" ), this );
	m_redoButton->setAutoDefault( false );
	connect( m_redoButton, &QPushButton::clicked, this, [this]() { redo(); } );
	steps->addWidget( m_redoButton );
	layout->addLayout( steps );

	QPushButton* apply = new QPushButton( QStringLiteral( "Apply to the outline" ), this );
	apply->setObjectName( "aiSend" );
	apply->setAutoDefault( false );
	apply->setMinimumHeight( 30 );
	apply->setToolTip( QStringLiteral( "Put the edited lines back into the outline: save it as a DXF afterwards" ) );
	connect( apply, &QPushButton::clicked, this, [this]() { say( this->apply() ); } );
	layout->addWidget( apply );

	m_now = new QLabel( this );
	m_now->setWordWrap( true );
	m_now->setTextInteractionFlags( Qt::TextSelectableByMouse );
	layout->addWidget( m_now );
	layout->addStretch( 1 );

	setTool( Tool::Select );
	say( QStringLiteral( "Run a 3D outline with all sides, then Load the outline." ) );
}

ccCadPanel::~ccCadPanel()
{
	if ( m_listening && m_app && m_app->pickingHub() ) m_app->pickingHub()->removeListener( this );
}

void ccCadPanel::setActive( bool on )
{
	m_active = on;
	ccPickingHub* hub = m_app ? m_app->pickingHub() : nullptr;
	if ( on && !m_listening && hub )
	{
		m_listening = hub->addListener( this, false, true, ccGLWindowInterface::POINT_OR_TRIANGLE_PICKING );
		if ( !m_listening ) say( QStringLiteral( "Another tool is picking points in the 3D view: close it, then come back here." ) );
	}
	else if ( !on && m_listening && hub )
	{
		hub->removeListener( this );
		m_listening = false;
	}
}

void ccCadPanel::say( const QString& text )
{
	m_now->setText( text );
}

QString ccCadPanel::status() const
{
	return QStringLiteral( "%1 lines, %2 picked, tool %3, %4 undo step(s)" ).arg( m_drawing.size() ).arg( m_selected.size() )
	    .arg( QLatin1String( kToolKeys[static_cast<int>( m_tool )] ) ).arg( m_drawing.undoSteps() );
}

bool ccCadPanel::setToolByName( const QString& name )
{
	for ( int k = 0; k < 9; ++k )
		if ( name.compare( QLatin1String( kToolKeys[k] ), Qt::CaseInsensitive ) == 0 ) { setTool( static_cast<Tool>( k ) ); return true; }
	return false;
}

void ccCadPanel::setTool( Tool tool )
{
	m_tool = tool;
	for ( int k = 0; k < 9; ++k ) m_tools[k]->setChecked( k == static_cast<int>( tool ) );
	m_help->setText( QString::fromLatin1( kToolHelp[static_cast<int>( tool )] ) );
	endTool();
}

void ccCadPanel::endTool()
{
	m_points.clear();
	m_pickedId = 0;
	m_pickedIndex = 0;
	m_finish->setVisible( m_tool == Tool::Draw );
	preview();
}

// ---------------------------------------------------------------------------------------------------------------------
// the drawing in the 3D view
// ---------------------------------------------------------------------------------------------------------------------
void ccCadPanel::removeGroup()
{
	if ( !m_app || !m_app->dbRootObject() ) return;
	if ( m_groupId )
		if ( ccHObject* g = m_app->dbRootObject()->find( m_groupId ) ) m_app->removeFromDB( g );
	m_groupId = 0;
	m_previewId = 0;
}

static ccPolyline* makeLine( const std::vector<Cad::P3>& pts, const CCVector3d& shift, double scale, bool closed, const QString& name,
                             const ccColor::Rgb& colour, int width, bool markers )
{
	ccPointCloud* vertices = new ccPointCloud( QStringLiteral( "vertices" ) );
	if ( pts.size() < 2 || !vertices->reserve( static_cast<unsigned>( pts.size() ) ) )
	{
		delete vertices;
		return nullptr;
	}
	for ( const Cad::P3& g : pts ) vertices->addPoint( CCVector3::fromArray( ( ( g + shift ) * scale ).u ) );
	vertices->setGlobalShift( shift );
	vertices->setGlobalScale( scale );
	ccPolyline* line = new ccPolyline( vertices );
	if ( !line->reserve( vertices->size() ) )
	{
		delete line;
		delete vertices;
		return nullptr;
	}
	line->addPointIndex( 0, vertices->size() );
	line->setClosed( closed );
	line->addChild( vertices );
	vertices->setEnabled( false );
	line->setGlobalShift( shift );
	line->setGlobalScale( scale );
	line->setName( name );
	line->setColor( colour );
	line->showColors( true );
	line->setWidth( static_cast<PointCoordinateType>( width ) );
	line->showVertices( markers );
	if ( markers ) line->setVertexMarkerWidth( 7 );
	return line;
}

void ccCadPanel::refreshView()
{
	if ( !m_app || !m_app->dbRootObject() ) return;
	removeGroup();
	if ( !m_loaded ) return;
	ccHObject* g = new ccHObject( QStringLiteral( "CAD edit - %1 lines" ).arg( m_drawing.size() ) );
	m_app->addToDB( g, false, true, false, false );
	m_groupId = g->getUniqueID();
	for ( const Cad::Entity& e : m_drawing.entities() )
	{
		const bool picked = m_selected.count( e.id ) > 0;
		ccPolyline* line = makeLine( e.pts, m_source.shift, m_source.scale, e.closed, QStringLiteral( "%1 #%2" ).arg( e.layer ).arg( e.id ),
		                             picked ? ccColor::Rgb( 236, 29, 66 ) : layerColour( e.layer ), picked ? 4 : 2, picked );
		if ( !line ) continue;
		g->addChild( line );
		m_app->addToDB( line, false, false, false, true );
	}
	preview();
	m_app->refreshAll();
}

void ccCadPanel::preview()
{
	if ( !m_app || !m_app->dbRootObject() ) return;
	if ( m_previewId )
	{
		if ( ccHObject* old = m_app->dbRootObject()->find( m_previewId ) ) m_app->removeFromDB( old );
		m_previewId = 0;
	}
	if ( m_points.empty() || !m_loaded ) { m_app->refreshAll(); return; }
	std::vector<Cad::P3> pts = m_points;
	if ( pts.size() == 1 ) pts.push_back( pts.front() + Cad::P3( 0.001, 0.001, 0 ) ); // (one click: a dot)
	ccPolyline* line = makeLine( pts, m_source.shift, m_source.scale, false, QStringLiteral( "(editing)" ), ccColor::Rgb( 255, 255, 255 ), 2, true );
	if ( !line ) return;
	ccHObject* parent = m_groupId ? m_app->dbRootObject()->find( m_groupId ) : nullptr;
	if ( parent ) parent->addChild( line );
	m_app->addToDB( line, false, false, false, true );
	m_previewId = line->getUniqueID();
	m_app->refreshAll();
}

// ---------------------------------------------------------------------------------------------------------------------
// loading and applying
// ---------------------------------------------------------------------------------------------------------------------
bool ccCadPanel::loadOutline()
{
	if ( !m_load ) return false;
	m_drawing = Cad::Drawing();
	m_selected.clear();
	endTool();
	m_source = m_load( m_drawing );
	m_loaded = m_source.ok;
	if ( !m_loaded )
	{
		say( m_source.why.isEmpty() ? QStringLiteral( "No outline to edit: run a 3D outline with all sides first." ) : m_source.why );
		return false;
	}
	m_drawing.clearHistory();
	// (the outline's own lines are hidden while the drawing stands in for them)
	if ( m_app && m_app->dbRootObject() )
		for ( unsigned id : m_source.hide )
			if ( ccHObject* o = m_app->dbRootObject()->find( id ) )
				for ( unsigned i = 0; i < o->getChildrenNumber(); ++i )
					o->getChild( i )->setEnabled( false ); // (what is in each building, not the building itself: hidden, the outline would count as deleted when it is saved)
	refreshView();
	say( QStringLiteral( "The outline is loaded: %1 lines. Pick a tool and click in the 3D view." ).arg( m_drawing.size() ) );
	return true;
}

QString ccCadPanel::apply()
{
	if ( !m_loaded || !m_apply ) return QStringLiteral( "Load the outline first." );
	return m_apply( m_drawing );
}

bool ccCadPanel::undo()
{
	const bool ok = m_drawing.undo();
	if ( ok ) { m_selected.clear(); endTool(); refreshView(); say( QStringLiteral( "Undone. %1 lines." ).arg( m_drawing.size() ) ); }
	return ok;
}

bool ccCadPanel::redo()
{
	const bool ok = m_drawing.redo();
	if ( ok ) { m_selected.clear(); endTool(); refreshView(); say( QStringLiteral( "Redone. %1 lines." ).arg( m_drawing.size() ) ); }
	return ok;
}

void ccCadPanel::eraseSelected()
{
	if ( m_selected.empty() ) return;
	if ( m_drawing.erase( selected() ) ) say( QStringLiteral( "%1 line(s) erased." ).arg( m_selected.size() ) );
	m_selected.clear();
	refreshView();
}

void ccCadPanel::finishLine()
{
	if ( m_tool != Tool::Draw || m_points.size() < 2 ) { say( QStringLiteral( "Click at least two corners first." ) ); return; }
	int group = m_drawing.size() > 0 ? m_drawing.entities().front().group : 0;
	// (the building of the nearest line)
	double best = 1e18;
	for ( const Cad::Entity& e : m_drawing.entities() )
		for ( const Cad::P3& p : e.pts )
		{
			const double d = std::hypot( p.x - m_points.front().x, p.y - m_points.front().y );
			if ( d < best ) { best = d; group = e.group; }
		}
	const unsigned id = m_drawing.add( m_layer->currentText(), group, m_points, false );
	m_points.clear();
	refreshView();
	say( id ? QStringLiteral( "Line drawn on %1." ).arg( m_layer->currentText() ) : QStringLiteral( "No line (the corners are the same)." ) );
}

// ---------------------------------------------------------------------------------------------------------------------
// clicks
// ---------------------------------------------------------------------------------------------------------------------
void ccCadPanel::onItemPicked( const PickedItem& pi )
{
	if ( !m_active || !m_loaded || !pi.entity || pi.entityCenter ) return;
	ccShiftedObject* shifted = ccHObjectCaster::ToShifted( pi.entity );
	if ( !shifted ) return;
	click( shifted->toGlobal3d( pi.P3D ) );
}

void ccCadPanel::pickGlobal( const CCVector3d& point )
{
	if ( m_loaded ) click( point );
}

bool ccCadPanel::pickLine( const QString& layer, int n )
{
	int k = 0;
	for ( const Cad::Entity& e : m_drawing.entities() )
		if ( e.layer == layer && k++ == n )
		{
			const size_t s = ( e.pts.size() - 1 ) / 2;
			click( ( e.pts[s] + e.pts[s + 1] ) * 0.5 );
			return true;
		}
	return false;
}

Cad::Snap ccCadPanel::snapped( const CCVector3d& raw, bool lineOnly )
{
	const Cad::P3* from = m_points.empty() ? nullptr : &m_points.back();
	// (picking a line: the line nearest the click, not a line end or middle that happens to be near - at a junction that was another line)
	const int modes = lineOnly ? Cad::SnapNearest : Cad::SnapAll;
	// (the click is on the scan: the scan's own point is where the click was)
	Cad::Snap s = Cad::snapAt( m_drawing, raw, lineOnly ? 1.5 * kTolerance : kTolerance, modes, from,
	                           [&]( const Cad::P3&, double, Cad::P3& out ) { out = raw; return true; }, m_tool == Tool::Corner && m_pickedId ? m_pickedId : 0 );
	if ( !s.hit ) { s.point = raw; s.kind = Cad::SnapScan; }
	return s;
}

void ccCadPanel::click( const CCVector3d& raw )
{
	switch ( m_tool )
	{
		case Tool::Select:
		{
			const Cad::Snap s = snapped( raw, true );
			if ( !s.hit || !s.entity ) { say( QStringLiteral( "No line there." ) ); return; }
			if ( !m_selected.erase( s.entity ) ) m_selected.insert( s.entity );
			refreshView();
			say( QStringLiteral( "%1 line(s) picked." ).arg( m_selected.size() ) );
			return;
		}
		case Tool::Erase:
		{
			const Cad::Snap s = snapped( raw, true );
			if ( !s.hit || !s.entity ) { say( QStringLiteral( "No line there." ) ); return; }
			m_selected.erase( s.entity );
			m_drawing.erase( { s.entity } );
			refreshView();
			say( QStringLiteral( "Line erased. %1 lines." ).arg( m_drawing.size() ) );
			return;
		}
		case Tool::Draw:
		{
			Cad::P3 p = snapped( raw ).point;
			if ( m_ortho->isChecked() && !m_points.empty() ) p = Cad::orthoPoint( m_points.back(), p );
			m_points.push_back( p );
			preview();
			say( QStringLiteral( "%1 corner(s). Click the next, or Finish." ).arg( m_points.size() ) );
			return;
		}
		case Tool::Move:
		{
			if ( m_selected.empty() )
			{
				const Cad::Snap s = snapped( raw, true );
				if ( s.hit && s.entity ) { m_selected.insert( s.entity ); refreshView(); say( QStringLiteral( "Line picked. Click a base point, then where it goes." ) ); }
				else say( QStringLiteral( "Pick a line first." ) );
				return;
			}
			const Cad::P3 p = snapped( raw ).point;
			if ( m_points.empty() ) { m_points.push_back( p ); preview(); say( QStringLiteral( "Base point set. Click where it goes." ) ); return; }
			const Cad::P3 delta( p.x - m_points[0].x, p.y - m_points[0].y, 0.0 );
			const size_t n = m_selected.size();
			m_drawing.move( selected(), delta );
			m_points.clear();
			refreshView();
			say( QStringLiteral( "%1 line(s) moved %2 m." ).arg( n ).arg( std::hypot( delta.x, delta.y ), 0, 'f', 2 ) );
			return;
		}
		case Tool::Corner:
		{
			if ( !m_pickedId )
			{
				Cad::Snap s = Cad::snapAt( m_drawing, raw, kTolerance, Cad::SnapEnd );
				if ( !s.hit ) { say( QStringLiteral( "No corner there: click right on a corner." ) ); return; }
				m_pickedId = s.entity;
				m_pickedIndex = s.index;
				m_points = { s.point };
				preview();
				say( QStringLiteral( "Corner picked. Click where it goes." ) );
				return;
			}
			const Cad::P3 p = snapped( raw ).point;
			const bool ok = m_drawing.moveVertex( m_pickedId, m_pickedIndex, p );
			endTool();
			refreshView();
			say( ok ? QStringLiteral( "Corner moved." ) : QStringLiteral( "The corner stays." ) );
			return;
		}
		case Tool::Split:
		{
			const Cad::Snap s = snapped( raw, true );
			if ( !s.hit || !s.entity ) { say( QStringLiteral( "No line there." ) ); return; }
			const bool ok = m_drawing.split( s.entity, s.point ) != 0;
			m_selected.clear();
			refreshView();
			say( ok ? QStringLiteral( "Line split in two." ) : QStringLiteral( "Not split: click away from the ends." ) );
			return;
		}
		case Tool::Join:
		{
			const Cad::Snap s = snapped( raw, true );
			if ( !s.hit || !s.entity ) { say( QStringLiteral( "No line there." ) ); return; }
			if ( !m_pickedId ) { m_pickedId = s.entity; m_selected = { s.entity }; refreshView(); say( QStringLiteral( "First line picked. Click the one to join to it." ) ); return; }
			const bool ok = m_drawing.join( m_pickedId, s.entity, kJoinTol );
			m_selected.clear();
			endTool();
			refreshView();
			say( ok ? QStringLiteral( "The two lines are one." ) : QStringLiteral( "Not joined: their ends are more than 1 m apart." ) );
			return;
		}
		case Tool::Offset:
		{
			if ( !m_pickedId )
			{
				const Cad::Snap s = snapped( raw, true );
				if ( !s.hit || !s.entity ) { say( QStringLiteral( "No line there." ) ); return; }
				m_pickedId = s.entity;
				m_selected = { s.entity };
				refreshView();
				say( QStringLiteral( "Line picked. Click on the side the copy goes, as far as it is to be." ) );
				return;
			}
			const Cad::Entity* e = m_drawing.find( m_pickedId );
			unsigned made = 0;
			if ( e && e->pts.size() >= 2 )
			{
				// (which side, and how far: the click's distance from the nearest part of the line)
				double best = 1e18, signedDistance = 0.0;
				for ( size_t i = 0; i + 1 < e->pts.size(); ++i )
				{
					const Cad::P3 &a = e->pts[i], &b = e->pts[i + 1];
					const Cad::P3 q = Cad::closestOnSegment( a, b, raw );
					const double d = std::hypot( q.x - raw.x, q.y - raw.y );
					if ( d < best )
					{
						best = d;
						const double l = std::hypot( b.x - a.x, b.y - a.y );
						signedDistance = l > 0.0 ? ( ( b.x - a.x ) * ( raw.y - a.y ) - ( b.y - a.y ) * ( raw.x - a.x ) ) / l : 0.0;
					}
				}
				made = m_drawing.offset( m_pickedId, signedDistance );
			}
			m_selected.clear();
			endTool();
			refreshView();
			say( made ? QStringLiteral( "Parallel copy made." ) : QStringLiteral( "No copy (click away from the line)." ) );
			return;
		}
		case Tool::Trim:
		{
			const Cad::Snap s = snapped( raw, true );
			if ( !s.hit || !s.entity ) { say( QStringLiteral( "No line there." ) ); return; }
			if ( !m_pickedId )
			{
				const Cad::Entity* e = m_drawing.find( s.entity );
				if ( !e ) return;
				// (the end nearer the click)
				const bool last = std::hypot( e->pts.back().x - raw.x, e->pts.back().y - raw.y ) < std::hypot( e->pts.front().x - raw.x, e->pts.front().y - raw.y );
				m_pickedId = s.entity;
				m_pickedIndex = last ? 1 : 0;
				m_selected = { s.entity };
				refreshView();
				say( QStringLiteral( "The %1 end is picked. Click the line it is to reach." ).arg( last ? "last" : "first" ) );
				return;
			}
			const bool ok = m_drawing.trimExtend( m_pickedId, static_cast<int>( m_pickedIndex ), s.entity );
			m_selected.clear();
			endTool();
			refreshView();
			say( ok ? QStringLiteral( "The end is on the line." ) : QStringLiteral( "No crossing: the line, run on, never meets that one." ) );
			return;
		}
	}
}
