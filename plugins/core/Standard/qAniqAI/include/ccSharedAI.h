#pragma once

//##########################################################################
//#  Leica Cloud Mapper AI - the shared AI folder: one AI script for Leica  #
//#  Cloud Mapper and PostTerra CloudMapper V2 (AI script.txt, Jobs.csv,    #
//#  Examples.txt), read and checked, and its answers translated to         #
//#  Leica's json and back                                                  #
//##########################################################################

#include <QJsonArray>
#include <QJsonObject>
#include <QJsonValue>
#include <QList>
#include <QString>
#include <QStringList>

#include <functional>

namespace SharedAI
{
	//! A setting of a shared job (a Jobs.csv row with a shared_setting)
	struct Setting
	{
		QString     name, type, unit, defaultValue, meaning;
		QStringList allowed;
		QString     leicaCell;      //!< leica_setting: "name", "name{a:b,...}" or "name (= note)"
		int         line = 0;
		QString     problem;        //!< not empty: its Leica cell cannot be used (why)
	};

	//! A shared job (a Jobs.csv row with no shared_setting) and its settings
	struct Job
	{
		QString        name, meaning, leicaName, notes;
		QJsonArray     leicaSteps;  //!< leica_steps: the Leica calls (json objects), or empty
		QList<Setting> settings;
		int            line = 0;
		QString        problem;     //!< not empty: its Leica columns cannot be used (why)
		bool leicaCant() const { return leicaName.isEmpty() && leicaSteps.isEmpty(); }
		const Setting* setting( const QString& n ) const;
	};

	//! An Examples.txt line: what is typed => the shared answer (a json job, a json list of jobs, "ASK: ..." or "WORDS: ...")
	struct Example
	{
		QString request, answer;
		int     line = 0;
	};

	//! The folder as read and checked
	struct Folder
	{
		bool           ok = false;  //!< read and checked: usable
		QString        source;      //!< "shared" (the folder), "built in" (the copy made at build time)
		QString        dir;
		int            version = 0;
		QString        versionLine; //!< "VERSION 3, 2026-11-17, Anthony and Aniq (...)"
		QString        rules;       //!< AI script.txt without its VERSION line
		QList<Job>     jobs;
		QList<Example> examples;
		int            badExamples = 0;
		QStringList    errors;      //!< why it cannot be used (ok false)
		QStringList    warnings;    //!< what was left out: bad example lines, Leica cells that cannot be used, notes stripped
		const Job* job( const QString& n ) const;
	};

	//! Reads and checks the three files in 'dir' (a folder, or ":/lcm_shared_ai" for the copy built in), as the folder's own
	//! check.py does: the shared structure (a fault there makes the folder unusable), each Examples line (a bad one is skipped
	//! and counted), and the Leica columns against Leica's own operations and the keys each reads (a cell Leica cannot use is
	//! left out and listed). Jobs.csv's columns are found by their names; columns it does not know are ignored
	Folder Load( const QString& dir );

	//! The folder to use: the live one ('liveDir', when it is there and checks), else the copy built in, else none (ok false);
	//! switched off ('enabled' false, Settings' "Use the shared AI script" unticked): none - Leica's own script only. Read
	//! again when one of its files changes (time and size). 'reason': why the live one is not used
	const Folder& Current( const QString& liveDir, bool enabled, QString* reason = nullptr );

	//! The default live folder: <Documents>/Leica Cloud Mapper/Shared AI
	QString DefaultDir();

	//! A shared answer as Leica's actions, in order
	struct Leica
	{
		QList<QJsonObject> actions;
		QStringList        dropped; //!< settings Leica cannot take, as "job.setting=value (why)"
		QString            cant;    //!< not empty: no Leica answer at all (why)
	};
	Leica ToLeica( const Folder& f, const QJsonValue& shared );

	//! Leica's actions as a shared answer (a list of jobs); 'notes': Leica keys with no shared setting, and what could not be
	//! turned back. An action with no shared job gives {"job": "?<operation>"}
	QJsonArray FromLeica( const Folder& f, const QList<QJsonObject>& actions, QStringList* notes = nullptr );

	//! Empty when 'got' (a list of shared jobs) is the 'expected' shared answer: the same jobs in order, the same settings
	//! ("input" is not compared: Leica's next job works on what the one before left); else why not
	QString Compare( const Folder& f, const QJsonValue& expected, const QJsonArray& got );

	//! The examples Leica runs word for word (one Leica action each), the requests that must run nothing (ASK and WORDS: for
	//! the AI only) and, in 'left', what could not be made a local example and why
	struct LocalExample
	{
		QString     request;
		QJsonObject action;
	};
	QList<LocalExample> LocalExamples( const Folder& f, QStringList* noRun = nullptr, QStringList* left = nullptr );

	//! What the AI is told: the rules, each job's and setting's meaning in Leica's json, the jobs Leica cannot do (with the
	//! closest one when its notes name one), the ASK / WORDS examples and the examples Leica cannot run in one call. Nothing of
	//! the postterra_* columns, the setting notes or any other column; code references are taken out of the notes
	//! ('stripped': how many notes needed it)
	QString TextForAi( const Folder& f, int* stripped = nullptr );

	//! "AI script v4 (shared)", "AI script v4 (built in)", "AI script v5 (shared; 2 jobs, 1 setting not in this build)",
	//! "AI script: Leica's own (<reason>)"
	QString Status( const Folder& f, const QString& reason );

	//! What this Leica leaves out of the folder - jobs and settings it cannot read (a type it does not know, a cell it cannot
	//! use) and bad example lines - counted ("2 jobs, 1 setting"; empty: nothing), and in 'items' each one by name
	QString LeftOut( const Folder& f, QStringList* items = nullptr );

	//! A note without what looks like a code reference ("file.cpp:123", "commit ...", a 7-40 character hex hash)
	QString StripCodeRefs( const QString& note, bool* stripped = nullptr );

	//! Leica's operation (an alias given its own name), or empty when Leica has none of that name
	QString LeicaOperation( const QString& name );

	//! The shared tests (Tests.tsv: id, scene, request, expected, language, result_check), each request routed by 'route'
	//! (Leica's local answer as json, or empty when it would go to the AI), its answer turned back into shared json and
	//! compared; then every example turned to Leica and back; then a planted ASK example in a test copy of the folder.
	//! A table, the counts and a last line "PASSED" or "FAILED n"
	QString RunTests( const Folder& f, const QString& testsPath, const std::function<QString( const QString& )>& route,
	                  const std::function<QString( const QString& folder, const QString& request )>& routeWithFolder );
}
