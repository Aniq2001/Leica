//##########################################################################
//#                                                                        #
//#                    LEICA CLOUD MAPPER PLUGIN: qDTM                     #
//#                                                                        #
//##########################################################################

#include "qDTM.h"
#include "ccDTMDlg.h"

//Qt
#include <QAction>
#include <QMainWindow>

//qCC_db
#include <ccPointCloud.h>

qDTM::qDTM( QObject* parent )
	: QObject( parent )
	, ccStdPluginInterface( ":/CC/plugin/qDTM/info.json" )
	, m_action( nullptr )
{
}

void qDTM::onNewSelection( const ccHObject::Container& selectedEntities )
{
	if ( m_action )
	{
		// One point cloud, please.
		m_action->setEnabled( selectedEntities.size() == 1
		                      && selectedEntities.front()->isA( CC_TYPES::POINT_CLOUD ) );
	}
}

QList<QAction*> qDTM::getActions()
{
	if ( !m_action )
	{
		m_action = new QAction( getName(), this );
		m_action->setToolTip( getDescription() );
		m_action->setIcon( getIcon() );

		connect( m_action, &QAction::triggered, this, &qDTM::doAction );
	}

	return QList<QAction*>{ m_action };
}

void qDTM::doAction()
{
	if ( !m_app )
	{
		return;
	}

	const ccHObject::Container& selected = m_app->getSelectedEntities();
	if ( selected.size() != 1 || !selected.front()->isA( CC_TYPES::POINT_CLOUD ) )
	{
		m_app->dispToConsole( "Select a single point cloud first.",
		                      ccMainAppInterface::ERR_CONSOLE_MESSAGE );
		return;
	}

	ccPointCloud* cloud = static_cast<ccPointCloud*>( selected.front() );

	ccDTMDlg dlg( m_app, cloud, m_app->getMainWindow() );
	dlg.exec();
}
