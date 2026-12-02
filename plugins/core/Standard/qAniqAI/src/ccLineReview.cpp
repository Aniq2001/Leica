#include "ccLineReview.h"

//CCPluginAPI
#include <ccMainAppInterface.h>

//qCC_db
#include <ccGenericPointCloud.h>
#include <ccHObject.h>
#include <ccPolyline.h>

#include <QHBoxLayout>
#include <QLabel>
#include <QListWidget>
#include <QPushButton>
#include <QShowEvent>
#include <QVBoxLayout>

#include <functional>

namespace
{
	const char* kStatus = "AR.status";

	bool needsReview( const ccHObject* o )
	{
		return o && o->isA( CC_TYPES::POLY_LINE ) && o->hasMetaData( kStatus ) && o->getMetaData( kStatus ).toString() == QLatin1String( "NEEDS_REVIEW" );
	}

	void collect( ccHObject* node, std::vector<ccHObject*>& out )
	{
		if ( !node ) return;
		for ( unsigned i = 0; i < node->getChildrenNumber(); ++i )
		{
			ccHObject* child = node->getChild( i );
			if ( needsReview( child ) ) out.push_back( child );
			else collect( child, out );
		}
	}
}

ccReviewPanel::ccReviewPanel( ccMainAppInterface* app, QWidget* parent )
	: QWidget( parent )
	, m_app( app )
{
	setObjectName( "LeicaReview" );
	setAttribute( Qt::WA_StyledBackground, true );
	QVBoxLayout* layout = new QVBoxLayout( this );
	layout->setContentsMargins( 10, 8, 10, 8 );
	layout->setSpacing( 6 );

	QLabel* title = new QLabel( QStringLiteral( "Review roof lines" ), this );
	title->setObjectName( "aiTitle" );
	layout->addWidget( title );
	QLabel* about = new QLabel( QStringLiteral( "The roof lines the scan does not clearly show (drawn 0.4-1.4 m off their crease, hidden in the view). "
	                                            "Click one to see it in the 3D view, then Keep it or Drop it. Then ask for the outline as a DXF again: "
	                                            "the file has what you decided." ),
	                            this );
	about->setObjectName( "aiMapDim" );
	about->setWordWrap( true );
	layout->addWidget( about );

	m_now = new QLabel( this );
	m_now->setWordWrap( true );
	QFont big = m_now->font();
	big.setPointSizeF( big.pointSizeF() * 1.25 );
	big.setBold( true );
	m_now->setFont( big );
	layout->addWidget( m_now );

	m_list = new QListWidget( this );
	m_list->setMinimumHeight( 160 );
	layout->addWidget( m_list, 1 );
	connect( m_list, &QListWidget::currentRowChanged, this, [this]( int row ) { select( row ); } );

	QHBoxLayout* one = new QHBoxLayout;
	one->setSpacing( 4 );
	m_keep = new QPushButton( QStringLiteral( "Keep" ), this );
	m_keep->setObjectName( "aiSend" );
	m_keep->setAutoDefault( false );
	m_keep->setMinimumHeight( 32 );
	m_keep->setToolTip( QStringLiteral( "The line stays: it joins the roof lines and shows in the view and the DXF" ) );
	connect( m_keep, &QPushButton::clicked, this, [this]() { decide( true ); } );
	one->addWidget( m_keep );
	m_drop = new QPushButton( QStringLiteral( "Drop" ), this );
	m_drop->setAutoDefault( false );
	m_drop->setMinimumHeight( 32 );
	m_drop->setToolTip( QStringLiteral( "The line is taken out of the view and the DXF" ) );
	connect( m_drop, &QPushButton::clicked, this, [this]() { decide( false ); } );
	one->addWidget( m_drop );
	layout->addLayout( one );

	QHBoxLayout* all = new QHBoxLayout;
	all->setSpacing( 4 );
	m_keepAll = new QPushButton( QStringLiteral( "Keep all" ), this );
	m_keepAll->setAutoDefault( false );
	connect( m_keepAll, &QPushButton::clicked, this, [this]() { while ( count() > 0 && decideRow( 0, true ) ) {} } );
	all->addWidget( m_keepAll );
	m_dropAll = new QPushButton( QStringLiteral( "Drop all" ), this );
	m_dropAll->setAutoDefault( false );
	connect( m_dropAll, &QPushButton::clicked, this, [this]() { while ( count() > 0 && decideRow( 0, false ) ) {} } );
	all->addWidget( m_dropAll );
	layout->addLayout( all );

	tell();
}

void ccReviewPanel::showEvent( QShowEvent* event )
{
	QWidget::showEvent( event );
	refresh();
}

int ccReviewPanel::count() const
{
	return static_cast<int>( m_ids.size() );
}

