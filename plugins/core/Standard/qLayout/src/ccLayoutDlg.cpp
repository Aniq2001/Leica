//##########################################################################
//#                                                                        #
//#                   LEICA CLOUD MAPPER PLUGIN: qLayout                   #
//#                                                                        #
//##########################################################################

#include "ccLayoutDlg.h"

//Qt
#include <QApplication>
#include <QCheckBox>
#include <QDoubleSpinBox>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMap>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSettings>
#include <QSpinBox>
#include <QTextStream>
#include <QVBoxLayout>

//qCC
#include <ccMainAppInterface.h>

//qCC_db
#include <ccPointCloud.h>
#include <ccPolyline.h>

#include <cmath>

// ---------------------------------------------------------------------------
// Construction
// ---------------------------------------------------------------------------
ccLayoutDlg::ccLayoutDlg( ccMainAppInterface* app, ccPointCloud* cloud, QWidget* parent )
	: QDialog( parent )
	, m_app( app )
	, m_cloud( cloud )
{
	setWindowTitle( "Layout Plan" );
	resize( 640, 700 );

	QVBoxLayout* layout = new QVBoxLayout( this );

	m_cloudLabel = new QLabel( this );
	m_cloudLabel->setStyleSheet( "color: gray;" );
	layout->addWidget( m_cloudLabel );

	// --- slice -----------------------------------------------------------
	QGroupBox* sliceBox = new QGroupBox( "Slice", this );
	QFormLayout* sliceForm = new QFormLayout( sliceBox );

	{
		QHBoxLayout* row = new QHBoxLayout;
		m_heightSpin = new QDoubleSpinBox( this );
		m_heightSpin->setRange( -100000.0, 100000.0 );
		m_heightSpin->setDecimals( 3 );
		row->addWidget( m_heightSpin );

		m_useCloudHeightButton = new QPushButton( "Middle of cloud", this );
		row->addWidget( m_useCloudHeightButton );
		sliceForm->addRow( "Height (Z)", row );
		connect( m_useCloudHeightButton, &QPushButton::clicked,
		         this, &ccLayoutDlg::onUseCloudHeight );
	}

	m_thicknessSpin = new QDoubleSpinBox( this );
	m_thicknessSpin->setRange( 0.01, 1000.0 );
	m_thicknessSpin->setDecimals( 3 );
	m_thicknessSpin->setSingleStep( 0.1 );
	m_thicknessSpin->setSuffix( " units" );
	m_thicknessSpin->setToolTip( "Points within half this distance above and below "
	                             "the height are used." );
	sliceForm->addRow( "Slice thickness", m_thicknessSpin );

	layout->addWidget( sliceBox );

	// --- tracing ---------------------------------------------------------
	QGroupBox* traceBox = new QGroupBox( "Tracing", this );
	QFormLayout* traceForm = new QFormLayout( traceBox );

	m_cellSizeSpin = new QDoubleSpinBox( this );
	m_cellSizeSpin->setRange( 0.005, 100.0 );
	m_cellSizeSpin->setDecimals( 3 );
	m_cellSizeSpin->setSingleStep( 0.05 );
	m_cellSizeSpin->setSuffix( " units" );
	m_cellSizeSpin->setToolTip( "Detail of the outline. Smaller follows the points "
	                            "more closely but picks up more noise." );
	traceForm->addRow( "Detail", m_cellSizeSpin );

	m_gapSpin = new QSpinBox( this );
	m_gapSpin->setRange( 0, 10 );
	m_gapSpin->setToolTip( "Bridges small holes in walls, such as doorways or "
	                       "places the scanner missed." );
	traceForm->addRow( "Close gaps up to", m_gapSpin );

	m_minAreaSpin = new QSpinBox( this );
	m_minAreaSpin->setRange( 0, 100000 );
	m_minAreaSpin->setSuffix( " cells" );
	m_minAreaSpin->setToolTip( "Outlines smaller than this are treated as noise "
	                           "and dropped." );
	traceForm->addRow( "Ignore blobs under", m_minAreaSpin );

	m_simplifySpin = new QDoubleSpinBox( this );
	m_simplifySpin->setRange( 0.0, 10.0 );
	m_simplifySpin->setDecimals( 3 );
	m_simplifySpin->setSingleStep( 0.01 );
	m_simplifySpin->setSuffix( " units" );
	m_simplifySpin->setToolTip( "Straightens the stepped outline. Larger means "
	                            "fewer vertices in the drawing." );
	traceForm->addRow( "Straighten by", m_simplifySpin );

	layout->addWidget( traceBox );

	// --- output ----------------------------------------------------------
	QGroupBox* outBox = new QGroupBox( "Output", this );
	QFormLayout* outForm = new QFormLayout( outBox );

	m_addToSceneCheck = new QCheckBox( "Add polylines to the scene", this );
	outForm->addRow( QString(), m_addToSceneCheck );

	m_writeDxfCheck = new QCheckBox( "Write a DXF file", this );
	outForm->addRow( QString(), m_writeDxfCheck );

	{
		QHBoxLayout* row = new QHBoxLayout;
		m_pathEdit = new QLineEdit( this );
		QPushButton* browse = new QPushButton( "Browse...", this );
		row->addWidget( m_pathEdit );
		row->addWidget( browse );
		outForm->addRow( "DXF file", row );
		connect( browse, &QPushButton::clicked, this, &ccLayoutDlg::onBrowse );
	}

	layout->addWidget( outBox );

	// --- run -------------------------------------------------------------
	QHBoxLayout* buttons = new QHBoxLayout;
	m_traceButton = new QPushButton( "Trace", this );
	m_traceButton->setDefault( true );
	buttons->addWidget( m_traceButton );
	buttons->addStretch( 1 );

	QPushButton* closeButton = new QPushButton( "Close", this );
	buttons->addWidget( closeButton );
	layout->addLayout( buttons );

	m_logEdit = new QPlainTextEdit( this );
	m_logEdit->setReadOnly( true );
	layout->addWidget( m_logEdit, 1 );

	connect( m_traceButton, &QPushButton::clicked, this, &ccLayoutDlg::onTrace );
	connect( closeButton,   &QPushButton::clicked, this, &QDialog::accept );

	loadSettings();

	if ( m_cloud )
	{
		const ccBBox box = m_cloud->getOwnBB();
		m_cloudLabel->setText( QStringLiteral( "\"%1\" - %2 points, Z from %3 to %4" )
		                           .arg( m_cloud->getName() )
		                           .arg( m_cloud->size() )
		                           .arg( box.minCorner().z, 0, 'f', 2 )
		                           .arg( box.maxCorner().z, 0, 'f', 2 ) );
		if ( m_heightSpin->value() == 0.0 )
		{
			onUseCloudHeight();
		}
	}
}

