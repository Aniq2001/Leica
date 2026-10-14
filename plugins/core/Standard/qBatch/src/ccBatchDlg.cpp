//##########################################################################
//#                                                                        #
//#                   LEICA CLOUD MAPPER PLUGIN: qBatch                    #
//#                                                                        #
//##########################################################################

#include "ccBatchDlg.h"

//Qt
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDir>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QProgressBar>
#include <QPushButton>
#include <QSettings>
#include <QSpinBox>
#include <QVBoxLayout>

//qCC
#include <ccMainAppInterface.h>

//qCC_db
#include <ccHObject.h>
#include <ccPointCloud.h>

//qCC_io
#include <FileIOFilter.h>

//CCCoreLib
#include <CloudSamplingTools.h>
#include <ReferenceCloud.h>

// ---------------------------------------------------------------------------
// Construction
// ---------------------------------------------------------------------------
ccBatchDlg::ccBatchDlg( ccMainAppInterface* app, QWidget* parent )
	: QDialog( parent )
	, m_app( app )
	, m_cancelled( false )
{
	setWindowTitle( "Batch Processor" );
	resize( 700, 640 );

	QVBoxLayout* layout = new QVBoxLayout( this );

	// --- folders ---------------------------------------------------------
	QGroupBox* folderBox = new QGroupBox( "Folders", this );
	QFormLayout* folderForm = new QFormLayout( folderBox );

	{
		QHBoxLayout* row = new QHBoxLayout;
		m_inputEdit = new QLineEdit( this );
		QPushButton* browse = new QPushButton( "Browse...", this );
		row->addWidget( m_inputEdit );
		row->addWidget( browse );
		folderForm->addRow( "Input folder", row );
		connect( browse, &QPushButton::clicked, this, &ccBatchDlg::onBrowseInput );
	}

	{
		QHBoxLayout* row = new QHBoxLayout;
		m_outputEdit = new QLineEdit( this );
		QPushButton* browse = new QPushButton( "Browse...", this );
		row->addWidget( m_outputEdit );
		row->addWidget( browse );
		folderForm->addRow( "Output folder", row );
		connect( browse, &QPushButton::clicked, this, &ccBatchDlg::onBrowseOutput );
	}

	m_patternEdit = new QLineEdit( this );
	m_patternEdit->setToolTip( "Semicolon separated, e.g. *.las;*.laz;*.ply" );
	folderForm->addRow( "File pattern", m_patternEdit );

	layout->addWidget( folderBox );

	// --- operations ------------------------------------------------------
	QGroupBox* opsBox = new QGroupBox( "Operations (applied in this order)", this );
	QFormLayout* opsForm = new QFormLayout( opsBox );

	m_subsampleCheck = new QCheckBox( "Subsample to", this );
	m_subsampleSpin = new QSpinBox( this );
	m_subsampleSpin->setRange( 1000, 100000000 );
	m_subsampleSpin->setSingleStep( 10000 );
	m_subsampleSpin->setSuffix( " points" );
	opsForm->addRow( m_subsampleCheck, m_subsampleSpin );

	m_sorCheck = new QCheckBox( "Remove outliers (SOR)", this );
	opsForm->addRow( m_sorCheck, new QLabel( QString(), this ) );

	m_sorNeighboursSpin = new QSpinBox( this );
	m_sorNeighboursSpin->setRange( 3, 200 );
	opsForm->addRow( "    neighbours", m_sorNeighboursSpin );

	m_sorSigmaSpin = new QDoubleSpinBox( this );
	m_sorSigmaSpin->setRange( 0.1, 10.0 );
	m_sorSigmaSpin->setSingleStep( 0.1 );
	opsForm->addRow( "    sigma multiplier", m_sorSigmaSpin );

	layout->addWidget( opsBox );

	// --- output ----------------------------------------------------------
	QGroupBox* outBox = new QGroupBox( "Output", this );
	QFormLayout* outForm = new QFormLayout( outBox );

	m_formatCombo = new QComboBox( this );
	m_formatCombo->addItem( "Same as input", QString() );
	m_formatCombo->addItem( "LAS", "las" );
	m_formatCombo->addItem( "PLY", "ply" );
	m_formatCombo->addItem( "ASCII (xyz)", "xyz" );
	m_formatCombo->addItem( "CloudCompare (bin)", "bin" );
	outForm->addRow( "Format", m_formatCombo );

	m_suffixEdit = new QLineEdit( this );
	m_suffixEdit->setToolTip( "Added to each output filename. Leave blank to keep the original name." );
	outForm->addRow( "Filename suffix", m_suffixEdit );

	layout->addWidget( outBox );

	// --- run -------------------------------------------------------------
	QHBoxLayout* buttons = new QHBoxLayout;
	m_runButton = new QPushButton( "Run", this );
	m_runButton->setDefault( true );
	buttons->addWidget( m_runButton );

	m_progress = new QProgressBar( this );
	m_progress->setValue( 0 );
	buttons->addWidget( m_progress, 1 );

	QPushButton* closeButton = new QPushButton( "Close", this );
	buttons->addWidget( closeButton );
	layout->addLayout( buttons );

	m_logEdit = new QPlainTextEdit( this );
	m_logEdit->setReadOnly( true );
	layout->addWidget( m_logEdit, 1 );

	connect( m_runButton, &QPushButton::clicked, this, &ccBatchDlg::onRun );
	connect( closeButton, &QPushButton::clicked, this, &QDialog::accept );

	loadSettings();
}

