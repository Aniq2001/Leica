#include "ccMeasure.h"

//CCPluginAPI
#include <ccMainAppInterface.h>
#include <ccPickingHub.h>

//qCC_db
#include <ccHObjectCaster.h>
#include <ccPointCloud.h>
#include <ccPolyline.h>

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QListWidget>
#include <QPushButton>
#include <QStandardPaths>
#include <QVBoxLayout>

#include <cmath>

namespace
{
	const ccColor::Rgb kDistance( 236, 29, 66 );  // Leica red
	const ccColor::Rgb kHeight( 255, 196, 0 );    // yellow
	const ccColor::Rgb kArea( 70, 200, 110 );     // green
	const ccColor::Rgb kDrawing( 255, 255, 255 ); // the one being clicked

	QString metres( double v )
	{
		return QStringLiteral( "%1 m" ).arg( v, 0, 'f', 2 );
	}
	QString squareMetres( double v )
	{
		return QStringLiteral( "%1 m²" ).arg( v, 0, 'f', 2 );
	}
}

ccMeasurePanel::ccMeasurePanel( ccMainAppInterface* app, QWidget* parent )
	: QWidget( parent )
	, m_app( app )
{
	setObjectName( "LeicaMeasure" );
	setAttribute( Qt::WA_StyledBackground, true );
	QVBoxLayout* layout = new QVBoxLayout( this );
	layout->setContentsMargins( 10, 8, 10, 8 );
	layout->setSpacing( 6 );

	QLabel* title = new QLabel( QStringLiteral( "Measure" ), this );
	title->setObjectName( "aiTitle" );
	layout->addWidget( title );
	QLabel* about = new QLabel( QStringLiteral( "Click on the scan or the model in the 3D view (turn and zoom it as usual between clicks). Each measurement "
	                                            "stays in the view with its value, and in the list below." ),
	                            this );
	about->setObjectName( "aiMapDim" );
	about->setWordWrap( true );
	layout->addWidget( about );

	// what to measure: one at a time
	{
		QHBoxLayout* modes = new QHBoxLayout;
		modes->setSpacing( 4 );
		const char* names[] = { "Distance", "Height", "Area" };
		for ( int k = 0; k < 3; ++k )
		{
			QPushButton* b = new QPushButton( QString::fromLatin1( names[k] ), this );
			b->setCheckable( true );
			b->setAutoDefault( false );
			b->setMinimumHeight( 30 );
			// (the one in use in Leica red, whatever the panel's style)
			b->setStyleSheet( QStringLiteral( "QPushButton:checked { background: #ec1d42; color: white; border: 1px solid #ec1d42; font-weight: bold; }" ) );
			connect( b, &QPushButton::clicked, this, [this, k]() { setMode( static_cast<Mode>( k ) ); } );
			modes->addWidget( b );
			m_modeButtons[k] = b;
		}
		layout->addLayout( modes );
	}
	m_help = new QLabel( this );
	m_help->setWordWrap( true );
	layout->addWidget( m_help );
	{
		QHBoxLayout* steps = new QHBoxLayout;
		steps->setSpacing( 4 );
		m_finish = new QPushButton( QStringLiteral( "Finish area" ), this );
		m_finish->setObjectName( "aiSend" );
		m_finish->setAutoDefault( false );
		connect( m_finish, &QPushButton::clicked, this, &ccMeasurePanel::finishArea );
		steps->addWidget( m_finish );
		m_undo = new QPushButton( QStringLiteral( "Undo last point" ), this );
		m_undo->setAutoDefault( false );
		connect( m_undo, &QPushButton::clicked, this, &ccMeasurePanel::undoPoint );
		steps->addWidget( m_undo );
		layout->addLayout( steps );
	}
	// the result, large
	m_now = new QLabel( this );
	m_now->setObjectName( "aiMeasureNow" );
	m_now->setWordWrap( true );
	m_now->setTextInteractionFlags( Qt::TextSelectableByMouse );
	QFont big = m_now->font();
	big.setPointSizeF( big.pointSizeF() * 1.35 );
	big.setBold( true );
	m_now->setFont( big );
	m_now->setMinimumHeight( 48 );
	layout->addWidget( m_now );

	QLabel* listTitle = new QLabel( QStringLiteral( "Measurements" ), this );
	layout->addWidget( listTitle );
	m_list = new QListWidget( this );
	m_list->setObjectName( "aiMeasureList" );
	m_list->setWordWrap( true );
	m_list->setMinimumHeight( 120 );
	layout->addWidget( m_list, 1 );
	{
		QHBoxLayout* bottom = new QHBoxLayout;
		bottom->setSpacing( 4 );
		QPushButton* save = new QPushButton( QStringLiteral( "Save to Excel (CSV)" ), this );
		save->setObjectName( "aiSend" );
		save->setAutoDefault( false );
		connect( save, &QPushButton::clicked, this, &ccMeasurePanel::saveAsked );
		bottom->addWidget( save );
		QPushButton* clear = new QPushButton( QStringLiteral( "Clear all" ), this );
		clear->setAutoDefault( false );
		connect( clear, &QPushButton::clicked, this, &ccMeasurePanel::clearAll );
		bottom->addWidget( clear );
		layout->addLayout( bottom );
	}
	setMode( Mode::Distance );
}