void ccLayoutDlg::onUseCloudHeight()
{
	if ( !m_cloud )
	{
		return;
	}
	const ccBBox box = m_cloud->getOwnBB();
	m_heightSpin->setValue( ( box.minCorner().z + box.maxCorner().z ) / 2.0 );
}

void ccLayoutDlg::loadSettings()
{
	QSettings settings;
	settings.beginGroup( "qLayout" );
	m_thicknessSpin->setValue( settings.value( "thickness", 0.30 ).toDouble() );
	m_cellSizeSpin->setValue( settings.value( "cellSize", 0.05 ).toDouble() );
	m_gapSpin->setValue( settings.value( "gap", 1 ).toInt() );
	m_minAreaSpin->setValue( settings.value( "minArea", 40 ).toInt() );
	m_simplifySpin->setValue( settings.value( "simplify", 0.03 ).toDouble() );
	m_addToSceneCheck->setChecked( settings.value( "addToScene", true ).toBool() );
	m_writeDxfCheck->setChecked( settings.value( "writeDxf", true ).toBool() );
	settings.endGroup();
}

void ccLayoutDlg::saveSettings()
{
	QSettings settings;
	settings.beginGroup( "qLayout" );
	settings.setValue( "thickness", m_thicknessSpin->value() );
	settings.setValue( "cellSize", m_cellSizeSpin->value() );
	settings.setValue( "gap", m_gapSpin->value() );
	settings.setValue( "minArea", m_minAreaSpin->value() );
	settings.setValue( "simplify", m_simplifySpin->value() );
	settings.setValue( "addToScene", m_addToSceneCheck->isChecked() );
	settings.setValue( "writeDxf", m_writeDxfCheck->isChecked() );
	settings.endGroup();
}

