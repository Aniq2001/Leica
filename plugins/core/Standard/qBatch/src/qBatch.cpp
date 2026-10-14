//##########################################################################
//#                                                                        #
//#                   LEICA CLOUD MAPPER PLUGIN: qBatch                    #
//#                                                                        #
//##########################################################################

#include "qBatch.h"
#include "ccBatchDlg.h"

//Qt
#include <QAction>
#include <QMainWindow>

qBatch::qBatch( QObject* parent )
	: QObject( parent )
	, ccStdPluginInterface( ":/CC/plugin/qBatch/info.json" )
	, m_action( nullptr )
{
}

void qBatch::onNewSelection( const ccHObject::Container& /*selectedEntities*/ )
{
	// Batch processing works on files, not on the current selection,
	// so the action is always available.
	if ( m_action )
	{
		m_action->setEnabled( true );
	}
}

QList<QAction*> qBatch::getActions()
{
	if ( !m_action )
	{
		m_action = new QAction( getName(), this );
		m_action->setToolTip( getDescription() );
		m_action->setIcon( getIcon() );

		connect( m_action, &QAction::triggered, this, &qBatch::doAction );
	}

	return QList<QAction*>{ m_action };
}

void qBatch::doAction()
{
	if ( !m_app )
	{
		return;
	}

	ccBatchDlg dlg( m_app, m_app->getMainWindow() );
	dlg.exec();
}
