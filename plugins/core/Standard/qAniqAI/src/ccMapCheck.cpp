#include "ccMapCheck.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDir>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QRegularExpression>
#include <QSignalBlocker>
#include <QSlider>
#include <QVBoxLayout>

#include <cmath>

namespace
{
	QDoubleSpinBox* numberBox( QWidget* parent, double low, double high, int decimals, double step, const QString& suffix = QString() )
	{
		QDoubleSpinBox* box = new QDoubleSpinBox( parent );
		box->setRange( low, high );
		box->setDecimals( decimals );
		box->setSingleStep( step );
		box->setSuffix( suffix );
		box->setKeyboardTracking( false ); // (a value typed counts when it is finished: Enter or leaving the box)
		box->setAccelerated( true );
		return box;
	}

	QLabel* caption( const QString& text, QWidget* parent )
	{
		QLabel* label = new QLabel( text, parent );
		label->setObjectName( "aiMapCaption" );
		return label;
	}

	double wrapped( double degrees )
	{
		degrees = std::fmod( degrees + 180.0, 360.0 );
		if ( degrees < 0.0 ) degrees += 360.0;
		return degrees - 180.0;
	}
}

ccMapCheckPanel::ccMapCheckPanel( QWidget* parent )
    : QWidget( parent )
{
	setObjectName( "LeicaMapCheck" );
	QVBoxLayout* layout = new QVBoxLayout( this );
	layout->setContentsMargins( 10, 8, 10, 8 );
	layout->setSpacing( 6 );

	m_title = new QLabel( QStringLiteral( "Save a 3D model as KMZ or GDB to check it here." ), this );
	m_title->setObjectName( "aiTitle" );
	m_title->setWordWrap( true );
	layout->addWidget( m_title );
	QLabel* about = new QLabel( QStringLiteral( "Check it before ArcGIS Pro: the 3D view shows it on a satellite photo. Move, turn or resize it here, "
	                                            "choose the folder and the name, then Save writes the files (nothing is saved before)." ),
	                            this );
	about->setObjectName( "aiMapDim" );
	about->setWordWrap( true );
	layout->addWidget( about );

	QGridLayout* grid = new QGridLayout;
	grid->setHorizontalSpacing( 8 );
	grid->setVerticalSpacing( 5 );
	int row = 0;
	// where: latitude / longitude, and steps with the arrows
	m_latBox = numberBox( this, -85.0, 85.0, 7, 0.000005 );
	m_lonBox = numberBox( this, -180.0, 180.0, 7, 0.000005 );
	grid->addWidget( caption( QStringLiteral( "Latitude" ), this ), row, 0 );
	grid->addWidget( m_latBox, row++, 1, 1, 3 );
	grid->addWidget( caption( QStringLiteral( "Longitude" ), this ), row, 0 );
	grid->addWidget( m_lonBox, row++, 1, 1, 3 );
	{
		QHBoxLayout* arrows = new QHBoxLayout;
		arrows->setSpacing( 4 );
		const struct { const char* text; const char* tip; double east, north; } moves[] = {
			{ "◀", "West", -1.0, 0.0 }, { "▲", "North", 0.0, 1.0 }, { "▼", "South", 0.0, -1.0 }, { "▶", "East", 1.0, 0.0 } };
		for ( const auto& m : moves )
		{
			QPushButton* b = new QPushButton( QString::fromUtf8( m.text ), this );
			b->setToolTip( QStringLiteral( "Move it %1 by the step" ).arg( QString::fromLatin1( m.tip ).toLower() ) );
			b->setAutoDefault( false );
			b->setFixedWidth( 34 );
			const double east = m.east, north = m.north;
			connect( b, &QPushButton::clicked, this, [this, east, north]() { nudge( east, north ); } );
			arrows->addWidget( b );
		}
		m_step = new QComboBox( this );
		for ( const char* s : { "0.1 m", "0.5 m", "1 m", "5 m", "10 m" } ) m_step->addItem( QString::fromLatin1( s ) );
		m_step->setCurrentIndex( 2 );
		m_step->setToolTip( QStringLiteral( "How far an arrow moves it" ) );
		arrows->addWidget( m_step );
		arrows->addStretch( 1 );
		grid->addWidget( caption( QStringLiteral( "Move" ), this ), row, 0 );
		grid->addLayout( arrows, row++, 1, 1, 3 );
	}
	// turn and size
	m_turnSlider = new QSlider( Qt::Horizontal, this );
	m_turnSlider->setRange( -360, 360 ); // (half degrees)
	m_turnBox = numberBox( this, -180.0, 180.0, 1, 0.5, QStringLiteral( "°" ) );
	m_turnBox->setWrapping( true );
	m_turnBox->setToolTip( QStringLiteral( "Degrees, clockwise" ) );
	grid->addWidget( caption( QStringLiteral( "Turn" ), this ), row, 0 );
	grid->addWidget( m_turnSlider, row, 1, 1, 2 );
	grid->addWidget( m_turnBox, row++, 3 );
	m_scaleSlider = new QSlider( Qt::Horizontal, this );
	m_scaleSlider->setRange( 10, 300 );
	m_scaleBox = numberBox( this, 1.0, 1000.0, 0, 1.0, QStringLiteral( " %" ) );
	grid->addWidget( caption( QStringLiteral( "Scale" ), this ), row, 0 );
	grid->addWidget( m_scaleSlider, row, 1, 1, 2 );
	grid->addWidget( m_scaleBox, row++, 3 );
	m_widthBox  = numberBox( this, 0.1, 100000.0, 1, 0.5, QStringLiteral( " m" ) );
	m_heightBox = numberBox( this, 0.1, 100000.0, 1, 0.5, QStringLiteral( " m" ) );
	m_depthBox  = numberBox( this, 0.1, 100000.0, 1, 0.5, QStringLiteral( " m" ) );
	m_widthBox->setToolTip( QStringLiteral( "Width - X, east" ) );
	m_heightBox->setToolTip( QStringLiteral( "Height - Y, up" ) );
	m_depthBox->setToolTip( QStringLiteral( "Depth - Z, north" ) );
	grid->addWidget( caption( QStringLiteral( "W · H · D" ), this ), row, 0 );
	grid->addWidget( m_widthBox, row, 1 );
	grid->addWidget( m_heightBox, row, 2 );
	grid->addWidget( m_depthBox, row++, 3 );
	grid->setColumnStretch( 1, 1 );
	grid->setColumnStretch( 2, 1 );
	grid->setColumnStretch( 3, 1 );
	layout->addLayout( grid );

	{
		QHBoxLayout* small = new QHBoxLayout;
		small->setSpacing( 4 );
		QPushButton* turn180 = new QPushButton( QStringLiteral( "Turn 180°" ), this );
		QPushButton* undo    = new QPushButton( QStringLiteral( "Undo my changes" ), this );
		QPushButton* top     = new QPushButton( QStringLiteral( "Top view" ), this );
		for ( QPushButton* b : { turn180, undo, top } )
		{
			b->setAutoDefault( false );
			small->addWidget( b );
		}
		connect( turn180, &QPushButton::clicked, this, [this]()
		{
			m_turn = wrapped( m_turn + 180.0 );
			showValues();
			emit placementChanged();
		} );
		connect( undo, &QPushButton::clicked, this, [this]()
		{
			m_lat = m_lat0;
			m_lon = m_lon0;
			m_turn = 0.0;
			m_k = m_rx = m_ry = m_rz = 1.0;
			showValues();
			emit placementChanged();
		} );
		connect( top, &QPushButton::clicked, this, &ccMapCheckPanel::topViewRequested );
		layout->addLayout( small );
	}
	{
		QHBoxLayout* photo = new QHBoxLayout;
		m_photo = new QCheckBox( QStringLiteral( "Satellite photo under it" ), this );
		m_photo->setChecked( true );
		connect( m_photo, &QCheckBox::toggled, this, &ccMapCheckPanel::photoToggled );
		photo->addWidget( m_photo );
		m_photoNote = new QLabel( this );
		m_photoNote->setObjectName( "aiMapDim" );
		photo->addWidget( m_photoNote, 1 );
		layout->addLayout( photo );
	}
	m_changes = new QLabel( this );
	m_changes->setObjectName( "aiMapDim" );
	m_changes->setWordWrap( true );
	layout->addWidget( m_changes );

	// the height the GDB and the shapefile stand at: ArcGIS's ground when it is known (the scans' heights are GPS ones,
	// about 25 m over the sea level ArcGIS Pro uses in Kuching: the models floated - 30 Oct 2026)
	{
		QHBoxLayout* height = new QHBoxLayout;
		height->setSpacing( 4 );
		height->addWidget( caption( QStringLiteral( "Base height" ), this ) );
		m_baseBox = new QDoubleSpinBox( this );
		m_baseBox->setRange( -1000.0, 9000.0 );
		m_baseBox->setDecimals( 2 );
		m_baseBox->setSingleStep( 0.5 );
		m_baseBox->setSuffix( QStringLiteral( " m" ) );
		m_baseBox->setToolTip( QStringLiteral( "Where the model's lowest point stands in the GDB and the shapefile (above sea level, as ArcGIS Pro's ground)" ) );
		height->addWidget( m_baseBox, 1 );
		m_onGround = new QPushButton( QStringLiteral( "ArcGIS's ground" ), this );
		m_onGround->setAutoDefault( false );
		m_onGround->setEnabled( false );
		connect( m_onGround, &QPushButton::clicked, this, [this]()
		{
			m_base       = m_ground;
			m_baseByHand = false;
			showGround();
		} );
		height->addWidget( m_onGround );
		QPushButton* asScanned = new QPushButton( QStringLiteral( "As scanned" ), this );
		asScanned->setAutoDefault( false );
		connect( asScanned, &QPushButton::clicked, this, [this]()
		{
			m_base       = m_scanBase;
			m_baseByHand = true;
			showGround();
		} );
		height->addWidget( asScanned );
		layout->addLayout( height );
		m_groundNote = new QLabel( this );
		m_groundNote->setObjectName( "aiMapDim" );
		m_groundNote->setWordWrap( true );
		layout->addWidget( m_groundNote );
		connect( m_baseBox, qOverload<double>( &QDoubleSpinBox::valueChanged ), this, [this]( double v )
		{
			m_base       = v;
			m_baseByHand = true;
			showGround();
		} );
	}

	// where Save writes: the folder (typed, or Browse...) and the name, the user's choice (30 Oct 2026: "i want the user
	// manually change the path file for that")
	layout->addWidget( caption( QStringLiteral( "Save to" ), this ) );
	{
		QGridLayout* where = new QGridLayout;
		where->setHorizontalSpacing( 4 );
		where->addWidget( caption( QStringLiteral( "Folder" ), this ), 0, 0 );
		m_folder = new QLineEdit( this );
		m_folder->setPlaceholderText( QStringLiteral( "the folder to save in" ) );
		where->addWidget( m_folder, 0, 1 );
		QPushButton* browse = new QPushButton( QStringLiteral( "Browse..." ), this );
		browse->setAutoDefault( false );
		connect( browse, &QPushButton::clicked, this, [this]()
		{
			const QString chosen = QFileDialog::getExistingDirectory( this, QStringLiteral( "Folder to save the model in" ), m_folder->text() );
			if ( !chosen.isEmpty() ) m_folder->setText( QDir::toNativeSeparators( chosen ) );
		} );
		where->addWidget( browse, 0, 2 );
		where->addWidget( caption( QStringLiteral( "Name" ), this ), 1, 0 );
		m_name = new QLineEdit( this );
		m_name->setPlaceholderText( QStringLiteral( "the file's name (.kmz / .gdb added)" ) );
		where->addWidget( m_name, 1, 1, 1, 2 );
		where->setColumnStretch( 1, 1 );
		layout->addLayout( where );
	}
	m_shp = new QCheckBox( QStringLiteral( "and a shapefile (SHP) beside the GDB" ), this );
	m_shp->setChecked( true );
	layout->addWidget( m_shp );

	{
		QHBoxLayout* save = new QHBoxLayout;
		save->setSpacing( 4 );
		const struct { const char* text; QStringList formats; } saves[] = {
			{ "Save KMZ", { "kmz" } }, { "Save GDB", { "gdb" } }, { "Save both", { "kmz", "gdb" } } };
		for ( const auto& s : saves )
		{
			QPushButton* b = new QPushButton( QString::fromLatin1( s.text ), this );
			b->setObjectName( "aiSend" ); // (the main colour, as the assistant's Send)
			b->setAutoDefault( false );
			const QStringList formats = s.formats;
			connect( b, &QPushButton::clicked, this, [this, formats]() { emit saveRequested( formats ); } );
			save->addWidget( b );
			m_saveButtons << b;
		}
		layout->addLayout( save );
	}
	m_status = new QLabel( this );
	m_status->setObjectName( "aiMapDim" );
	m_status->setWordWrap( true );
	m_status->setTextInteractionFlags( Qt::TextSelectableByMouse );
	layout->addWidget( m_status );

	m_files = new QLabel( QStringLiteral( "not saved yet" ), this );
	m_files->setObjectName( "aiMapFiles" );
	m_files->setWordWrap( true );
	m_files->setTextInteractionFlags( Qt::TextSelectableByMouse );
	layout->addWidget( caption( QStringLiteral( "Saved files" ), this ) );
	layout->addWidget( m_files );
	layout->addStretch( 1 );

	// typed or slid: the numbers kept, the 3D view told
	auto changedBy = [this]( QObject* from )
	{
		showValues( from );
		emit placementChanged();
	};
	connect( m_latBox, qOverload<double>( &QDoubleSpinBox::valueChanged ), this, [=]( double v ) { m_lat = v; changedBy( m_latBox ); } );
	connect( m_lonBox, qOverload<double>( &QDoubleSpinBox::valueChanged ), this, [=]( double v ) { m_lon = v; changedBy( m_lonBox ); } );
	connect( m_turnBox, qOverload<double>( &QDoubleSpinBox::valueChanged ), this, [=]( double v ) { m_turn = wrapped( v ); changedBy( m_turnBox ); } );
	connect( m_turnSlider, &QSlider::valueChanged, this, [=]( int v ) { m_turn = v / 2.0; changedBy( m_turnSlider ); } );
	connect( m_scaleBox, qOverload<double>( &QDoubleSpinBox::valueChanged ), this, [=]( double v ) { if ( v > 0.0 ) m_k = v / 100.0; changedBy( m_scaleBox ); } );
	connect( m_scaleSlider, &QSlider::valueChanged, this, [=]( int v ) { m_k = v / 100.0; changedBy( m_scaleSlider ); } );
	connect( m_widthBox, qOverload<double>( &QDoubleSpinBox::valueChanged ), this, [=]( double v ) { m_rx = v / ( m_east * m_k ); changedBy( m_widthBox ); } );
	connect( m_heightBox, qOverload<double>( &QDoubleSpinBox::valueChanged ), this, [=]( double v ) { m_ry = v / ( m_up * m_k ); changedBy( m_heightBox ); } );
	connect( m_depthBox, qOverload<double>( &QDoubleSpinBox::valueChanged ), this, [=]( double v ) { m_rz = v / ( m_north * m_k ); changedBy( m_depthBox ); } );
	setEnabled( false );
}