void ccLayoutDlg::log( const QString& message )
{
	m_logEdit->appendPlainText( message );
	QApplication::processEvents();
}

void ccLayoutDlg::onBrowse()
{
	const QString path = QFileDialog::getSaveFileName(
	    this, "Save layout", m_pathEdit->text(), "AutoCAD DXF (*.dxf)" );
	if ( !path.isEmpty() )
	{
		m_pathEdit->setText( path );
	}
}

// ---------------------------------------------------------------------------
// Occupancy
// ---------------------------------------------------------------------------
bool ccLayoutDlg::buildOccupancy( std::vector<bool>& filled, int& cols, int& rows,
                                  double& originX, double& originY, double& cellSize,
                                  QString& error )
{
	if ( !m_cloud || m_cloud->size() == 0 )
	{
		error = "The cloud is empty.";
		return false;
	}

	cellSize = m_cellSizeSpin->value();

	const ccBBox box = m_cloud->getOwnBB();
	originX = box.minCorner().x;
	originY = box.minCorner().y;

	const long long c = static_cast<long long>( ( box.maxCorner().x - originX ) / cellSize ) + 1;
	const long long r = static_cast<long long>( ( box.maxCorner().y - originY ) / cellSize ) + 1;

	if ( c * r > 100000000LL )
	{
		error = QStringLiteral( "That would need a %1 x %2 grid. Increase the detail value." )
		            .arg( c ).arg( r );
		return false;
	}

	cols = static_cast<int>( c );
	rows = static_cast<int>( r );
	filled.assign( static_cast<size_t>( cols ) * rows, false );

	const double half = m_thicknessSpin->value() / 2.0;
	const double zLow  = m_heightSpin->value() - half;
	const double zHigh = m_heightSpin->value() + half;

	unsigned inSlice = 0;
	for ( unsigned i = 0; i < m_cloud->size(); ++i )
	{
		const CCVector3* P = m_cloud->getPoint( i );
		if ( P->z < zLow || P->z > zHigh )
		{
			continue;
		}

		const int cx = static_cast<int>( ( P->x - originX ) / cellSize );
		const int cy = static_cast<int>( ( P->y - originY ) / cellSize );
		if ( cx < 0 || cx >= cols || cy < 0 || cy >= rows )
		{
			continue;
		}

		filled[static_cast<size_t>( cy ) * cols + cx] = true;
		++inSlice;
	}

	if ( inSlice == 0 )
	{
		error = "No points fall inside that slice. Check the height and thickness.";
		return false;
	}

	log( QStringLiteral( "%1 points in the slice, grid %2 x %3" )
	         .arg( inSlice ).arg( cols ).arg( rows ) );
	return true;
}

void ccLayoutDlg::closeGaps( std::vector<bool>& filled, int cols, int rows, int passes ) const
{
	if ( passes <= 0 )
	{
		return;
	}

	auto grow = [&]( std::vector<bool>& g )
	{
		std::vector<bool> out = g;
		for ( int y = 0; y < rows; ++y )
			for ( int x = 0; x < cols; ++x )
			{
				if ( g[static_cast<size_t>( y ) * cols + x] ) continue;
				bool any = false;
				for ( int dy = -1; dy <= 1 && !any; ++dy )
					for ( int dx = -1; dx <= 1 && !any; ++dx )
					{
						const int nx = x + dx, ny = y + dy;
						if ( nx < 0 || nx >= cols || ny < 0 || ny >= rows ) continue;
						if ( g[static_cast<size_t>( ny ) * cols + nx] ) any = true;
					}
				if ( any ) out[static_cast<size_t>( y ) * cols + x] = true;
			}
		g.swap( out );
	};

	auto shrink = [&]( std::vector<bool>& g )
	{
		std::vector<bool> out = g;
		for ( int y = 0; y < rows; ++y )
			for ( int x = 0; x < cols; ++x )
			{
				if ( !g[static_cast<size_t>( y ) * cols + x] ) continue;
				bool allSet = true;
				for ( int dy = -1; dy <= 1 && allSet; ++dy )
					for ( int dx = -1; dx <= 1 && allSet; ++dx )
					{
						const int nx = x + dx, ny = y + dy;
						if ( nx < 0 || nx >= cols || ny < 0 || ny >= rows ) continue;
						if ( !g[static_cast<size_t>( ny ) * cols + nx] ) allSet = false;
					}
				if ( !allSet ) out[static_cast<size_t>( y ) * cols + x] = false;
			}
		g.swap( out );
	};

	// Grow then shrink by the same amount: holes close, the outline stays put.
	for ( int i = 0; i < passes; ++i ) grow( filled );
	for ( int i = 0; i < passes; ++i ) shrink( filled );
}