// ---------------------------------------------------------------------------
// Settings
// ---------------------------------------------------------------------------
void ccBatchDlg::loadSettings()
{
	QSettings settings;
	settings.beginGroup( "qBatch" );
	m_inputEdit->setText( settings.value( "input", QString() ).toString() );
	m_outputEdit->setText( settings.value( "output", QString() ).toString() );
	m_patternEdit->setText( settings.value( "pattern", "*.las;*.laz;*.ply" ).toString() );
	m_subsampleCheck->setChecked( settings.value( "subsample", false ).toBool() );
	m_subsampleSpin->setValue( settings.value( "subsampleCount", 1000000 ).toInt() );
	m_sorCheck->setChecked( settings.value( "sor", false ).toBool() );
	m_sorNeighboursSpin->setValue( settings.value( "sorNeighbours", 6 ).toInt() );
	m_sorSigmaSpin->setValue( settings.value( "sorSigma", 1.0 ).toDouble() );
	m_suffixEdit->setText( settings.value( "suffix", "_processed" ).toString() );
	settings.endGroup();
}

void ccBatchDlg::saveSettings()
{
	QSettings settings;
	settings.beginGroup( "qBatch" );
	settings.setValue( "input", m_inputEdit->text() );
	settings.setValue( "output", m_outputEdit->text() );
	settings.setValue( "pattern", m_patternEdit->text() );
	settings.setValue( "subsample", m_subsampleCheck->isChecked() );
	settings.setValue( "subsampleCount", m_subsampleSpin->value() );
	settings.setValue( "sor", m_sorCheck->isChecked() );
	settings.setValue( "sorNeighbours", m_sorNeighboursSpin->value() );
	settings.setValue( "sorSigma", m_sorSigmaSpin->value() );
	settings.setValue( "suffix", m_suffixEdit->text() );
	settings.endGroup();
}

void ccBatchDlg::log( const QString& message )
{
	m_logEdit->appendPlainText( message );
	QApplication::processEvents();
}

// ---------------------------------------------------------------------------
// Browsing
// ---------------------------------------------------------------------------
void ccBatchDlg::onBrowseInput()
{
	const QString dir = QFileDialog::getExistingDirectory( this, "Input folder", m_inputEdit->text() );
	if ( !dir.isEmpty() )
	{
		m_inputEdit->setText( dir );
	}
}

void ccBatchDlg::onBrowseOutput()
{
	const QString dir = QFileDialog::getExistingDirectory( this, "Output folder", m_outputEdit->text() );
	if ( !dir.isEmpty() )
	{
		m_outputEdit->setText( dir );
	}
}

QStringList ccBatchDlg::gatherFiles() const
{
	QDir dir( m_inputEdit->text() );
	if ( !dir.exists() )
	{
		return QStringList();
	}

	QStringList patterns;
	for ( const QString& piece : m_patternEdit->text().split( ';', Qt::SkipEmptyParts ) )
	{
		patterns << piece.trimmed();
	}
	if ( patterns.isEmpty() )
	{
		patterns << "*.*";
	}

	QStringList files;
	for ( const QString& name : dir.entryList( patterns, QDir::Files, QDir::Name ) )
	{
		files << dir.absoluteFilePath( name );
	}
	return files;
}

// ---------------------------------------------------------------------------
// Processing
// ---------------------------------------------------------------------------
ccPointCloud* ccBatchDlg::processCloud( ccPointCloud* cloud, QString& error )
{
	// 'current' is what we carry forward. 'owned' tracks whether we created it,
	// so we know what to delete as we chain operations.
	ccPointCloud* current = cloud;
	bool owned = false;

	if ( m_sorCheck->isChecked() )
	{
		CCCoreLib::ReferenceCloud* ref = CCCoreLib::CloudSamplingTools::sorFilter(
		    current,
		    m_sorNeighboursSpin->value(),
		    m_sorSigmaSpin->value() );

		if ( !ref )
		{
			error = "outlier removal failed";
			if ( owned ) delete current;
			return nullptr;
		}

		ccPointCloud* filtered = current->partialClone( ref );
		delete ref;

		if ( !filtered )
		{
			error = "could not build the filtered cloud";
			if ( owned ) delete current;
			return nullptr;
		}

		if ( owned ) delete current;
		current = filtered;
		owned = true;
	}

	if ( m_subsampleCheck->isChecked() )
	{
		const unsigned target = static_cast<unsigned>( m_subsampleSpin->value() );

		if ( target < current->size() )
		{
			CCCoreLib::ReferenceCloud* ref =
			    CCCoreLib::CloudSamplingTools::subsampleCloudRandomly( current, target );

			if ( !ref )
			{
				error = "subsampling failed";
				if ( owned ) delete current;
				return nullptr;
			}

			ccPointCloud* reduced = current->partialClone( ref );
			delete ref;

			if ( !reduced )
			{
				error = "could not build the subsampled cloud";
				if ( owned ) delete current;
				return nullptr;
			}

			if ( owned ) delete current;
			current = reduced;
			owned = true;
		}
	}

	// If no operation ran, clone anyway so the caller always owns the result.
	if ( !owned )
	{
		current = cloud->cloneThis();
		if ( !current )
		{
			error = "could not clone the cloud";
			return nullptr;
		}
	}

	return current;
}

