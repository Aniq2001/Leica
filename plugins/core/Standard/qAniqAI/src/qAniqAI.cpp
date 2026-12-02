//##########################################################################
//#                                                                        #
//#                 LEICA CLOUD MAPPER PLUGIN: qAniqAI                     #
//#                                                                        #
//##########################################################################

#include "qAniqAI.h"
#include "ccAniqAIDlg.h"
#include "ccLeicaShell.h"
#include "ccGltfIO.h"
#include "ccGisIO.h"
#include "ccRasterFilter.h"
#if LCM_DONGLE
#include "LcmLicence.h"
#endif

//Qt
#include <QAction>
#include <QMainWindow>
#include <QStringList>
#include <QTimer>

//system
#include <algorithm>
#include <cmath>
#include <map>

//qCC_db
#include <ccPointCloud.h>
#include <ccPolyline.h>
#include <ccMesh.h>
#include <ccGenericMesh.h>

qAniqAI::qAniqAI( QObject* parent )
	: QObject( parent )
	, ccStdPluginInterface( ":/CC/plugin/qAniqAI/info.json" )
	, m_action( nullptr )
{
	// glTF / GLB files open in Leica (File > Open, drag and drop, the AI's "open"): the AI saves GLB, and other programs do
	FileIOFilter::Register( FileIOFilter::Shared( new GltfFilter ) );
#ifdef LCM_WITH_GDAL
	// GIS files (File Geodatabase, GeoPackage, GeoJSON, KML...) through the GDAL that saves GDB
	FileIOFilter::Register( FileIOFilter::Shared( new GisFilter ) );
	// elevation rasters Leica has no reader for (IMG, VRT, HGT...): opened as clouds, as the AI's "open the dsm"
	FileIOFilter::Register( FileIOFilter::Shared( new RasterFilter ) );
#endif
}

void qAniqAI::onNewSelection( const ccHObject::Container& selectedEntities )
{
	// Remember the selection so we can describe it to the model later.
	m_selected = selectedEntities;

	if ( m_action )
	{
		// The assistant is useful even with nothing selected, so it stays enabled.
		m_action->setEnabled( true );
	}
}

QList<QAction*> qAniqAI::getActions()
{
#if LCM_DONGLE
	// the user edition: no AI without the licence dongle (the plugin copied into another program too)
	if ( !LcmLicence::ForPlugin() ) return {};
#endif
	if ( !m_action )
	{
		m_action = new QAction( "AI Assistant", this );
		m_action->setToolTip( "<b>AI Assistant</b> - chat with the AI and it does the work for you: building outlines, classify, DTM and contours, "
		                      "long and cross sections, volumes, trees, floor plans, save as / convert to any format..." );
		m_action->setStatusTip( "AI Assistant: chat with the AI and it does the work for you" );
		m_action->setIcon( getIcon() );

		connect( m_action, &QAction::triggered, this, &qAniqAI::doAction );

		// The panel is made now (hidden) rather than the first time it is opened: its Undo / Redo
		// are the application's (Ctrl+Z / Ctrl+Y, and an undoable Delete) from the start. Hooked
		// once the main window has finished setting itself up.
		if ( m_app )
		{
			createDialog();
			// (and the tidier window: the Simple / Expert switch, the tool search, the 3D view's right-click menu)
			QTimer::singleShot( 0, m_dialog, [this]()
			{
				if ( !m_dialog ) return;
				m_dialog->installAppWideUndo();
				if ( !m_shell )
				{
					m_shell = new LeicaShell( m_app, m_dialog, m_action, this );
					m_shell->install();
				}
			} );
		}
	}

	// ... and the Measure tab's button beside it (distances, heights, areas - no AI)
	if ( m_dialog ) return QList<QAction*>{ m_action, m_dialog->measureAction(), m_dialog->reviewAction(), m_dialog->editAction() };
	return QList<QAction*>{ m_action };
}