QStringList ccReviewPanel::rows() const
{
	QStringList out;
	for ( int i = 0; i < m_list->count(); ++i ) out << m_list->item( i )->text();
	return out;
}

ccPolyline* ccReviewPanel::lineAt( int row ) const
{
	if ( !m_app || !m_app->dbRootObject() || row < 0 || row >= count() ) return nullptr;
	ccHObject* o = m_app->dbRootObject()->find( m_ids[static_cast<size_t>( row )] );
	return needsReview( o ) ? static_cast<ccPolyline*>( o ) : nullptr;
}

void ccReviewPanel::refresh()
{
	std::vector<ccHObject*> found;
	if ( m_app ) collect( m_app->dbRootObject(), found );
	m_ids.clear();
	QSignalBlocker block( m_list );
	m_list->clear();
	for ( ccHObject* o : found )
	{
		m_ids.push_back( o->getUniqueID() );
		// (its name says what it is: "valley 3 (4.6 m) - NEEDS REVIEW: its crease 0.4-1.4 m off")
		QString text = o->getName();
		text.replace( QStringLiteral( " - NEEDS REVIEW: its crease 0.4-1.4 m off" ), QString() );
		m_list->addItem( text );
	}
	tell();
}

void ccReviewPanel::tell()
{
	const int n = count();
	m_now->setText( n == 0 ? ( m_kept + m_dropped > 0 ? QStringLiteral( "All decided: %1 kept, %2 dropped" ).arg( m_kept ).arg( m_dropped )
	                                                    : QStringLiteral( "No roof lines to review. Run a 3D outline with all sides first." ) )
	                       : QStringLiteral( "%1 to review" ).arg( n ) + ( m_kept + m_dropped > 0 ? QStringLiteral( " - %1 kept, %2 dropped" ).arg( m_kept ).arg( m_dropped ) : QString() ) );
	const bool any = n > 0;
	m_keep->setEnabled( any );
	m_drop->setEnabled( any );
	m_keepAll->setEnabled( any );
	m_dropAll->setEnabled( any );
}

void ccReviewPanel::select( int row )
{
	ccPolyline* line = lineAt( row );
	if ( !line || !m_app ) return;
	// (the line shown while it is looked at - its group is hidden, the lines in it too - and put back after)
	line->setEnabled( true );
	for ( ccHObject* up = line->getParent(); up; up = up->getParent() ) up->setEnabled( true );
	m_app->setSelectedInDB( line, true );
	m_app->zoomOnSelectedEntities();
	m_app->refreshAll();
}

bool ccReviewPanel::showRow( int row )
{
	if ( !lineAt( row ) ) return false;
	m_list->setCurrentRow( row );
	select( row );
	return true;
}

void ccReviewPanel::decide( bool keep )
{
	decideRow( m_list->currentRow() >= 0 ? m_list->currentRow() : 0, keep );
}

bool ccReviewPanel::decideRow( int row, bool keep )
{
	ccPolyline* line = lineAt( row );
	if ( !line || !m_app ) return false;
	// its corners in real-world coordinates, for the outline kept for saving
	std::vector<CCVector3d> global;
	if ( ccGenericPointCloud* vertices = dynamic_cast<ccGenericPointCloud*>( line->getAssociatedCloud() ) )
		for ( unsigned i = 0; i < line->size(); ++i )
		{
			const CCVector3* p = line->getPoint( i );
			if ( p ) global.push_back( vertices->toGlobal3d( CCVector3d( p->x, p->y, p->z ) ) );
		}
	if ( m_decided ) m_decided( global, keep );

	ccHObject* parent = line->getParent();
	ccHObject* roof   = parent ? parent->getParent() : nullptr; // (the roof lines' group: the review group sits in it)
	m_app->setSelectedInDB( line, false );
	if ( keep && parent && roof )
	{
		line->setMetaData( kStatus, QStringLiteral( "KEPT_BY_USER" ) );
		line->setName( line->getName() + QStringLiteral( " - kept" ) );
		parent->detachChild( line );
		roof->addChild( line );
		line->setEnabled( true );
		++m_kept;
	}
	else
	{
		m_app->removeFromDB( line );
		++m_dropped;
	}
	// (the group of the lines still to review is hidden again)
	if ( parent && parent != roof )
	{
		bool left = false;
		for ( unsigned i = 0; i < parent->getChildrenNumber(); ++i ) left = left || needsReview( parent->getChild( i ) );
		parent->setEnabled( left ? false : parent->isEnabled() );
	}
	m_app->refreshAll();
	m_app->updateUI();
	refresh();
	if ( m_list->count() > 0 ) m_list->setCurrentRow( std::min( row, m_list->count() - 1 ) );
	return true;
}
