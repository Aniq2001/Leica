//##########################################################################
//#                                                                        #
//#                    LEICA CLOUD MAPPER PLUGIN: qDTM                     #
//#                                                                        #
//##########################################################################

#include "ccDTMDlg.h"

//Qt
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSettings>
#include <QTextStream>
#include <QVBoxLayout>
#include <QFile>

//qCC
#include <ccMainAppInterface.h>

//qCC_db
#include <ccPointCloud.h>

#include <cmath>
#include <limits>

static const double NODATA = -9999.0;

// ---------------------------------------------------------------------------
// Construction
// ---------------------------------------------------------------------------
ccDTMDlg::ccDTMDlg( ccMainAppInterface* app, ccPointCloud* cloud, QWidget* parent )
	: QDialog( parent )
	, m_app( app )
	, m_cloud( cloud )
{
	setWindowTitle( "DTM Export" );
	resize( 620, 560 );

	QVBoxLayout* layout = new QVBoxLayout( this );

	m_cloudLabel = new QLabel( this );
	m_cloudLabel->setStyleSheet( "color: gray;" );
	layout->addWidget( m_cloudLabel );

	// --- grid ------------------------------------------------------------
	QGroupBox* gridBox = new QGroupBox( "Grid", this );
	QFormLayout* gridForm = new QFormLayout( gridBox );

	m_cellSizeSpin = new QDoubleSpinBox( this );
	m_cellSizeSpin->setRange( 0.01, 1000.0 );
	m_cellSizeSpin->setDecimals( 3 );
	m_cellSizeSpin->setSingleStep( 0.25 );
	m_cellSizeSpin->setSuffix( " units" );
	gridForm->addRow( "Cell size", m_cellSizeSpin );

	m_statCombo = new QComboBox( this );
	m_statCombo->addItem( "Lowest point (normal for terrain)", "min" );
	m_statCombo->addItem( "Average of points", "avg" );
	m_statCombo->addItem( "Highest point (surface model)", "max" );
	gridForm->addRow( "Cell height from", m_statCombo );

	m_fillCheck = new QCheckBox( "Fill empty cells from neighbours", this );
	gridForm->addRow( QString(), m_fillCheck );

	m_estimateLabel = new QLabel( this );
	gridForm->addRow( "Grid size", m_estimateLabel );

	layout->addWidget( gridBox );

	// --- output ----------------------------------------------------------
	QGroupBox* outBox = new QGroupBox( "Output", this );
	QFormLayout* outForm = new QFormLayout( outBox );

	m_formatCombo = new QComboBox( this );
	m_formatCombo->addItem( "Arc ASCII Grid (*.asc)", "asc" );
	m_formatCombo->addItem( "Surfer ASCII Grid (*.grd)", "grd" );
	m_formatCombo->addItem( "XYZ points (*.xyz)", "xyz" );
	outForm->addRow( "Format", m_formatCombo );

	{
		QHBoxLayout* row = new QHBoxLayout;
		m_pathEdit = new QLineEdit( this );
		QPushButton* browse = new QPushButton( "Browse...", this );
		row->addWidget( m_pathEdit );
		row->addWidget( browse );
		outForm->addRow( "File", row );
		connect( browse, &QPushButton::clicked, this, &ccDTMDlg::onBrowse );
	}

	// --- shaded relief ---------------------------------------------------
	m_hillshadeCheck = new QCheckBox( "Export shaded relief instead of elevations", this );
	outForm->addRow( QString(), m_hillshadeCheck );

	m_sunAzimuthSpin = new QDoubleSpinBox( this );
	m_sunAzimuthSpin->setRange( 0.0, 360.0 );
	m_sunAzimuthSpin->setSuffix( " deg" );
	outForm->addRow( "    sun direction", m_sunAzimuthSpin );

	m_sunAltitudeSpin = new QDoubleSpinBox( this );
	m_sunAltitudeSpin->setRange( 1.0, 89.0 );
	m_sunAltitudeSpin->setSuffix( " deg above horizon" );
	outForm->addRow( "    sun height", m_sunAltitudeSpin );

	layout->addWidget( outBox );

	// --- buttons ---------------------------------------------------------
	QHBoxLayout* buttons = new QHBoxLayout;
	m_exportButton = new QPushButton( "Export", this );
	m_exportButton->setDefault( true );
	buttons->addWidget( m_exportButton );
	buttons->addStretch( 1 );

	QPushButton* closeButton = new QPushButton( "Close", this );
	buttons->addWidget( closeButton );
	layout->addLayout( buttons );

	m_logEdit = new QPlainTextEdit( this );
	m_logEdit->setReadOnly( true );
	layout->addWidget( m_logEdit, 1 );

	connect( m_exportButton, &QPushButton::clicked, this, &ccDTMDlg::onExport );
	connect( closeButton,    &QPushButton::clicked, this, &QDialog::accept );
	connect( m_cellSizeSpin, QOverload<double>::of( &QDoubleSpinBox::valueChanged ),
	         this, &ccDTMDlg::updateEstimate );

	loadSettings();

	if ( m_cloud )
	{
		const ccBBox box = m_cloud->getOwnBB();
		const CCVector3 d = box.getDiagVec();
		m_cloudLabel->setText( QStringLiteral( "\"%1\" - %2 points, extent %3 x %4 units" )
		                           .arg( m_cloud->getName() )
		                           .arg( m_cloud->size() )
		                           .arg( d.x, 0, 'f', 2 )
		                           .arg( d.y, 0, 'f', 2 ) );
	}

	updateEstimate();
}

