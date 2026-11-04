//##########################################################################
//#                                                                        #
//#                LEICA CLOUD MAPPER PLUGIN: qDsmToDtm                    #
//#                                                                        #
//##########################################################################

#include "qDsmToDtm.h"
#include "ccAniqAIDlg.h"
#if LCM_DONGLE
#include "LcmLicence.h"
#endif

//Qt
#include <QAction>
#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QJsonArray>
#include <QJsonObject>
#include <QLabel>
#include <QLocale>
#include <QMainWindow>
#include <QMessageBox>
#include <QMetaObject>
#include <QPushButton>
#include <QSettings>

//qCC_db
#include <ccPointCloud.h>

//system
#include <algorithm>

qDsmToDtm::qDsmToDtm( QObject* parent )
	: QObject( parent )
	, ccStdPluginInterface( ":/CC/plugin/qDsmToDtm/info.json" )
{
}

void qDsmToDtm::onNewSelection( const ccHObject::Container& selectedEntities )
{
	if ( m_action )
	{
		// a cloud, or a file / group holding one
		bool ok = false;
		for ( ccHObject* obj : selectedEntities )
		{
			if ( obj && ( obj->isA( CC_TYPES::POINT_CLOUD ) || obj->isA( CC_TYPES::HIERARCHY_OBJECT ) ) )
			{
				ok = true;
				break;
			}
		}
		m_action->setEnabled( ok );
	}
}

QList<QAction*> qDsmToDtm::getActions()
{
#if LCM_DONGLE
	// the user edition: not without the licence dongle (the plugin copied into another program too)
	if ( !LcmLicence::ForPlugin() ) return {};
#endif
	if ( !m_action )
	{
		m_action = new QAction( getName(), this );
		m_action->setToolTip( getDescription() );
		m_action->setIcon( getIcon() );

		connect( m_action, &QAction::triggered, this, &qDsmToDtm::doAction );
	}

	return QList<QAction*>{ m_action };
}