void ccMapCheckPanel::setModel( const QString& name, double lat, double lon, double east, double north, double up )
{
	m_title->setText( name );
	m_lat0 = m_lat = lat;
	m_lon0 = m_lon = lon;
	m_east  = std::max( 0.01, east );
	m_north = std::max( 0.01, north );
	m_up    = std::max( 0.01, up );
	m_turn  = 0.0;
	m_k = m_rx = m_ry = m_rz = 1.0;
	// metres in a degree there
	const double r = lat * 3.14159265358979323846 / 180.0;
	m_metresPerLat = 111132.92 - 559.82 * std::cos( 2.0 * r ) + 1.175 * std::cos( 4.0 * r );
	m_metresPerLon = 111412.84 * std::cos( r ) - 93.5 * std::cos( 3.0 * r );
	m_status->clear();
	setEnabled( true );
	showValues();
}

void ccMapCheckPanel::setFiles( const QStringList& files )
{
	m_files->setText( files.isEmpty() ? QStringLiteral( "not saved yet" ) : files.join( '\n' ) );
}

void ccMapCheckPanel::setSaveTo( const QString& folder, const QString& name )
{
	m_folder->setText( folder );
	m_name->setText( name );
}

QString ccMapCheckPanel::folder() const
{
	return QDir::fromNativeSeparators( m_folder->text().trimmed() );
}