void ccBatchDlg::onRun()
{
	saveSettings();
	m_logEdit->clear();

	const QString outputDir = m_outputEdit->text();
	if ( m_inputEdit->text().isEmpty() || outputDir.isEmpty() )
	{
		log( "Pick an input and an output folder first." );
		return;
	}
	if ( !QDir( outputDir ).exists() )
	{
		log( "The output folder does not exist." );
		return;
	}

	const QStringList files = gatherFiles();
	if ( files.isEmpty() )
	{
		log( "No matching files in the input folder." );
		return;
	}

	log( QStringLiteral( "Found %1 file(s)." ).arg( files.size() ) );

	m_runButton->setEnabled( false );
	m_progress->setRange( 0, files.size() );
	m_progress->setValue( 0 );

	const QString forcedExt = m_formatCombo->currentData().toString();
	const QString suffix    = m_suffixEdit->text();

	int done   = 0;
	int failed = 0;

	for ( int i = 0; i < files.size(); ++i )
	{
		const QString path = files.at( i );
		const QFileInfo info( path );
		log( QStringLiteral( "[%1/%2] %3" ).arg( i + 1 ).arg( files.size() ).arg( info.fileName() ) );

		CC_FILE_ERROR loadError = CC_FERR_NO_ERROR;
		FileIOFilter::LoadParameters loadParams;
		loadParams.alwaysDisplayLoadDialog = false;
		loadParams.parentWidget            = this;

		ccHObject* container = FileIOFilter::LoadFromFile( path, loadParams, loadError );
		if ( !container )
		{
			log( "    could not read this file" );
			++failed;
			m_progress->setValue( i + 1 );
			continue;
		}

		// A file can hold several clouds. Process each one.
		ccHObject::Container clouds;
		container->filterChildren( clouds, true, CC_TYPES::POINT_CLOUD );
		if ( container->isA( CC_TYPES::POINT_CLOUD ) )
		{
			clouds.push_back( container );
		}

		if ( clouds.empty() )
		{
			log( "    no point cloud inside" );
			++failed;
			delete container;
			m_progress->setValue( i + 1 );
			continue;
		}

		int part = 0;
		for ( ccHObject* entity : clouds )
		{
			ccPointCloud* cloud = static_cast<ccPointCloud*>( entity );
			const unsigned before = cloud->size();

			QString error;
			ccPointCloud* result = processCloud( cloud, error );
			if ( !result )
			{
				log( "    " + error );
				++failed;
				continue;
			}

			QString ext = forcedExt.isEmpty() ? info.suffix() : forcedExt;
			QString name = info.completeBaseName() + suffix;
			if ( clouds.size() > 1 )
			{
				name += QStringLiteral( "_%1" ).arg( part );
			}

			const QString outPath = QDir( outputDir ).absoluteFilePath( name + "." + ext );

			FileIOFilter::SaveParameters saveParams;
			saveParams.alwaysDisplaySaveDialog = false;
			saveParams.parentWidget            = this;

			FileIOFilter::Shared filter = FileIOFilter::FindBestFilterForExtension( ext );
			CC_FILE_ERROR saveError = CC_FERR_NO_ERROR;

			if ( filter )
			{
				saveError = FileIOFilter::SaveToFile( result, outPath, saveParams, filter );
			}
			else
			{
				saveError = CC_FERR_UNKNOWN_FILE;
			}

			if ( saveError == CC_FERR_NO_ERROR )
			{
				log( QStringLiteral( "    %1 -> %2 points, saved as %3" )
				         .arg( before )
				         .arg( result->size() )
				         .arg( QFileInfo( outPath ).fileName() ) );
				++done;
			}
			else
			{
				log( "    could not write " + QFileInfo( outPath ).fileName() );
				++failed;
			}

			delete result;
			++part;
		}

		delete container;
		m_progress->setValue( i + 1 );
		QApplication::processEvents();
	}

	log( QStringLiteral( "Finished. %1 written, %2 failed." ).arg( done ).arg( failed ) );
	m_runButton->setEnabled( true );
}