void ccLayoutDlg::dropSpecks( std::vector<bool>& filled, int cols, int rows, int minCells ) const
{
	if ( minCells <= 1 )
	{
		return;
	}

	std::vector<bool> visited( filled.size(), false );
	std::vector<int>  stack;
	std::vector<int>  region;

	for ( int start = 0; start < static_cast<int>( filled.size() ); ++start )
	{
		if ( !filled[start] || visited[start] )
		{
			continue;
		}

		region.clear();
		stack.clear();
		stack.push_back( start );
		visited[start] = true;

		while ( !stack.empty() )
		{
			const int index = stack.back();
			stack.pop_back();
			region.push_back( index );

			const int x = index % cols;
			const int y = index / cols;

			for ( int dy = -1; dy <= 1; ++dy )
				for ( int dx = -1; dx <= 1; ++dx )
				{
					const int nx = x + dx, ny = y + dy;
					if ( nx < 0 || nx >= cols || ny < 0 || ny >= rows ) continue;
					const int n = ny * cols + nx;
					if ( filled[n] && !visited[n] )
					{
						visited[n] = true;
						stack.push_back( n );
					}
				}
		}

		if ( static_cast<int>( region.size() ) < minCells )
		{
			for ( int index : region )
			{
				filled[index] = false;
			}
		}
	}
}

// ---------------------------------------------------------------------------
// Tracing
// ---------------------------------------------------------------------------
std::vector<LayoutRing> ccLayoutDlg::traceRings( const std::vector<bool>& filled,
                                                 int cols, int rows,
                                                 double originX, double originY,
                                                 double cellSize ) const
{
	// Every boundary between a filled cell and an empty one contributes one
	// grid-line segment. Chain those segments end to end and you get closed
	// rings around each region.
	const int cornerCols = cols + 1;

	auto isFilled = [&]( int x, int y ) -> bool
	{
		if ( x < 0 || x >= cols || y < 0 || y >= rows ) return false;
		return filled[static_cast<size_t>( y ) * cols + x];
	};

	// adjacency: corner index -> connected corner indices
	QMap<int, QVector<int>> links;
	auto addEdge = [&]( int ax, int ay, int bx, int by )
	{
		const int a = ay * cornerCols + ax;
		const int b = by * cornerCols + bx;
		links[a].push_back( b );
		links[b].push_back( a );
	};

	for ( int y = 0; y < rows; ++y )
	{
		for ( int x = 0; x < cols; ++x )
		{
			if ( !isFilled( x, y ) ) continue;

			if ( !isFilled( x - 1, y ) ) addEdge( x,     y,     x,     y + 1 );
			if ( !isFilled( x + 1, y ) ) addEdge( x + 1, y,     x + 1, y + 1 );
			if ( !isFilled( x, y - 1 ) ) addEdge( x,     y,     x + 1, y     );
			if ( !isFilled( x, y + 1 ) ) addEdge( x,     y + 1, x + 1, y + 1 );
		}
	}

	std::vector<LayoutRing> rings;
	QMap<int, QVector<int>> remaining = links;

	while ( !remaining.isEmpty() )
	{
		auto it = remaining.begin();
		while ( it != remaining.end() && it.value().isEmpty() )
		{
			it = remaining.erase( it );
		}
		if ( it == remaining.end() )
		{
			break;
		}

		const int start = it.key();
		int current = start;
		LayoutRing ring;

		while ( true )
		{
			ring.x.push_back( originX + ( current % cornerCols ) * cellSize );
			ring.y.push_back( originY + ( current / cornerCols ) * cellSize );

			QVector<int>& outgoing = remaining[current];
			if ( outgoing.isEmpty() )
			{
				break;
			}

			const int next = outgoing.takeFirst();

			// remove the twin so we never walk the same edge backwards
			QVector<int>& back = remaining[next];
			const int at = back.indexOf( current );
			if ( at >= 0 )
			{
				back.remove( at );
			}

			current = next;
			if ( current == start )
			{
				break;
			}
		}

		if ( ring.x.size() >= 4 )
		{
			rings.push_back( ring );
		}
	}

	return rings;
}