QString ccMapCheckPanel::fileName() const
{
	QString name = m_name->text().trimmed();
	name.remove( QRegularExpression( "\\.(kmz|kml|gdb|shp)$", QRegularExpression::CaseInsensitiveOption ) );
	return name;
}

bool ccMapCheckPanel::shpWanted() const
{
	return m_shp && m_shp->isChecked();
}

void ccMapCheckPanel::setScanBase( double metres )
{
	m_scanBase    = metres;
	m_base        = metres;
	m_groundKnown = false;
	m_baseByHand  = false;
	m_onGround->setEnabled( false );
	showGround();
	m_groundNote->setText( QStringLiteral( "As scanned for now - ArcGIS's ground here is being looked up (Esri's World Elevation)..." ) );
}

void ccMapCheckPanel::setGround( double metres )
{
	m_ground      = metres;
	m_groundKnown = true;
	m_onGround->setEnabled( true );
	if ( !m_baseByHand ) m_base = metres;
	showGround();
}

void ccMapCheckPanel::setGroundNote( const QString& text )
{
	m_groundNote->setText( text );
}

void ccMapCheckPanel::showGround()
{
	{
		const QSignalBlocker quiet( m_baseBox );
		m_baseBox->setValue( m_base );
	}
	const double moved = m_base - m_scanBase;
	QString how = std::fabs( moved ) < 0.005 ? QStringLiteral( "as scanned" )
	                                          : QStringLiteral( "%1 %2 m from the scan's height" ).arg( moved < 0 ? "lowered" : "raised" ).arg( std::fabs( moved ), 0, 'f', 1 );
	if ( m_groundKnown )
		m_groundNote->setText( QStringLiteral( "ArcGIS's ground here: %1 m (Esri's World Elevation); the scan's: %2 m. The GDB and the shapefile: %3%4. "
		                                       "(The KMZ stands on Google Earth's ground by itself.)" )
		                           .arg( m_ground, 0, 'f', 1 )
		                           .arg( m_scanBase, 0, 'f', 1 )
		                           .arg( how )
		                           .arg( std::fabs( m_base - m_ground ) < 0.005 ? QStringLiteral( ", on ArcGIS's ground" ) : QString() ) );
	else
		m_groundNote->setText( QStringLiteral( "The GDB and the shapefile: %1 (ArcGIS's ground not known)." ).arg( how ) );
}