ccMeasurePanel::~ccMeasurePanel()
{
	if ( m_listening && m_app && m_app->pickingHub() ) m_app->pickingHub()->removeListener( this );
}

void ccMeasurePanel::setActive( bool on )
{
	m_active = on;
	ccPickingHub* hub = m_app ? m_app->pickingHub() : nullptr;
	if ( on && !m_listening && hub )
	{
		m_listening = hub->addListener( this, false, true, ccGLWindowInterface::POINT_OR_TRIANGLE_PICKING );
		if ( !m_listening ) m_now->setText( QStringLiteral( "Another tool is picking points in the 3D view: close it, then come back here." ) );
	}
	else if ( !on && m_listening && hub )
	{
		hub->removeListener( this );
		m_listening = false;
	}
}

void ccMeasurePanel::setMode( Mode mode )
{
	m_mode = mode;
	for ( int k = 0; k < 3; ++k ) m_modeButtons[k]->setChecked( k == static_cast<int>( mode ) );
	m_points.clear();
	showLine( m_points, false );
	m_finish->setVisible( mode == Mode::Area );
	switch ( mode )
	{
		case Mode::Distance:
			m_help->setText( QStringLiteral( "Distance: click two points." ) );
			break;
		case Mode::Height:
			m_help->setText( QStringLiteral( "Height: click the ground (or the bottom), then the top - a roof edge, a window, a tree top." ) );
			break;
		case Mode::Area:
			m_help->setText( QStringLiteral( "Area: click the corners one after the other (a roof, a plot, a floor), then Finish area." ) );
			break;
	}
	tell();
}

void ccMeasurePanel::onItemPicked( const PickedItem& pi )
{
	if ( !m_active || !pi.entity || pi.entityCenter ) return;
	ccShiftedObject* shifted = ccHObjectCaster::ToShifted( pi.entity );
	if ( !shifted ) return;
	if ( m_points.empty() )
	{
		m_shift = shifted->getGlobalShift();
		m_scale = shifted->getGlobalScale() > 0.0 ? shifted->getGlobalScale() : 1.0;
	}
	addPoint( shifted->toGlobal3d( pi.P3D ) );
}

void ccMeasurePanel::pickGlobal( const CCVector3d& point, ccHObject* on )
{
	if ( m_points.empty() && on )
		if ( ccShiftedObject* shifted = ccHObjectCaster::ToShifted( on ) )
		{
			m_shift = shifted->getGlobalShift();
			m_scale = shifted->getGlobalScale() > 0.0 ? shifted->getGlobalScale() : 1.0;
		}
	addPoint( point );
}