void ccDTMDlg::loadSettings()
{
	QSettings settings;
	settings.beginGroup( "qDTM" );
	m_cellSizeSpin->setValue( settings.value( "cellSize", 1.0 ).toDouble() );
	m_statCombo->setCurrentIndex( settings.value( "stat", 0 ).toInt() );
	m_fillCheck->setChecked( settings.value( "fill", true ).toBool() );
	m_formatCombo->setCurrentIndex( settings.value( "format", 0 ).toInt() );
	m_hillshadeCheck->setChecked( settings.value( "hillshade", false ).toBool() );
	m_sunAzimuthSpin->setValue( settings.value( "sunAzimuth", 315.0 ).toDouble() );
	m_sunAltitudeSpin->setValue( settings.value( "sunAltitude", 45.0 ).toDouble() );
	settings.endGroup();
}

void ccDTMDlg::saveSettings()
{
	QSettings settings;
	settings.beginGroup( "qDTM" );
	settings.setValue( "cellSize", m_cellSizeSpin->value() );
	settings.setValue( "stat", m_statCombo->currentIndex() );
	settings.setValue( "fill", m_fillCheck->isChecked() );
	settings.setValue( "format", m_formatCombo->currentIndex() );
	settings.setValue( "hillshade", m_hillshadeCheck->isChecked() );
	settings.setValue( "sunAzimuth", m_sunAzimuthSpin->value() );
	settings.setValue( "sunAltitude", m_sunAltitudeSpin->value() );
	settings.endGroup();
}

void ccDTMDlg::log( const QString& message )
{
	m_logEdit->appendPlainText( message );
	QApplication::processEvents();
}

void ccDTMDlg::updateEstimate()
{
	if ( !m_cloud )
	{
		return;
	}

	const ccBBox box = m_cloud->getOwnBB();
	const CCVector3 d = box.getDiagVec();
	const double cell = m_cellSizeSpin->value();

	const long long cols = static_cast<long long>( d.x / cell ) + 1;
	const long long rows = static_cast<long long>( d.y / cell ) + 1;

	m_estimateLabel->setText( QStringLiteral( "%1 x %2 cells (%3 total)" )
	                              .arg( cols ).arg( rows ).arg( cols * rows ) );
}

void ccDTMDlg::onBrowse()
{
	const QString ext = m_formatCombo->currentData().toString();
	const QString path = QFileDialog::getSaveFileName(
	    this, "Save terrain model", m_pathEdit->text(),
	    QStringLiteral( "Grid (*.%1)" ).arg( ext ) );

	if ( !path.isEmpty() )
	{
		m_pathEdit->setText( path );
	}
}

