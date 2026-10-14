//##########################################################################
//#                                                                        #
//#                    LEICA CLOUD MAPPER PLUGIN: qDTM                     #
//#                                                                        #
//#  This program is free software; you can redistribute it and/or modify  #
//#  it under the terms of the GNU General Public License as published by  #
//#  the Free Software Foundation; version 2 or later of the License.      #
//#                                                                        #
//##########################################################################

#ifndef Q_DTM_PLUGIN_HEADER
#define Q_DTM_PLUGIN_HEADER

#include "ccStdPluginInterface.h"

//! Grids a ground cloud into a terrain model and writes it out for GIS software.
class qDTM : public QObject, public ccStdPluginInterface
{
	Q_OBJECT
	Q_INTERFACES( ccPluginInterface ccStdPluginInterface )
	Q_PLUGIN_METADATA( IID "cccorp.cloudcompare.plugin.qDTM" FILE "../info.json" )

public:
	explicit qDTM( QObject* parent = nullptr );
	virtual ~qDTM() = default;

	//inherited from ccStdPluginInterface
	virtual void onNewSelection( const ccHObject::Container& selectedEntities ) override;
	virtual QList<QAction*> getActions() override;

protected:
	void doAction();

	QAction* m_action;
};

#endif