LayoutRing ccLayoutDlg::simplify( const LayoutRing& ring, double tolerance )
{
	const int n = static_cast<int>( ring.x.size() );
	if ( tolerance <= 0.0 || n < 3 )
	{
		return ring;
	}

	std::vector<bool> keep( n, false );
	keep.front() = true;
	keep.back()  = true;

	std::vector<std::pair<int, int>> spans;
	spans.push_back( { 0, n - 1 } );

	while ( !spans.empty() )
	{
		const auto span = spans.back();
		spans.pop_back();

		const int first = span.first;
		const int last  = span.second;
		if ( last <= first + 1 )
		{
			continue;
		}

		const double ax = ring.x[first], ay = ring.y[first];
		const double bx = ring.x[last],  by = ring.y[last];
		const double dx = bx - ax,       dy = by - ay;
		const double len = std::sqrt( dx * dx + dy * dy );

		double worst = -1.0;
		int    worstAt = first;

		for ( int i = first + 1; i < last; ++i )
		{
			double d;
			if ( len < 1e-12 )
			{
				const double ex = ring.x[i] - ax, ey = ring.y[i] - ay;
				d = std::sqrt( ex * ex + ey * ey );
			}
			else
			{
				d = std::fabs( dy * ring.x[i] - dx * ring.y[i] + bx * ay - by * ax ) / len;
			}

			if ( d > worst )
			{
				worst = d;
				worstAt = i;
			}
		}

		if ( worst > tolerance )
		{
			keep[worstAt] = true;
			spans.push_back( { first, worstAt } );
			spans.push_back( { worstAt, last } );
		}
	}

	LayoutRing out;
	for ( int i = 0; i < n; ++i )
	{
		if ( keep[i] )
		{
			out.x.push_back( ring.x[i] );
			out.y.push_back( ring.y[i] );
		}
	}
	return out;
}

// ---------------------------------------------------------------------------
// Output
// ---------------------------------------------------------------------------
void ccLayoutDlg::addRingsToScene( const std::vector<LayoutRing>& rings, double z )
{
	if ( !m_app )
	{
		return;
	}

	int index = 0;
	for ( const LayoutRing& ring : rings )
	{
		const unsigned n = static_cast<unsigned>( ring.x.size() );
		if ( n < 3 )
		{
			continue;
		}

		ccPointCloud* vertices = new ccPointCloud( "vertices" );
		if ( !vertices->reserve( n ) )
		{
			delete vertices;
			continue;
		}

		for ( unsigned i = 0; i < n; ++i )
		{
			vertices->addPoint( CCVector3( static_cast<PointCoordinateType>( ring.x[i] ),
			                               static_cast<PointCoordinateType>( ring.y[i] ),
			                               static_cast<PointCoordinateType>( z ) ) );
		}

		ccPolyline* poly = new ccPolyline( vertices );
		poly->addChild( vertices );
		vertices->setEnabled( false );

		if ( !poly->reserve( n ) )
		{
			delete poly;
			continue;
		}
		poly->addPointIndex( 0, n );
		poly->setClosed( true );
		poly->setName( QStringLiteral( "Outline %1" ).arg( ++index ) );

		m_app->addToDB( poly );
	}
}