// ---------------------------------------------------------------------------
// Gridding
// ---------------------------------------------------------------------------
bool ccDTMDlg::buildGrid( std::vector<double>& grid,
                          int& cols, int& rows,
                          double& originX, double& originY,
                          double& cellSize,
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

	const double width  = box.maxCorner().x - originX;
	const double height = box.maxCorner().y - originY;

	const long long c = static_cast<long long>( width  / cellSize ) + 1;
	const long long r = static_cast<long long>( height / cellSize ) + 1;

	if ( c < 1 || r < 1 )
	{
		error = "The cloud has no extent in X or Y.";
		return false;
	}
	if ( c * r > 200000000LL )
	{
		error = QStringLiteral( "That grid would be %1 x %2 cells. Use a larger cell size." )
		            .arg( c ).arg( r );
		return false;
	}

	cols = static_cast<int>( c );
	rows = static_cast<int>( r );

	const QString stat = m_statCombo->currentData().toString();
	const bool wantMin = ( stat == "min" );
	const bool wantMax = ( stat == "max" );

	std::vector<double> sums;
	std::vector<int>    counts;

	grid.assign( static_cast<size_t>( cols ) * rows, NODATA );
	if ( !wantMin && !wantMax )
	{
		sums.assign( grid.size(), 0.0 );
		counts.assign( grid.size(), 0 );
	}

	for ( unsigned i = 0; i < m_cloud->size(); ++i )
	{
		const CCVector3* P = m_cloud->getPoint( i );

		const int cx = static_cast<int>( ( P->x - originX ) / cellSize );
		const int cy = static_cast<int>( ( P->y - originY ) / cellSize );

		if ( cx < 0 || cx >= cols || cy < 0 || cy >= rows )
		{
			continue;
		}

		const size_t index = static_cast<size_t>( cy ) * cols + cx;
		const double z = P->z;

		if ( wantMin )
		{
			if ( grid[index] == NODATA || z < grid[index] ) grid[index] = z;
		}
		else if ( wantMax )
		{
			if ( grid[index] == NODATA || z > grid[index] ) grid[index] = z;
		}
		else
		{
			sums[index] += z;
			counts[index] += 1;
		}
	}

	if ( !wantMin && !wantMax )
	{
		for ( size_t i = 0; i < grid.size(); ++i )
		{
			grid[i] = counts[i] > 0 ? sums[i] / counts[i] : NODATA;
		}
	}

	if ( m_fillCheck->isChecked() )
	{
		fillHoles( grid, cols, rows );
	}

	return true;
}

void ccDTMDlg::fillHoles( std::vector<double>& grid, int cols, int rows ) const
{
	// Several gentle passes: each empty cell takes the average of whatever
	// filled neighbours it has. Small gaps close, large voids stay empty.
	for ( int pass = 0; pass < 4; ++pass )
	{
		std::vector<double> next = grid;
		bool changed = false;

		for ( int y = 0; y < rows; ++y )
		{
			for ( int x = 0; x < cols; ++x )
			{
				const size_t index = static_cast<size_t>( y ) * cols + x;
				if ( grid[index] != NODATA )
				{
					continue;
				}

				double sum = 0.0;
				int    n   = 0;

				for ( int dy = -1; dy <= 1; ++dy )
				{
					for ( int dx = -1; dx <= 1; ++dx )
					{
						const int nx = x + dx;
						const int ny = y + dy;
						if ( nx < 0 || nx >= cols || ny < 0 || ny >= rows )
						{
							continue;
						}
						const double v = grid[static_cast<size_t>( ny ) * cols + nx];
						if ( v != NODATA )
						{
							sum += v;
							++n;
						}
					}
				}

				if ( n >= 3 )
				{
					next[index] = sum / n;
					changed = true;
				}
			}
		}

		grid.swap( next );
		if ( !changed )
		{
			break;
		}
	}
}

