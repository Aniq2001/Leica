#pragma once

// The "Map check" panel, a tab beside the assistant: a 3D model to save as KMZ / GDB checked before ArcGIS Pro - where it
// stands on a satellite photo (shown under it in Leica's 3D view), moved, turned or resized here, the folder and the name
// chosen here. Save writes the files (once: nothing is written before). The panel holds the numbers only; the assistant
// shows them in the 3D view and writes the files.

#include <QStringList>
#include <QWidget>

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QSlider;

class ccMapCheckPanel : public QWidget
{
	Q_OBJECT

public:
	explicit ccMapCheckPanel( QWidget* parent = nullptr );

	//! The model: its name, where Leica saved it (its middle in latitude / longitude) and its size in metres
	void setModel( const QString& name, double lat, double lon, double east, double north, double up );
	//! The files it was saved to (none: not saved yet)
	void setFiles( const QStringList& files );
	//! Where Save writes: the folder and the file's name (without its ending), both changed here by the user
	void setSaveTo( const QString& folder, const QString& name );
	QString folder() const;
	QString fileName() const;
	//! A shapefile beside the GDB too (Save GDB)
	bool shpWanted() const;
	//! What the last save said
	void setStatus( const QString& text );
	//! About the satellite photo (loading, shown, not there)
	void setPhotoNote( const QString& text );
	//! The place set from outside (the test harness): the middle, the turn (degrees clockwise) and the scale (1 = as saved)
	void setPlacement( double lat, double lon, double turn, double scale );

	//! What is set: the middle's latitude / longitude, the turn (degrees clockwise), the scale east, up, north
	double lat() const { return m_lat; }
	double lon() const { return m_lon; }
	double turn() const { return m_turn; }
	double sx() const { return m_k * m_rx; }
	double sy() const { return m_k * m_ry; }
	double sz() const { return m_k * m_rz; }
	//! Moved, turned or resized from where Leica saved it
	bool changed() const;
	//! The satellite photo shown
	bool photoShown() const;

signals:
	void placementChanged();
	void saveRequested( const QStringList& formats );
	void topViewRequested();
	void photoToggled( bool shown );

private:
	void showValues( QObject* except = nullptr );
	void nudge( double east, double north );

	double m_lat0 = 0.0, m_lon0 = 0.0, m_east = 1.0, m_north = 1.0, m_up = 1.0;
	double m_lat = 0.0, m_lon = 0.0, m_turn = 0.0, m_k = 1.0, m_rx = 1.0, m_ry = 1.0, m_rz = 1.0;
	double m_metresPerLat = 110574.0, m_metresPerLon = 111320.0;

	QLabel*         m_title      = nullptr;
	QDoubleSpinBox* m_latBox     = nullptr;
	QDoubleSpinBox* m_lonBox     = nullptr;
	QComboBox*      m_step       = nullptr;
	QSlider*        m_turnSlider = nullptr;
	QDoubleSpinBox* m_turnBox    = nullptr;
	QSlider*        m_scaleSlider = nullptr;
	QDoubleSpinBox* m_scaleBox   = nullptr;
	QDoubleSpinBox* m_widthBox   = nullptr;
	QDoubleSpinBox* m_heightBox  = nullptr;
	QDoubleSpinBox* m_depthBox   = nullptr;
	QCheckBox*      m_photo      = nullptr;
	QLabel*         m_photoNote  = nullptr;
	QLabel*         m_changes    = nullptr;
	QLabel*         m_files      = nullptr;
	QLineEdit*      m_folder     = nullptr;
	QLineEdit*      m_name       = nullptr;
	QCheckBox*      m_shp        = nullptr;
	QLabel*         m_status     = nullptr;
	QList<QPushButton*> m_saveButtons;
};