// ---------------------------------------------------------------------------
// DSM to DTM from the Extensions menu
// ---------------------------------------------------------------------------
void qDsmToDtm::doAction()
{
	if ( !m_app )
	{
		return;
	}

	// which cloud: the selection, looking inside a selected file or group
	ccPointCloud* cloud = nullptr;
	for ( ccHObject* obj : m_app->getSelectedEntities() )
	{
		if ( !obj ) continue;
		if ( obj->isA( CC_TYPES::POINT_CLOUD ) )
		{
			cloud = static_cast<ccPointCloud*>( obj );
			break;
		}
		ccHObject::Container inside;
		obj->filterChildren( inside, true, CC_TYPES::POINT_CLOUD, true );
		for ( ccHObject* child : inside )
		{
			const ccHObject* parent = child->getParent();
			if ( parent && ( parent->isKindOf( CC_TYPES::MESH ) || parent->isKindOf( CC_TYPES::POLY_LINE ) ) ) continue;
			cloud = static_cast<ccPointCloud*>( child );
			break;
		}
		if ( cloud ) break;
	}
	if ( !cloud )
	{
		QMessageBox::information( m_app->getMainWindow(), "DSM to DTM", "Select the point cloud (or its file) in the DB tree first." );
		return;
	}

	// ---- settings window ----
	QSettings settings;
	settings.beginGroup( "qAniqAI/dsmToDtm" );

	QDialog dialog( m_app->getMainWindow() );
	dialog.setWindowTitle( "DSM to DTM" );
	QFormLayout* form = new QFormLayout( &dialog );

	const bool fromRaster = cloud->hasMetaData( "LCM.rasterCell" );
	QLabel* what = new QLabel( QStringLiteral( "Cloud: <b>%1</b> (%2 points%3)<br>"
	                                            "Takes the buildings and trees off the ground and fills in under them: with the DSM filter "
	                                            "of the photogrammetry suites (as PCI Geomatica's DSM2DTM: object size, gradient, terrain type), "
	                                            "or with CSF, the cloth that settles on the ground of a point cloud." )
	                               .arg( cloud->getName() ).arg( QLocale( QLocale::English ).toString( cloud->size() ) )
	                               .arg( fromRaster ? QStringLiteral( ", a DSM raster" ) : QString() ), &dialog );
	what->setWordWrap( true );
	what->setMinimumWidth( 420 );
	form->addRow( what );

	QComboBox* method = new QComboBox( &dialog );
	method->addItems( { "DSM filter - for DSM rasters and photogrammetry (as PCI DSM2DTM)", "CSF ground filter - for lidar point clouds" } );
	method->setCurrentIndex( settings.value( fromRaster ? "methodRaster" : "methodCloud", fromRaster ? 0 : 1 ).toInt() );
	form->addRow( "Method", method );

	QComboBox* terrain = new QComboBox( &dialog );
	terrain->addItems( { "Flat", "Hilly", "Hilly (aggressive)", "Mountainous" } );
	terrain->setCurrentIndex( settings.value( "filterTerrain", 1 ).toInt() );
	form->addRow( "Terrain type", terrain );

	QDoubleSpinBox* objectSize = new QDoubleSpinBox( &dialog );
	objectSize->setRange( 2.0, 2000.0 ); objectSize->setDecimals( 0 ); objectSize->setSuffix( " m" );
	objectSize->setValue( settings.value( "objectSize", 100.0 ).toDouble() );
	objectSize->setToolTip( "The largest building or stand of trees to take out. Too large can take the tops off hills." );
	form->addRow( "Object size", objectSize );

	QDoubleSpinBox* gradient = new QDoubleSpinBox( &dialog );
	gradient->setRange( 1.0, 89.0 ); gradient->setDecimals( 0 ); gradient->setSuffix( " °" );
	gradient->setValue( settings.value( "gradient", 35.0 ).toDouble() );
	gradient->setToolTip( "A part whose sides are gentler than this all round is a hill and stays. About 25 for flat towns, 30-40 mixed, 50 rugged." );
	form->addRow( "Gradient", gradient );

	QDoubleSpinBox* median = new QDoubleSpinBox( &dialog );
	median->setRange( 0.0, 31.0 ); median->setDecimals( 0 ); median->setSingleStep( 2.0 ); median->setSpecialValueText( "none" );
	median->setValue( settings.value( "median", 7.0 ).toDouble() );
	median->setToolTip( "Final smoothing: a hybrid median of this many cells (keeps breaklines). 7 to 11 is usual." );
	form->addRow( "Median filter", median );

	QCheckBox* bumps = new QCheckBox( "Bump and pit filters (7, 5): small bumps and pits left", &dialog );
	bumps->setChecked( settings.value( "bumpsPits", false ).toBool() );
	form->addRow( bumps );

	QCheckBox* dsm = new QCheckBox( "Also a clean DSM (and the height above ground grid when saving GeoTIFF)", &dialog );
	dsm->setChecked( settings.value( "dsmToo", false ).toBool() );
	form->addRow( dsm );

	QDoubleSpinBox* cell = new QDoubleSpinBox( &dialog );
	cell->setRange( 0.01, 100.0 ); cell->setDecimals( 2 ); cell->setSuffix( " m" );
	// a DSM raster: its own cell size (a finer one would only repeat its cells)
	cell->setValue( cloud->hasMetaData( "LCM.rasterCell" ) ? std::max( 0.01, cloud->getMetaData( "LCM.rasterCell" ).toDouble() )
	                                                     : settings.value( "cellSize", 1.0 ).toDouble() );
	form->addRow( "Grid cell size", cell );

	QComboBox* scene = new QComboBox( &dialog );
	scene->addItems( { "Steep slope (forest, hills, quarries)", "Relief (general)", "Flat (urban, roads)" } );
	scene->setCurrentIndex( settings.value( "rigidness", 2 ).toInt() - 1 );
	form->addRow( "CSF terrain", scene );

	QDoubleSpinBox* cloth = new QDoubleSpinBox( &dialog );
	// "auto": the assistant picks the cloth by the scan's density (2 m on a dense scan, 1 m otherwise) and runs it again
	// finer on steep ground. A fixed 1 m cloth on a dense photogrammetry scan let it sink into the hollow matched through a
	// glass roof (kch_cbd_2: the 5 m "basement" the assistant takes out came back from this menu)
	cloth->setRange( 0.0, 20.0 ); cloth->setDecimals( 2 ); cloth->setSuffix( " m" ); cloth->setSpecialValueText( "auto (by the scan's density)" );
	cloth->setValue( settings.value( "clothResolutionAuto", 0.0 ).toDouble() );
	form->addRow( "CSF cloth resolution", cloth );

	QDoubleSpinBox* threshold = new QDoubleSpinBox( &dialog );
	threshold->setRange( 0.05, 5.0 ); threshold->setDecimals( 2 ); threshold->setSuffix( " m" );
	threshold->setValue( settings.value( "classThreshold", 0.5 ).toDouble() );
	form->addRow( "Ground threshold", threshold );

	QComboBox* statistic = new QComboBox( &dialog );
	statistic->addItems( { "Lowest point per cell (vegetated ground)", "Mean height per cell (bare ground)" } );
	statistic->setCurrentIndex( settings.value( "statistic", 0 ).toInt() );
	form->addRow( "Cell height", statistic );

	QDoubleSpinBox* contour = new QDoubleSpinBox( &dialog );
	contour->setRange( 0.0, 100.0 ); contour->setDecimals( 2 ); contour->setSuffix( " m" ); contour->setSpecialValueText( "none" );
	contour->setValue( settings.value( "contourInterval", 0.0 ).toDouble() );
	form->addRow( "Contour interval", contour );

	QCheckBox* heights = new QCheckBox( "Add \"Height above ground\" to the original cloud", &dialog );
	heights->setChecked( settings.value( "heightAboveGround", false ).toBool() );
	form->addRow( heights );

	QComboBox* save = new QComboBox( &dialog );
	save->addItems( { "Do not save (results go into the tree)", "Save the DTM as LAS", "Save the DTM as Arc ASCII grid (.asc)", "Save both",
	                  "Save GeoTIFF (DTM, and DSM / nDSM when asked; a before / after picture)" } );
	save->setCurrentIndex( settings.value( "saveAs", 0 ).toInt() );
	form->addRow( "Save", save );

	// the settings of the method chosen only
	auto showMethod = [=]( int m )
	{
		const bool f = m == 0;
		for ( QWidget* w : std::initializer_list<QWidget*>{ terrain, objectSize, gradient, median, bumps, dsm } ) form->setRowVisible( w, f );
		for ( QWidget* w : std::initializer_list<QWidget*>{ scene, cloth, threshold, statistic } ) form->setRowVisible( w, !f );
	};
	showMethod( method->currentIndex() );
	QObject::connect( method, QOverload<int>::of( &QComboBox::currentIndexChanged ), &dialog, showMethod );
	// a terrain type sets the tutorials' values
	QObject::connect( terrain, QOverload<int>::of( &QComboBox::currentIndexChanged ), &dialog, [=]( int t )
	{
		static const double sizes[] = { 150.0, 100.0, 150.0, 80.0 }, gradients[] = { 25.0, 35.0, 30.0, 50.0 };
		objectSize->setValue( sizes[std::max( 0, std::min( 3, t ) )] );
		gradient->setValue( gradients[std::max( 0, std::min( 3, t ) )] );
	} );

	QDialogButtonBox* buttons = new QDialogButtonBox( QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog );
	buttons->button( QDialogButtonBox::Ok )->setText( "Run" );
	form->addRow( buttons );
	connect( buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept );
	connect( buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject );

	if ( dialog.exec() != QDialog::Accepted )
	{
		settings.endGroup();
		return;
	}

	settings.setValue( "cellSize", cell->value() );
	settings.setValue( "rigidness", scene->currentIndex() + 1 );
	settings.setValue( "clothResolutionAuto", cloth->value() );
	settings.setValue( "classThreshold", threshold->value() );
	settings.setValue( "statistic", statistic->currentIndex() );
	settings.setValue( "contourInterval", contour->value() );
	settings.setValue( "heightAboveGround", heights->isChecked() );
	settings.setValue( "saveAs", save->currentIndex() );
	settings.setValue( fromRaster ? "methodRaster" : "methodCloud", method->currentIndex() );
	settings.setValue( "filterTerrain", terrain->currentIndex() );
	settings.setValue( "objectSize", objectSize->value() );
	settings.setValue( "gradient", gradient->value() );
	settings.setValue( "median", median->value() );
	settings.setValue( "bumpsPits", bumps->isChecked() );
	settings.setValue( "dsmToo", dsm->isChecked() );
	settings.endGroup();

	// ---- the same operation the assistant runs ----
	QJsonObject action;
	action["operation"]           = "dsm_to_dtm";
	action["cell_size"]           = cell->value();
	if ( method->currentIndex() == 0 )
	{
		static const char* terrains[] = { "flat", "hilly", "hilly_aggressive", "mountainous" };
		action["method"]      = "filter";
		action["terrain"]     = terrains[std::max( 0, std::min( 3, terrain->currentIndex() ) )];
		action["object_size"] = objectSize->value();
		action["gradient"]    = gradient->value();
		action["median"]      = static_cast<int>( median->value() );
		if ( bumps->isChecked() )
		{
			action["bump"] = QJsonArray{ 7, 5 };
			action["pit"]  = QJsonArray{ 7, 5 };
		}
		if ( dsm->isChecked() ) { action["dsm"] = true; action["ndsm"] = true; }
	}
	else
	{
		action["method"]           = "csf";
		action["rigidness"]        = scene->currentIndex() + 1;
		if ( cloth->value() > 0.0 ) action["cloth_resolution"] = cloth->value();
		action["class_threshold"]  = threshold->value();
		action["statistic"]        = statistic->currentIndex() == 0 ? "lowest" : "mean";
	}
	action["contour_interval"]    = contour->value();
	action["height_above_ground"] = heights->isChecked();
	static const char* saveModes[] = { "none", "las", "asc", "both", "tif" };
	action["save_as"]             = saveModes[std::max( 0, std::min( 4, save->currentIndex() ) )];

	// the same code the assistant runs. Preferably through the assistant itself (the Gemini AI
	// Assistant plugin), found by name: its panel shows the report and the run goes on the
	// application's Undo / Redo list, so Ctrl+Z takes it back. Without it, a panel of our own.
	m_app->setSelectedInDB( cloud, true );
	QString error;
	QDialog* assistant = m_app->getMainWindow() ? m_app->getMainWindow()->findChild<QDialog*>( "LeicaAIAssistant" ) : nullptr;
	if ( !assistant || !QMetaObject::invokeMethod( assistant, "runFromMenu", Qt::DirectConnection,
	                                                Q_RETURN_ARG( QString, error ), Q_ARG( QJsonObject, action ) ) )
	{
		if ( !m_runner )
		{
			m_runner = new ccAniqAIDlg( m_app, m_app->getMainWindow() );
			m_runner->setWindowTitle( "DSM to DTM" );
		}
		m_runner->show();
		m_runner->raise();
		m_runner->runNow( action, error );
	}
	if ( !error.isEmpty() && error != "Save cancelled." )
	{
		QMessageBox::warning( m_app->getMainWindow(), "DSM to DTM", error );
	}
}