// ---------------------------------------------------------------------------
// Shaded relief
// ---------------------------------------------------------------------------
std::vector<double> ccDTMDlg::computeHillshade( const std::vector<double>& grid,
                                                int cols, int rows,
                                                double cellSize ) const
{
	// Standard hillshade: work out the slope and the direction it faces at
	// each cell, then see how much light a sun in the given position casts
	// on it. Result is 0 (full shadow) to 255 (facing the sun square on).
	const double toRad = 3.14159265358979323846 / 180.0;
	const double zenith  = ( 90.0 - m_sunAltitudeSpin->value() ) * toRad;
	// Compass bearing to mathematical angle
	const double azimuth = ( 360.0 - m_sunAzimuthSpin->value() + 90.0 ) * toRad;

	std::vector<double> shade( grid.size(), NODATA );

	auto at = [&]( int x, int y ) -> double
	{
		if ( x < 0 ) x = 0;
		if ( y < 0 ) y = 0;
		if ( x >= cols ) x = cols - 1;
		if ( y >= rows ) y = rows - 1;
		return grid[static_cast<size_t>( y ) * cols + x];
	};

	for ( int y = 0; y < rows; ++y )
	{
		for ( int x = 0; x < cols; ++x )
		{
			const size_t index = static_cast<size_t>( y ) * cols + x;
			if ( grid[index] == NODATA )
			{
				continue;
			}

			// 3x3 window. Any empty neighbour falls back to the centre value,
			// which flattens the slope there rather than inventing a cliff.
			double z[9];
			int k = 0;
			bool ok = true;
			for ( int dy = 1; dy >= -1; --dy )
			{
				for ( int dx = -1; dx <= 1; ++dx )
				{
					double v = at( x + dx, y + dy );
					if ( v == NODATA ) v = grid[index];
					z[k++] = v;
				}
			}
			if ( !ok )
			{
				continue;
			}

			// Horn's method
			const double dzdx = ( ( z[2] + 2 * z[5] + z[8] ) - ( z[0] + 2 * z[3] + z[6] ) )
			                    / ( 8.0 * cellSize );
			const double dzdy = ( ( z[6] + 2 * z[7] + z[8] ) - ( z[0] + 2 * z[1] + z[2] ) )
			                    / ( 8.0 * cellSize );

			const double slope  = std::atan( std::sqrt( dzdx * dzdx + dzdy * dzdy ) );
			const double aspect = std::atan2( dzdy, -dzdx );

			double value = 255.0 * ( ( std::cos( zenith ) * std::cos( slope ) )
			                       + ( std::sin( zenith ) * std::sin( slope )
			                           * std::cos( azimuth - aspect ) ) );

			if ( value < 0.0 )   value = 0.0;
			if ( value > 255.0 ) value = 255.0;

			shade[index] = value;
		}
	}

	return shade;
}

// ---------------------------------------------------------------------------
// Writers
// ---------------------------------------------------------------------------
bool ccDTMDlg::writeArcAscii( const QString& path, const std::vector<double>& grid,
                              int cols, int rows, double originX, double originY,
                              double cellSize, QString& error ) const
{
	QFile file( path );
	if ( !file.open( QIODevice::WriteOnly | QIODevice::Text ) )
	{
		error = "Could not open the output file for writing.";
		return false;
	}

	QTextStream out( &file );
	out << "ncols " << cols << "\n";
	out << "nrows " << rows << "\n";
	out << "xllcorner " << QString::number( originX, 'f', 6 ) << "\n";
	out << "yllcorner " << QString::number( originY, 'f', 6 ) << "\n";
	out << "cellsize " << QString::number( cellSize, 'f', 6 ) << "\n";
	out << "NODATA_value " << QString::number( NODATA, 'f', 1 ) << "\n";

	// Arc grids are written top row first, so walk Y backwards.
	for ( int y = rows - 1; y >= 0; --y )
	{
		QString line;
		line.reserve( cols * 10 );
		for ( int x = 0; x < cols; ++x )
		{
			if ( x != 0 )
			{
				line += ' ';
			}
			line += QString::number( grid[static_cast<size_t>( y ) * cols + x], 'f', 3 );
		}
		out << line << "\n";
	}

	return true;
}

