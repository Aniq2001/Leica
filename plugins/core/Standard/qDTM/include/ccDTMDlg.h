//##########################################################################
//#                                                                        #
//#                    LEICA CLOUD MAPPER PLUGIN: qDTM                     #
//#                                                                        #
//##########################################################################

#ifndef CC_DTM_DLG_HEADER
#define CC_DTM_DLG_HEADER

#include <QDialog>
#include <QString>
#include <vector>

class ccMainAppInterface;
class ccPointCloud;

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QPushButton;
class QSpinBox;

//! Grids a cloud to a regular raster and writes it in GIS-readable formats.
class ccDTMDlg : public QDialog
{
	Q_OBJECT

public:
	ccDTMDlg( ccMainAppInterface* app, ccPointCloud* cloud, QWidget* parent = nullptr );

protected slots:
	void onBrowse();
	void onExport();
	void updateEstimate();

protected:
	void loadSettings();
	void saveSettings();
	void log( const QString& message );

	//! Builds the grid. Returns false and fills 'error' on failure.
	bool buildGrid( std::vector<double>& grid,
	                int& cols,
	                int& rows,
	                double& originX,
	                double& originY,
	                double& cellSize,
	                QString& error );

	//! Fills empty cells from their filled neighbours, repeated a few times.
	void fillHoles( std::vector<double>& grid, int cols, int rows ) const;

	bool writeArcAscii( const QString& path, const std::vector<double>& grid,
	                    int cols, int rows, double originX, double originY,
	                    double cellSize, QString& error ) const;

	bool writeSurferAscii( const QString& path, const std::vector<double>& grid,
	                       int cols, int rows, double originX, double originY,
	                       double cellSize, QString& error ) const;

	bool writeXYZ( const QString& path, const std::vector<double>& grid,
	               int cols, int rows, double originX, double originY,
	               double cellSize, QString& error ) const;

	//! Turns an elevation grid into a shaded relief grid (0-255).
	std::vector<double> computeHillshade( const std::vector<double>& grid,
	                                      int cols, int rows, double cellSize ) const;

	ccMainAppInterface* m_app;
	ccPointCloud*       m_cloud;

	QLabel*         m_cloudLabel;
	QDoubleSpinBox* m_cellSizeSpin;
	QComboBox*      m_statCombo;
	QCheckBox*      m_fillCheck;
	QComboBox*      m_formatCombo;
	QCheckBox*      m_hillshadeCheck;
	QDoubleSpinBox* m_sunAzimuthSpin;
	QDoubleSpinBox* m_sunAltitudeSpin;
	QLineEdit*      m_pathEdit;
	QLabel*         m_estimateLabel;
	QPushButton*    m_exportButton;
	QPlainTextEdit* m_logEdit;
};

#endif
