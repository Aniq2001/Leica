//##########################################################################
//#                                                                        #
//#                LEICA CLOUD MAPPER PLUGIN: qDsmToDtm                    #
//#                                                                        #
//#  This program is free software; you can redistribute it and/or modify  #
//#  it under the terms of the GNU General Public License as published by  #
//#  the Free Software Foundation; version 2 or later of the License.      #
//#                                                                        #
//##########################################################################

#ifndef Q_DSM_TO_DTM_PLUGIN_HEADER
#define Q_DSM_TO_DTM_PLUGIN_HEADER

#include "ccStdPluginInterface.h"

class ccAniqAIDlg;

//! DSM to DTM from the Extensions menu: a settings window, then the same routine the
//! Gemini AI Assistant runs (CSF ground extraction, gridding, interpolation, contours,
//! height above ground, LAS / Arc ASCII export). No API key needed.
class qDsmToDtm : public QObject, public ccStdPluginInterface
{
	Q_OBJECT
	Q_INTERFACES( ccPluginInterface ccStdPluginInterface )
	Q_PLUGIN_METADATA( IID "cccorp.cloudcompare.plugin.qDsmToDtm" FILE "../info.json" )

public:
	explicit qDsmToDtm( QObject* parent = nullptr );
	virtual ~qDsmToDtm() = default;

	virtual void onNewSelection( const ccHObject::Container& selectedEntities ) override;
	virtual QList<QAction*> getActions() override;

protected:
	void doAction();

	QAction* m_action = nullptr;

	//! Runs the operation and shows its report (created on first use, then kept)
	ccAniqAIDlg* m_runner = nullptr;
};

#endif
