//##########################################################################
//#                                                                        #
//#                   LEICA CLOUD MAPPER PLUGIN: qBatch                    #
//#                                                                        #
//##########################################################################

#ifndef CC_BATCH_DLG_HEADER
#define CC_BATCH_DLG_HEADER

#include <QDialog>
#include <QString>
#include <QStringList>

class ccMainAppInterface;
class ccPointCloud;

class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QProgressBar;
class QPushButton;
class QSpinBox;
class QDoubleSpinBox;

//! Batch processing window: pick a folder, pick operations, run.
class ccBatchDlg : public QDialog
{
	Q_OBJECT

public:
	ccBatchDlg( ccMainAppInterface* app, QWidget* parent = nullptr );

protected slots:
	void onBrowseInput();
	void onBrowseOutput();
	void onRun();

protected:
	void loadSettings();
	void saveSettings();
	void log( const QString& message );

	//! Files in the input folder matching the pattern
	QStringList gatherFiles() const;

	//! Runs every enabled operation on one cloud. Returns the result, which
	//! may be a new cloud, or nullptr on failure.
	ccPointCloud* processCloud( ccPointCloud* cloud, QString& error );

	ccMainAppInterface* m_app;

	QLineEdit*      m_inputEdit;
	QLineEdit*      m_outputEdit;
	QLineEdit*      m_patternEdit;

	QCheckBox*      m_subsampleCheck;
	QSpinBox*       m_subsampleSpin;

	QCheckBox*      m_sorCheck;
	QSpinBox*       m_sorNeighboursSpin;
	QDoubleSpinBox* m_sorSigmaSpin;

	QComboBox*      m_formatCombo;
	QLineEdit*      m_suffixEdit;

	QPushButton*    m_runButton;
	QProgressBar*   m_progress;
	QPlainTextEdit* m_logEdit;

	bool m_cancelled;
};

#endif