void ccMeasurePanel::addPoint( const CCVector3d& global )
{
	m_points.push_back( global );
	if ( m_mode == Mode::Distance && m_points.size() == 2 )
	{
		const CCVector3d d = m_points[1] - m_points[0];
		Result r;
		r.kind   = QStringLiteral( "Distance" );
		r.value  = d.norm();
		r.flat   = std::hypot( d.x, d.y );
		r.up     = std::fabs( d.z );
		r.points = m_points;
		r.text   = QStringLiteral( "Distance %1 (flat %2, up %3)" ).arg( metres( r.value ), metres( r.flat ), metres( r.up ) );
		done( r, m_points, false );
		return;
	}
	if ( m_mode == Mode::Height && m_points.size() == 2 )
	{
		const CCVector3d& a = m_points[0].z <= m_points[1].z ? m_points[0] : m_points[1];
		const CCVector3d& b = m_points[0].z <= m_points[1].z ? m_points[1] : m_points[0];
		Result r;
		r.kind   = QStringLiteral( "Height" );
		r.value  = b.z - a.z;
		r.up     = r.value;
		r.flat   = std::hypot( b.x - a.x, b.y - a.y );
		r.points = m_points;
		r.text   = QStringLiteral( "Height %1" ).arg( metres( r.value ) );
		// drawn straight up from the lower point, then across to the top
		done( r, { a, CCVector3d( a.x, a.y, b.z ), b }, false );
		return;
	}
	showLine( m_points, false );
	tell();
}

void ccMeasurePanel::finishArea()
{
	if ( m_mode != Mode::Area ) return;
	if ( m_points.size() < 3 )
	{
		m_now->setText( QStringLiteral( "An area needs 3 corners at least." ) );
		return;
	}
	const size_t n = m_points.size();
	double flat = 0.0, perimeter = 0.0;
	CCVector3d normal( 0.0, 0.0, 0.0 );
	const CCVector3d o = m_points[0];
	for ( size_t i = 0; i < n; ++i )
	{
		const CCVector3d& p = m_points[i];
		const CCVector3d& q = m_points[( i + 1 ) % n];
		flat += ( p.x - o.x ) * ( q.y - o.y ) - ( q.x - o.x ) * ( p.y - o.y );
		normal += ( p - o ).cross( q - o );
		perimeter += ( q - p ).norm();
	}
	Result r;
	r.kind      = QStringLiteral( "Area" );
	r.value     = std::fabs( flat ) / 2.0;
	r.surface   = normal.norm() / 2.0;
	r.perimeter = perimeter;
	r.points    = m_points;
	r.text      = QStringLiteral( "Area %1 on the map (%2 as drawn, perimeter %3)" ).arg( squareMetres( r.value ), squareMetres( r.surface ), metres( r.perimeter ) );
	done( r, m_points, true );
}

void ccMeasurePanel::undoPoint()
{
	if ( m_points.empty() ) return;
	m_points.pop_back();
	showLine( m_points, false );
	tell();
}