void ccMapCheckPanel::setStatus( const QString& text )
{
	m_status->setText( text );
}

void ccMapCheckPanel::setPhotoNote( const QString& text )
{
	m_photoNote->setText( text );
}

void ccMapCheckPanel::setPlacement( double lat, double lon, double turn, double scale )
{
	m_lat  = lat;
	m_lon  = lon;
	m_turn = wrapped( turn );
	m_k    = scale > 0.0 ? scale : 1.0;
	m_rx = m_ry = m_rz = 1.0;
	showValues();
	emit placementChanged();
}

bool ccMapCheckPanel::changed() const
{
	const double moved = std::hypot( ( m_lon - m_lon0 ) * m_metresPerLon, ( m_lat - m_lat0 ) * m_metresPerLat );
	return moved > 0.005 || std::fabs( m_turn ) > 0.005 || std::fabs( sx() - 1.0 ) > 1e-4 || std::fabs( sy() - 1.0 ) > 1e-4 || std::fabs( sz() - 1.0 ) > 1e-4;
}

bool ccMapCheckPanel::photoShown() const
{
	return m_photo && m_photo->isChecked();
}

void ccMapCheckPanel::nudge( double east, double north )
{
	const double step = m_step->currentText().section( ' ', 0, 0 ).toDouble();
	m_lon += east * step / m_metresPerLon;
	m_lat += north * step / m_metresPerLat;
	showValues();
	emit placementChanged();
}

