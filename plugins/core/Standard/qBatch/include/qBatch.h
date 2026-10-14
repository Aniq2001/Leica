//##########################################################################
//#                                                                        #
//#                   LEICA CLOUD MAPPER PLUGIN: qBatch                    #
//#                                                                        #
//#  This program is free software; you can redistribute it and/or modify  #
//#  it under the terms of the GNU General Public License as published by  #
//#  the Free Software Foundation; version 2 or later of the License.      #
//#                                                                        #
//##########################################################################

#ifndef Q_BATCH_PLUGIN_HEADER
#define Q_BATCH_PLUGIN_HEADER

#include "ccStdPluginInterface.h"

//! Applies the same operations to every cloud in a folder.
class qBatch : public QObject, public ccStdPluginInterface
{
	Q_OBJECT
	Q_INTERFACES( ccPluginInterface ccStdPluginInterface )
	Q_PLUGIN_METADATA( IID "cccorp.cloudcompare.plugin.qBatch" FILE "../info.json" )

public:
	explicit qBatch( QObject* parent = nullptr );
	virtual ~qBatch() = default;

	//inherited from ccStdPluginInterface
	virtual void onNewSelection( const ccHObject::Container& selectedEntities ) override;
	virtual QList<QAction*> getActions() override;

protected:
	void doAction();

	QAction* m_action;
};

#endif