void ccMeasurePanel::done( Result r, std::vector<CCVector3d> drawn, bool closed )
{
	m_points.clear();
	showLine( m_points, false ); // (the line being drawn away)
	// the measurement's own line, its value on it in the view
	ccHObject* parent = group( true );
	if ( parent && drawn.size() >= 2 )
	{
		ccPointCloud* vertices = new ccPointCloud( QStringLiteral( "vertices" ) );
		if ( vertices->reserve( static_cast<unsigned>( drawn.size() ) ) )
		{
			for ( const CCVector3d& g : drawn ) vertices->addPoint( CCVector3::fromArray( ( ( g + m_shift ) * m_scale ).u ) );
			vertices->setGlobalShift( m_shift );
			vertices->setGlobalScale( m_scale );
			ccPolyline* line = new ccPolyline( vertices );
			if ( line->reserve( vertices->size() ) )
			{
				line->addPointIndex( 0, vertices->size() );
				line->setClosed( closed );
				line->addChild( vertices );
				vertices->setEnabled( false );
				line->setGlobalShift( m_shift );
				line->setGlobalScale( m_scale );
				line->setName( r.kind == QLatin1String( "Area" ) ? QStringLiteral( "Area %1" ).arg( squareMetres( r.value ) )
				                                                 : QStringLiteral( "%1 %2" ).arg( r.kind, metres( r.value ) ) );
				line->setColor( r.kind == QLatin1String( "Distance" ) ? kDistance : r.kind == QLatin1String( "Height" ) ? kHeight : kArea );
				line->showColors( true );
				line->setWidth( 3 );
				line->showVertices( true );
				line->setVertexMarkerWidth( 6 );
				line->showNameIn3D( true );
				parent->addChild( line );
				m_app->addToDB( line, false, false, false, true );
			}
			else
			{
				delete line;
				delete vertices;
			}
		}
		else
			delete vertices;
	}
	m_results.push_back( r );
	m_list->addItem( QStringLiteral( "%1. %2" ).arg( m_results.size() ).arg( r.text ) );
	m_list->scrollToBottom();
	m_now->setText( r.text );
	if ( m_app ) m_app->refreshAll();
}

void ccMeasurePanel::showLine( const std::vector<CCVector3d>& points, bool closed )
{
	if ( !m_app ) return;
	// the line being drawn: made again from its points each time
	if ( m_lineId )
	{
		if ( ccHObject* root = m_app->dbRootObject() )
			if ( ccHObject* old = root->find( m_lineId ) ) m_app->removeFromDB( old );
		m_lineId = 0;
	}
	if ( points.empty() )
	{
		m_app->refreshAll();
		return;
	}
	ccHObject* parent = group( true );
	if ( !parent ) return;
	ccPointCloud* vertices = new ccPointCloud( QStringLiteral( "vertices" ) );
	if ( !vertices->reserve( static_cast<unsigned>( points.size() ) ) )
	{
		delete vertices;
		return;
	}
	for ( const CCVector3d& g : points ) vertices->addPoint( CCVector3::fromArray( ( ( g + m_shift ) * m_scale ).u ) );
	vertices->setGlobalShift( m_shift );
	vertices->setGlobalScale( m_scale );
	ccPolyline* line = new ccPolyline( vertices );
	if ( !line->reserve( vertices->size() ) )
	{
		delete line;
		delete vertices;
		return;
	}
	line->addPointIndex( 0, vertices->size() );
	line->setClosed( closed );
	line->addChild( vertices );
	vertices->setEnabled( false );
	line->setGlobalShift( m_shift );
	line->setGlobalScale( m_scale );
	line->setName( QStringLiteral( "(measuring)" ) );
	line->setColor( kDrawing );
	line->showColors( true );
	line->setWidth( 2 );
	line->showVertices( true );
	line->setVertexMarkerWidth( 7 );
	parent->addChild( line );
	m_app->addToDB( line, false, false, false, true );
	m_lineId = line->getUniqueID();
	m_app->refreshAll();
}

ccHObject* ccMeasurePanel::group( bool make )
{
	ccHObject* root = m_app ? m_app->dbRootObject() : nullptr;
	if ( !root ) return nullptr;
	if ( m_groupId )
		if ( ccHObject* g = root->find( m_groupId ) ) return g;
	m_groupId = 0;
	if ( !make ) return nullptr;
	ccHObject* g = new ccHObject( QStringLiteral( "Measurements" ) );
	m_app->addToDB( g, false, true, false, false );
	m_groupId = g->getUniqueID();
	return g;
}

void ccMeasurePanel::clearAll()
{
	m_points.clear();
	m_lineId = 0;
	if ( ccHObject* g = group( false ) ) m_app->removeFromDB( g );
	m_groupId = 0;
	m_results.clear();
	m_list->clear();
	tell();
	if ( m_app ) m_app->refreshAll();
}