void ccMapCheckPanel::showValues( QObject* except )
{
	auto put = [&]( QDoubleSpinBox* box, double v )
	{
		if ( box == except ) return;
		const QSignalBlocker quiet( box );
		box->setValue( v );
	};
	auto slide = [&]( QSlider* slider, int v )
	{
		if ( slider == except ) return;
		const QSignalBlocker quiet( slider );
		slider->setValue( v );
	};
	put( m_latBox, m_lat );
	put( m_lonBox, m_lon );
	put( m_turnBox, m_turn );
	slide( m_turnSlider, static_cast<int>( std::lround( m_turn * 2.0 ) ) );
	put( m_scaleBox, m_k * 100.0 );
	slide( m_scaleSlider, static_cast<int>( std::lround( m_k * 100.0 ) ) );
	put( m_widthBox, m_east * sx() );
	put( m_heightBox, m_up * sy() );
	put( m_depthBox, m_north * sz() );
	const double moved = std::hypot( ( m_lon - m_lon0 ) * m_metresPerLon, ( m_lat - m_lat0 ) * m_metresPerLat );
	m_changes->setText( changed() ? QStringLiteral( "Changed: moved %1 m, turned %2°, size %3 / %4 / %5 % (W / H / D) - Save to put it in the files." )
	                                    .arg( moved, 0, 'f', 1 )
	                                    .arg( m_turn, 0, 'f', 1 )
	                                    .arg( std::lround( sx() * 100.0 ) )
	                                    .arg( std::lround( sy() * 100.0 ) )
	                                    .arg( std::lround( sz() * 100.0 ) )
	                              : QStringLiteral( "Where Leica has it (not moved, turned or resized)." ) );
}