//! One-line summary of a point cloud for the model
static QString describeCloud( ccPointCloud* cloud )
{
	QStringList details;
	details << QStringLiteral( "%1 points" ).arg( cloud->size() );

	if ( cloud->hasColors() )
	{
		details << QStringLiteral( "has RGB colours" );
	}
	if ( cloud->hasNormals() )
	{
		details << QStringLiteral( "has normals" );
	}

	const unsigned sfCount = cloud->getNumberOfScalarFields();
	if ( sfCount != 0 )
	{
		QStringList sfNames;
		int classIndex = -1;
		for ( unsigned i = 0; i < sfCount; ++i )
		{
			const QString name = QString::fromStdString( cloud->getScalarFieldName( static_cast<int>( i ) ) );
			sfNames << name;
			if ( name.compare( "Classification", Qt::CaseInsensitive ) == 0 )
			{
				classIndex = static_cast<int>( i );
			}
		}
		details << QStringLiteral( "scalar fields: %1" ).arg( sfNames.join( ", " ) );

		// which LAS classes are present (sampled on big clouds), so the right method is picked
		if ( classIndex >= 0 && cloud->size() != 0 )
		{
			const CCCoreLib::ScalarField* sf = cloud->getScalarField( classIndex );
			const unsigned stride = std::max( 1u, cloud->size() / 2000000u );
			std::map<long, unsigned> counts;
			unsigned sampled = 0;
			for ( unsigned i = 0; i < cloud->size(); i += stride )
			{
				const ScalarType v = sf->getValue( i );
				if ( std::isfinite( v ) )
				{
					++counts[std::lround( v )];
				}
				++sampled;
			}
			static const char* names[] = { "never classified", "unclassified", "ground", "low vegetation",
			                               "medium vegetation", "high vegetation", "building", "low noise",
			                               "model key point", "water" };
			QStringList classes;
			for ( const auto& entry : counts )
			{
				const QString name = ( entry.first >= 0 && entry.first <= 9 ) ? QString::fromLatin1( names[entry.first] )
				                                                               : QStringLiteral( "class" );
				classes << QStringLiteral( "%1 %2 (%3%)" )
				               .arg( entry.first ).arg( name )
				               .arg( 100.0 * entry.second / std::max( 1u, sampled ), 0, 'f', 1 );
				if ( classes.size() >= 12 )
				{
					break;
				}
			}
			details << QStringLiteral( "LAS classes present: %1" ).arg( classes.join( ", " ) );
		}
	}

	// real-world extent, so heights and levels can be chosen sensibly
	const ccBBox box = cloud->getOwnBB();
	if ( box.isValid() )
	{
		const CCVector3d minG = cloud->toGlobal3d( box.minCorner() );
		const CCVector3d maxG = cloud->toGlobal3d( box.maxCorner() );
		details << QStringLiteral( "extent X %1 to %2, Y %3 to %4, Z %5 to %6 "
		                           "(real coordinates, %7 tall)" )
		               .arg( minG.x, 0, 'f', 2 ).arg( maxG.x, 0, 'f', 2 )
		               .arg( minG.y, 0, 'f', 2 ).arg( maxG.y, 0, 'f', 2 )
		               .arg( minG.z, 0, 'f', 2 ).arg( maxG.z, 0, 'f', 2 )
		               .arg( maxG.z - minG.z, 0, 'f', 2 );
	}

	return QStringLiteral( "point cloud \"%1\" (%2)" ).arg( cloud->getName(), details.join( "; " ) );
}

//! One-line summary of a mesh for the model
static QString describeMesh( ccGenericMesh* mesh )
{
	return QStringLiteral( "mesh \"%1\" (%2 triangles)" ).arg( mesh->getName() ).arg( mesh->size() );
}