void ccMeasurePanel::tell()
{
	const size_t n = m_points.size();
	switch ( m_mode )
	{
		case Mode::Distance:
			m_now->setText( n == 0 ? QStringLiteral( "Click the first point." ) : QStringLiteral( "Click the second point." ) );
			break;
		case Mode::Height:
			m_now->setText( n == 0 ? QStringLiteral( "Click the ground (the bottom)." ) : QStringLiteral( "Click the top." ) );
			break;
		case Mode::Area:
			m_now->setText( n < 3 ? QStringLiteral( "Click corner %1." ).arg( n + 1 )
			                      : QStringLiteral( "%1 corners - click the next one, or Finish area." ).arg( n ) );
			break;
	}
	m_undo->setEnabled( n > 0 );
	m_finish->setEnabled( m_mode == Mode::Area && n >= 3 );
}

QStringList ccMeasurePanel::results() const
{
	QStringList lines;
	for ( const Result& r : m_results ) lines << r.text;
	return lines;
}

bool ccMeasurePanel::saveCsv( const QString& path, QString& error ) const
{
	QDir().mkpath( QFileInfo( path ).absolutePath() );
	QFile file( path );
	if ( !file.open( QIODevice::WriteOnly | QIODevice::Truncate ) )
	{
		error = QStringLiteral( "Could not write %1." ).arg( QDir::toNativeSeparators( path ) );
		return false;
	}
	auto n = []( double v ) { return QString::number( v, 'f', 3 ); };
	QStringList rows;
	rows << QStringLiteral( "No,Measure,Value,Unit,Flat distance (m),Height difference (m),Area as drawn (m2),Perimeter (m),Points (X Y Z)" );
	for ( size_t i = 0; i < m_results.size(); ++i )
	{
		const Result& r = m_results[i];
		QStringList points;
		for ( const CCVector3d& p : r.points ) points << QStringLiteral( "%1 %2 %3" ).arg( n( p.x ), n( p.y ), n( p.z ) );
		const bool area = r.kind == QLatin1String( "Area" );
		rows << QStringLiteral( "%1,%2,%3,%4,%5,%6,%7,%8,\"%9\"" )
		            .arg( i + 1 )
		            .arg( r.kind, n( r.value ), area ? QStringLiteral( "m2" ) : QStringLiteral( "m" ), area ? QString() : n( r.flat ), area ? QString() : n( r.up ),
		                  area ? n( r.surface ) : QString(), area ? n( r.perimeter ) : QString() )
		            .arg( points.join( "; " ) );
	}
	const QByteArray bytes = QByteArray( "\xEF\xBB\xBF" ) + rows.join( "\r\n" ).toUtf8() + "\r\n"; // (a BOM: Excel reads it as UTF-8)
	if ( file.write( bytes ) != bytes.size() )
	{
		error = QStringLiteral( "Could not write %1." ).arg( QDir::toNativeSeparators( path ) );
		return false;
	}
	return true;
}

void ccMeasurePanel::saveAsked()
{
	if ( m_results.empty() )
	{
		m_now->setText( QStringLiteral( "Nothing measured yet." ) );
		return;
	}
	const QString folder = QDir( QStandardPaths::writableLocation( QStandardPaths::DocumentsLocation ) ).filePath( QStringLiteral( "Leica Cloud Mapper/Measurements" ) );
	QDir().mkpath( folder );
	const QString offered = QDir( folder ).filePath( QStringLiteral( "Measurements %1.csv" ).arg( QDateTime::currentDateTime().toString( "yyyy-MM-dd HHmm" ) ) );
	const QString path = QFileDialog::getSaveFileName( this, QStringLiteral( "Save the measurements" ), offered, QStringLiteral( "Table for Excel (*.csv)" ) );
	if ( path.isEmpty() ) return;
	QString error;
	m_now->setText( saveCsv( path, error ) ? QStringLiteral( "Saved: %1" ).arg( QDir::toNativeSeparators( path ) ) : error );
}
