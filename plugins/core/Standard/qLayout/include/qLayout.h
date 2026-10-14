//##########################################################################
//#                                                                        #
//#                   LEICA CLOUD MAPPER PLUGIN: qLayout                   #
//#                                                                        #
//#  This program is free software; you can redistribute it and/or modify  #
//#  it under the terms of the GNU General Public License as published by  #
//#  the Free Software Foundation; version 2 or later of the License.      #
//#                                                                        #
//##########################################################################

#ifndef Q_LAYOUT_PLUGIN_HEADER
#define Q_LAYOUT_PLUGIN_HEADER

#include "ccStdPluginInterface.h"

//! Traces outlines from a horizontal slice of a cloud and exports them to CAD.
class qLayout : public QObject, public ccStdPluginInterface
{
	Q_OBJECT
	Q_INTERFACES( ccPluginInterface ccStdPluginInterface )
	Q_PLUGIN_METADATA( IID "cccorp.cloudcompare.plugin.qLayout" FILE "../info.json" )

public:
	explicit qLayout( QObject* parent = nullptr );
	virtual ~qLayout() = default;

	//inherited from ccStdPluginInterface
	virtual void onNewSelection( const ccHObject::Container& selectedEntities ) override;
	virtual QList<QAction*> getActions() override;

protected:
	void doAction();

	QAction* m_action;
};

#endif
