//##########################################################################
//#                                                                        #
//#                   LEICA CLOUD MAPPER PLUGIN: qLayout                   #
//#                                                                        #
//##########################################################################

#include "qLayout.h"
#include "ccLayoutDlg.h"

//Qt
#include <QAction>
#include <QMainWindow>

//qCC_db
#include <ccPointCloud.h>

qLayout::qLayout( QObject* parent )
	: QObject( parent )
	, ccStdPluginInterface( ":/CC/plugin/qLayout/info.json" )
	, m_action( nullptr )
{
}

void qLayout::onNewSelection( const ccHObject::Container& selectedEntities )
{
	if ( m_action )
	{
		m_action->setEnabled( selectedEntities.size() == 1
		                      && selectedEntities.front()->isA( CC_TYPES::POINT_CLOUD ) );
	}
}

QList<QAction*> qLayout::getActions()
{
	if ( !m_action )
	{
		m_action = new QAction( getName(), this );
		m_action->setToolTip( getDescription() );
		m_action->setIcon( getIcon() );

		connect( m_action, &QAction::triggered, this, &qLayout::doAction );
	}

	return QList<QAction*>{ m_action };
}

void qLayout::doAction()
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

	ccLayoutDlg dlg( m_app, static_cast<ccPointCloud*>( selected.front() ),
	                 m_app->getMainWindow() );
	dlg.exec();
}
