//##########################################################################
//#                                                                        #
//#                 LEICA CLOUD MAPPER PLUGIN: qAniqAI                     #
//#                                                                        #
//#  This program is free software; you can redistribute it and/or modify  #
//#  it under the terms of the GNU General Public License as published by  #
//#  the Free Software Foundation; version 2 or later of the License.      #
//#                                                                        #
//##########################################################################

#ifndef Q_ANIQ_AI_PLUGIN_HEADER
#define Q_ANIQ_AI_PLUGIN_HEADER

#include "ccStdPluginInterface.h"

class ccAniqAIDlg;
class LeicaShell;

//! Gemini AI assistant: a conversation panel that stays open beside the 3D view.
//! Answers questions about the loaded data and runs operations (footprints, building
//! outlines, DSM to DTM, CSF, volumes, command-line sequences...) when asked.
class qAniqAI : public QObject, public ccStdPluginInterface
{
	Q_OBJECT
	Q_INTERFACES( ccPluginInterface ccStdPluginInterface )
	Q_PLUGIN_METADATA( IID "cccorp.cloudcompare.plugin.qAniqAI" FILE "../info.json" )

public:
	//! Default constructor
	explicit qAniqAI( QObject* parent = nullptr );
	virtual ~qAniqAI() = default;

	//inherited from ccStdPluginInterface
	virtual void onNewSelection( const ccHObject::Container& selectedEntities ) override;
	virtual QList<QAction*> getActions() override;

protected:
	//! Slot called when the associated action is triggered
	void doAction();

	//! Makes the assistant panel (hidden) if it does not exist yet
	void createDialog();

	//! Builds a short plain-text summary of the selection for the model
	QString describeSelection() const;

	//! Associated action
	QAction* m_action;

	//! Whatever is selected right now
	ccHObject::Container m_selected;

	//! The assistant panel (created, hidden, when the plugin loads, then kept: it also owns the
	//! application's Undo / Redo)
	ccAniqAIDlg* m_dialog = nullptr;

	//! The tidier window (Simple / Expert, the tool search, the 3D view's right-click menu), made with the panel
	LeicaShell* m_shell = nullptr;

	//! Whether the panel has been placed beside the 3D view yet (done the first time it is shown)
	bool m_placed = false;
};

#endif