bool ccLayoutDlg::writeDXF( const QString& path, const std::vector<LayoutRing>& rings,
                            double z, QString& error ) const
{
	QFile file( path );
	if ( !file.open( QIODevice::WriteOnly | QIODevice::Text ) )
	{
		error = "Could not open the DXF file for writing.";
		return false;
	}

	QTextStream out( &file );

	// Minimal ASCII DXF: just an ENTITIES section. AutoCAD, Civil 3D and
	// Global Mapper all read this happily.
	out << "0\nSECTION\n2\nENTITIES\n";

	for ( const LayoutRing& ring : rings )
	{
		const int n = static_cast<int>( ring.x.size() );
		if ( n < 3 )
		{
			continue;
		}

		out << "0\nLWPOLYLINE\n";
		out << "8\nLAYOUT\n";          // layer name
		out << "90\n" << n << "\n";    // vertex count
		out << "70\n1\n";              // closed
		out << "38\n" << QString::number( z, 'f', 4 ) << "\n";  // elevation

		for ( int i = 0; i < n; ++i )
		{
			out << "10\n" << QString::number( ring.x[i], 'f', 4 ) << "\n";
			out << "20\n" << QString::number( ring.y[i], 'f', 4 ) << "\n";
		}
	}

	out << "0\nENDSEC\n0\nEOF\n";
	return true;
}

// ---------------------------------------------------------------------------
// Run
// ---------------------------------------------------------------------------
void ccLayoutDlg::onTrace()
{
	saveSettings();
	m_logEdit->clear();

	if ( m_writeDxfCheck->isChecked() && m_pathEdit->text().isEmpty() )
	{
		log( "Choose where to save the DXF, or untick that box." );
		return;
	}

	m_traceButton->setEnabled( false );

	std::vector<bool> filled;
	int cols = 0, rows = 0;
	double originX = 0.0, originY = 0.0, cellSize = 0.0;
	QString error;

	if ( !buildOccupancy( filled, cols, rows, originX, originY, cellSize, error ) )
	{
		log( error );
		m_traceButton->setEnabled( true );
		return;
	}

	if ( m_gapSpin->value() > 0 )
	{
		log( "Closing gaps..." );
		closeGaps( filled, cols, rows, m_gapSpin->value() );
	}

	if ( m_minAreaSpin->value() > 1 )
	{
		log( "Dropping specks..." );
		dropSpecks( filled, cols, rows, m_minAreaSpin->value() );
	}

	log( "Tracing outlines..." );
	std::vector<LayoutRing> rings = traceRings( filled, cols, rows, originX, originY, cellSize );

	if ( rings.empty() )
	{
		log( "Nothing to trace. Try a thicker slice or a coarser detail value." );
		m_traceButton->setEnabled( true );
		return;
	}

	size_t before = 0;
	for ( const LayoutRing& r : rings ) before += r.x.size();

	if ( m_simplifySpin->value() > 0.0 )
	{
		for ( LayoutRing& r : rings )
		{
			r = simplify( r, m_simplifySpin->value() );
		}
	}

	size_t after = 0;
	for ( const LayoutRing& r : rings ) after += r.x.size();

	log( QStringLiteral( "%1 outline(s), %2 vertices (from %3)" )
	         .arg( rings.size() ).arg( after ).arg( before ) );

	const double z = m_heightSpin->value();

	if ( m_addToSceneCheck->isChecked() )
	{
		addRingsToScene( rings, z );
		log( "Added to the scene." );
	}

	if ( m_writeDxfCheck->isChecked() )
	{
		QString path = m_pathEdit->text();
		if ( QFileInfo( path ).suffix().isEmpty() )
		{
			path += ".dxf";
		}

		if ( writeDXF( path, rings, z, error ) )
		{
			log( "Wrote " + QFileInfo( path ).fileName() + " - open this in AutoCAD." );
		}
		else
		{
			log( error );
		}
	}

	if ( m_app )
	{
		m_app->refreshAll();
		m_app->updateUI();
	}

	m_traceButton->setEnabled( true );
}