bool ccDTMDlg::writeSurferAscii( const QString& path, const std::vector<double>& grid,
                                 int cols, int rows, double originX, double originY,
                                 double cellSize, QString& error ) const
{
	QFile file( path );
	if ( !file.open( QIODevice::WriteOnly | QIODevice::Text ) )
	{
		error = "Could not open the output file for writing.";
		return false;
	}

	double zMin =  std::numeric_limits<double>::max();
	double zMax = -std::numeric_limits<double>::max();
	for ( double v : grid )
	{
		if ( v == NODATA ) continue;
		if ( v < zMin ) zMin = v;
		if ( v > zMax ) zMax = v;
	}
	if ( zMin > zMax )
	{
		zMin = zMax = 0.0;
	}

	QTextStream out( &file );
	out << "DSAA\n";
	out << cols << " " << rows << "\n";
	out << QString::number( originX, 'f', 6 ) << " "
	    << QString::number( originX + ( cols - 1 ) * cellSize, 'f', 6 ) << "\n";
	out << QString::number( originY, 'f', 6 ) << " "
	    << QString::number( originY + ( rows - 1 ) * cellSize, 'f', 6 ) << "\n";
	out << QString::number( zMin, 'f', 6 ) << " " << QString::number( zMax, 'f', 6 ) << "\n";

	// Surfer writes bottom row first.
	for ( int y = 0; y < rows; ++y )
	{
		QString line;
		line.reserve( cols * 10 );
		for ( int x = 0; x < cols; ++x )
		{
			const double v = grid[static_cast<size_t>( y ) * cols + x];
			if ( x != 0 )
			{
				line += ' ';
			}
			// Surfer's blanking value
			line += ( v == NODATA ) ? QStringLiteral( "1.70141e+38" )
			                        : QString::number( v, 'f', 3 );
		}
		out << line << "\n";
	}

	return true;
}

bool ccDTMDlg::writeXYZ( const QString& path, const std::vector<double>& grid,
                         int cols, int rows, double originX, double originY,
                         double cellSize, QString& error ) const
{
	QFile file( path );
	if ( !file.open( QIODevice::WriteOnly | QIODevice::Text ) )
	{
		error = "Could not open the output file for writing.";
		return false;
	}

	QTextStream out( &file );
	for ( int y = 0; y < rows; ++y )
	{
		for ( int x = 0; x < cols; ++x )
		{
			const double v = grid[static_cast<size_t>( y ) * cols + x];
			if ( v == NODATA )
			{
				continue;
			}
			out << QString::number( originX + ( x + 0.5 ) * cellSize, 'f', 4 ) << " "
			    << QString::number( originY + ( y + 0.5 ) * cellSize, 'f', 4 ) << " "
			    << QString::number( v, 'f', 3 ) << "\n";
		}
	}

	return true;
}

// ---------------------------------------------------------------------------
// Export
// ---------------------------------------------------------------------------
void ccDTMDlg::onExport()
{
	saveSettings();
	m_logEdit->clear();

	if ( m_pathEdit->text().isEmpty() )
	{
		log( "Choose an output file first." );
		return;
	}

	m_exportButton->setEnabled( false );
	log( "Gridding..." );

	std::vector<double> grid;
	int cols = 0, rows = 0;
	double originX = 0.0, originY = 0.0, cellSize = 0.0;
	QString error;

	if ( !buildGrid( grid, cols, rows, originX, originY, cellSize, error ) )
	{
		log( error );
		m_exportButton->setEnabled( true );
		return;
	}

	int filled = 0;
	for ( double v : grid )
	{
		if ( v != NODATA ) ++filled;
	}

	log( QStringLiteral( "Grid: %1 x %2 cells, %3 filled (%4%)" )
	         .arg( cols ).arg( rows ).arg( filled )
	         .arg( 100.0 * filled / grid.size(), 0, 'f', 1 ) );

	if ( m_hillshadeCheck->isChecked() )
	{
		log( QStringLiteral( "Shading relief (sun at %1 deg, %2 deg up)..." )
		         .arg( m_sunAzimuthSpin->value(), 0, 'f', 0 )
		         .arg( m_sunAltitudeSpin->value(), 0, 'f', 0 ) );
		grid = computeHillshade( grid, cols, rows, cellSize );
	}

	const QString format = m_formatCombo->currentData().toString();
	QString path = m_pathEdit->text();
	if ( QFileInfo( path ).suffix().isEmpty() )
	{
		path += "." + format;
	}

	log( "Writing " + QFileInfo( path ).fileName() + "..." );

	bool ok = false;
	if ( format == "asc" )
	{
		ok = writeArcAscii( path, grid, cols, rows, originX, originY, cellSize, error );
	}
	else if ( format == "grd" )
	{
		ok = writeSurferAscii( path, grid, cols, rows, originX, originY, cellSize, error );
	}
	else
	{
		ok = writeXYZ( path, grid, cols, rows, originX, originY, cellSize, error );
	}

	if ( ok )
	{
		log( "Done. Open this file directly in Global Mapper." );
	}
	else
	{
		log( error );
	}

	m_exportButton->setEnabled( true );
}
