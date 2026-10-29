#pragma once

// The preview tab of an exported 3D model (KMZ, GDB): a page in the browser, served by Leica itself on this computer
// only (127.0.0.1, a token in its address), that shows the model on a satellite photo where it stands and lets the
// user move, turn and resize it before taking it to ArcGIS Pro. Its Save buttons send the place back, and Leica writes
// the files again with it.

#include <QByteArray>
#include <QHash>
#include <QJsonObject>
#include <QObject>
#include <QUrl>

#include <functional>

class QTcpServer;
class QTcpSocket;

class ccModelPreview : public QObject
{
	Q_OBJECT

public:
	explicit ccModelPreview( QObject* parent = nullptr );

	//! What the page shows: the model (GLB), what it is and where it stands (info: name, system, lat, lon, heading,
	//! east, north, up, triangles, files), and what its Save buttons do ('save' gets {"formats": [...], "placement":
	//! {...}} and answers {"ok", "message", "files"})
	void setContent( const QByteArray& glb, const QJsonObject& info, std::function<QJsonObject( const QJsonObject& )> save );
	//! The info only (another file saved: its path on the page, which asks for the info every few seconds)
	void setInfo( const QJsonObject& info );
	//! The page's address (the server started on first use); empty when it could not start
	QUrl url();
	//! The page, its model and info as files in 'folder' (index.html, model.glb, info.json) - to try the page without Leica
	bool dump( const QString& folder, QString& error ) const;
	//! The page itself
	static QByteArray page();

private:
	void onReadable( QTcpSocket* socket );
	void respond( QTcpSocket* socket, int status, const QByteArray& type, const QByteArray& body );

	QTcpServer*                                       m_server = nullptr;
	QByteArray                                        m_token;
	QByteArray                                        m_glb;
	QJsonObject                                       m_info;
	std::function<QJsonObject( const QJsonObject& )> m_save;
	QHash<QTcpSocket*, QByteArray>                    m_buffers;
};