QString qAniqAI::describeSelection() const
{
	if ( m_selected.empty() )
	{
		// say what is loaded: operations then use the largest visible cloud
		QStringList loaded;
		if ( m_app && m_app->dbRootObject() )
		{
			ccHObject::Container clouds;
			m_app->dbRootObject()->filterChildren( clouds, true, CC_TYPES::POINT_CLOUD, true );
			for ( ccHObject* obj : clouds )
			{
				const ccHObject* parent = obj->getParent();
				if ( parent && ( parent->isKindOf( CC_TYPES::MESH ) || parent->isKindOf( CC_TYPES::POLY_LINE ) ) )
				{
					continue;
				}
				loaded << "- " + describeCloud( static_cast<ccPointCloud*>( obj ) )
				              + ( obj->isEnabled() ? QString() : QStringLiteral( " [hidden]" ) );
				if ( loaded.size() >= 6 )
				{
					break;
				}
			}
		}
		if ( loaded.isEmpty() )
		{
			return QStringLiteral( "Nothing is currently selected, and no point cloud is loaded." );
		}
		return QStringLiteral( "Nothing is currently selected. Loaded point clouds (operations use the largest "
		                       "visible one when nothing is selected):\n" ) + loaded.join( "\n" );
	}

	QStringList lines;
	lines << QStringLiteral( "The user currently has %1 entity/entities selected:" ).arg( m_selected.size() );

	for ( ccHObject* obj : m_selected )
	{
		if ( !obj )
		{
			continue;
		}

		if ( obj->isA( CC_TYPES::POINT_CLOUD ) )
		{
			lines << "- " + describeCloud( static_cast<ccPointCloud*>( obj ) );
		}
		else if ( obj->isKindOf( CC_TYPES::MESH ) )
		{
			lines << "- " + describeMesh( static_cast<ccGenericMesh*>( obj ) );
		}
		else if ( obj->isA( CC_TYPES::HIERARCHY_OBJECT ) )
		{
			// a plain group, typically the entry of a loaded file: describe what is inside
			ccHObject::Container inside;
			obj->filterChildren( inside, true, CC_TYPES::HIERARCHY_OBJECT, false );

			QStringList contents;
			for ( ccHObject* child : inside )
			{
				if ( child->isA( CC_TYPES::POINT_CLOUD ) )
				{
					if ( child->getParent() && child->getParent()->isKindOf( CC_TYPES::MESH ) )
					{
						continue; // a mesh's own vertices
					}
					contents << "    - " + describeCloud( static_cast<ccPointCloud*>( child ) );
				}
				else if ( child->isKindOf( CC_TYPES::MESH ) && !child->isA( CC_TYPES::SUB_MESH ) )
				{
					contents << "    - " + describeMesh( static_cast<ccGenericMesh*>( child ) );
				}
			}

			if ( contents.isEmpty() )
			{
				lines << QStringLiteral( "- group \"%1\" (contains no point cloud or mesh)" ).arg( obj->getName() );
			}
			else
			{
				lines << QStringLiteral( "- file/group \"%1\", which contains:" ).arg( obj->getName() );
				lines << contents;
			}
		}
		else
		{
			lines << QStringLiteral( "- \"%1\" (not a cloud or mesh)" ).arg( obj->getName() );
		}
	}

	return lines.join( "\n" );
}

void qAniqAI::createDialog()
{
	if ( m_dialog || !m_app )
	{
		return;
	}
	m_dialog = new ccAniqAIDlg( m_app, m_app->getMainWindow() );
	m_dialog->setWindowIcon( getIcon() ); // the AI icon on the chat panel's title bar too
	m_dialog->setContextProvider( [this]() { return describeSelection(); } );
}

void qAniqAI::doAction()
{
	if ( !m_app )
	{
		return;
	}

	QMainWindow* window = m_app->getMainWindow();
	createDialog();
	if ( window )
	{
		m_dialog->showDocked(); // docked on the right of the 3D view (the DSM to DTM menu entry shows it the same way)
		m_dialog->focusPrompt();
		m_dialog->offerStart(); // (chat, or buttons only? - unless the choice is remembered)
		return;
	}

	const bool firstTime = !m_placed;
	m_placed = true;
	if ( firstTime && window )
	{
		// beside the 3D view, on the right
		const QRect frame = window->geometry();
		m_dialog->resize( 460, std::min( 700, std::max( 480, frame.height() - 160 ) ) );
		m_dialog->move( frame.right() - m_dialog->width() - 30, frame.top() + 110 );
	}

	m_dialog->show();
	m_dialog->raise();
	m_dialog->activateWindow();
	m_dialog->focusPrompt();
}
