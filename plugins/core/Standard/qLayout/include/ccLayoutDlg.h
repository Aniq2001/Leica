//##########################################################################
//#                                                                        #
//#                   LEICA CLOUD MAPPER PLUGIN: qLayout                   #
//#                                                                        #
//##########################################################################

#ifndef CC_LAYOUT_DLG_HEADER
#define CC_LAYOUT_DLG_HEADER

#include <QDialog>
#include <QString>
#include <vector>

class ccMainAppInterface;
class ccPointCloud;

class QCheckBox;
class QDoubleSpinBox;
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QPushButton;
class QSpinBox;

//! A single traced outline: a closed ring of XY points at one height.
struct LayoutRing
{
	std::vector<double> x;
	std::vector<double> y;
};

//! Slices a cloud, traces what it hits, and writes the result out.
class ccLayoutDlg : public QDialog
{
	Q_OBJECT

public:
	ccLayoutDlg( ccMainAppInterface* app, ccPointCloud* cloud, QWidget* parent = nullptr );

protected slots:
	void onBrowse();
	void onTrace();
	void onUseCloudHeight();

protected:
	void loadSettings();
	void saveSettings();
	void log( const QString& message );

	//! Marks every grid cell that contains a point inside the slice.
	bool buildOccupancy( std::vector<bool>& filled, int& cols, int& rows,
	                     double& originX, double& originY, double& cellSize,
	                     QString& error );

	//! Grows then shrinks the filled area, closing small gaps.
	void closeGaps( std::vector<bool>& filled, int cols, int rows, int passes ) const;

	//! Drops isolated specks smaller than the given cell count.
	void dropSpecks( std::vector<bool>& filled, int cols, int rows, int minCells ) const;

	//! Walks the border between filled and empty, producing closed rings.
	std::vector<LayoutRing> traceRings( const std::vector<bool>& filled,
	                                    int cols, int rows,
	                                    double originX, double originY,
	                                    double cellSize ) const;

	//! Douglas-Peucker: throws away points that sit close to a straight run.
	static LayoutRing simplify( const LayoutRing& ring, double tolerance );

	void addRingsToScene( const std::vector<LayoutRing>& rings, double z );
	bool writeDXF( const QString& path, const std::vector<LayoutRing>& rings,
	               double z, QString& error ) const;

	ccMainAppInterface* m_app;
	ccPointCloud*       m_cloud;

	QLabel*         m_cloudLabel;
	QDoubleSpinBox* m_heightSpin;
	QDoubleSpinBox* m_thicknessSpin;
	QPushButton*    m_useCloudHeightButton;

	QDoubleSpinBox* m_cellSizeSpin;
	QSpinBox*       m_gapSpin;
	QSpinBox*       m_minAreaSpin;
	QDoubleSpinBox* m_simplifySpin;

	QCheckBox*      m_addToSceneCheck;
	QCheckBox*      m_writeDxfCheck;
	QLineEdit*      m_pathEdit;

	QPushButton*    m_traceButton;
	QPlainTextEdit* m_logEdit;
};

#endif
