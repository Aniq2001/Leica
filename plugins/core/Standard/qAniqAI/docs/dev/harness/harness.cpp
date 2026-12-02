// qAniqAI test harness: runs the assistant's operations on a scan without the application's window.
//
// It loads the plugin DLL (QANIQAI_PLUGIN.dll, as built), gives it a stand-in for the main window (a DB tree,
// a selection and a console - no 3D view), opens files with CloudCompare's own readers and runs operations
// (JSON actions, as the assistant runs them) or typed requests (through the phrase recognisers, as if typed in
// the panel) on them, printing each report. Message boxes and file dialogs are answered "Cancel" (and printed).
// Built only with -DQANIQAI_HARNESS=ON (target QANIQAI_HARNESS); run it through run_harness.cmd, which sets the
// paths. Commands run in the order given:
//
//   --dll <dll>               the plugin to test (default: the build's Release\QANIQAI_PLUGIN.dll, see run_harness.cmd;
//                             not "--plugin": Qt takes that one for itself)
//   --io <dir>                load the file plugins (LAS, E57...) from this folder
//   --open <file>             open a file; its first cloud is selected
//   --select <text>           select the first cloud (or entity) whose name contains <text>
//   --run <json | @file>      run an action, e.g. --run "{\"operation\":\"building_outlines\",\"mode\":\"buildings\"}"
//   --prompt <text>           type a request in the panel and press Send (local phrase recognisers; no Gemini key here)
//   --route <text>            print where a request would go (its JSON action, or GEMINI), running nothing
//   --routes <file>           the same for every line of a file (text after a tab is ignored: an expected answer)
//   --tree [file]             print the DB tree (with polyline vertices, global coordinates, when written to a file)
//   --clouds <dir> <text>     write each cloud whose name contains <text> as <dir>\<n>.f32 (x y z float, global
//                             minus the first point's rounded coordinates) with names.txt; <n>.rgb its colours
//                             (3 bytes a point) and <n>.cls its LAS classes, when it has them
//   --every <n>               (before --clouds) write only every n-th point
//   --stats <text>            each cloud whose name contains <text>: points, real-world box, mean colour, fields, EPSG;
//                             each model: vertices, triangles, box, materials with a picture (and the totals)
//   --hash <text>             each cloud whose name contains <text>: hashes of its coordinates, colours, normals and each
//                             field (offset, stored values, values), how it is shown, its shift and transform - the same
//                             lines from two runs mean the very same clouds; each model whose name contains <text>: hashes
//                             of its triangles' corners, per-triangle normals, texture corners and materials, its texture
//                             coordinates and pictures ("HASH MESH"; its vertices are a cloud of their own)
//   --fields <text>           each cloud whose name contains <text>: how each field is shown, which --hash leaves out - its
//                             min / max, displayed and saturation ranges, colour scale, steps and flags, and its histogram
//   --octree <text>           each cloud whose name contains <text>: its octrees or none, a line for each entry (points, hashes of
//                             the cell codes and of the points' order, how many points share a cell, its box and its points'
//                             box, its smallest cell, how it is shown, the entry's unique ID and place under the cloud)
//   --octree-compute <text> <default | cell size>  an octree for each cloud whose name contains <text>, as a pick computes
//                             one or as Edit > Octree > Compute with "Cell size at max level" (not an Undo step)
//   --scale <text> <factor>   each cloud whose name contains <text> scaled about 0 0 0, as the feet-to-metres step does
//   --gui                     use the normal window system (default: offscreen)
//   --with-key                recognise requests as the app does with an AI key (a stand-in key: nothing is sent - each request
//                             the panel would send is written to a file instead and printed as "REQUEST written, not sent")
//   --requests <dir>          where those request files go (request.001.json, request.002.json...; default a new folder in the
//                             temp folder); a LCM_HARNESS_REQUEST_FILE set before the run is kept (a '*' in it is the number)
//   --replies <file.jsonl>    the mock AI: each request is written to its file and answered by the next canned reply of the file
//                             (docs/dev/tests/make_replies.py writes it from a short script) - nothing is ever sent
//   --clean-reply <text|@f>   an AI reply as the user would read it, without the model's leaked reasoning ("CLEAN REPLY")
//   --clean-user <text|@f>    (before --clean-reply) what the user typed: a Chinese block before an English answer is reasoning
//   --shared-folder <dir>     the shared AI folder of this run (a test copy; default the plugin's: Documents\Leica Cloud Mapper\Shared
//                             AI when it is there, else the copy built in); the plugin's line "AI SCRIPT ..." says which. A
//                             folder that is not there tests the copy built in ("AI script vN (built in)")
//   --no-shared-ai            Leica's own AI script only in this run (the shared AI script switched off, as in Settings: not
//                             the copy built in either)
//   --shared-tests <tsv>      the shared AI folder's tests (its Tests.tsv): each request routed here, Leica's answer turned back
//                             into shared json and compared; every example there and back; a planted ASK example; exit code 1
//                             when one fails
//   --log-prompts             count the requests typed in Documents\Leica Cloud Mapper\AI prompts.csv (default: not - the harness
//                             sets LCM_PROMPT_LOG=off, so test runs add nothing to the prompts-a-day count)
//   --shared-settings         the harness's settings in the registry, shared by every run (default: each run its own INI file
//                             in a new folder in the temp folder, so two runs at once cannot change each other's key; the
//                             folder is deleted when the run ends, and the next run deletes those of runs that crashed or
//                             were killed)
//   --provider <ai>           the AI chosen in Settings: gemini (default), openai or claude (the request file shows its shape)
//   --save-dir <folder>       answer save dialogs and folder pickers with this folder (default: Cancel)
//   --grab-panel <png> [style] a picture of the assistant panel as it is ("steps" or "classic": shown that way)
//   --attach <file>           a picture added to the next message (the panel's Image button)
//   --window <png>            Leica's window as a stand-in (an empty 3D view): the AI button pressed twice, so the panel
//                             docks as in the app; prints the docks, the panel's and the view's sizes and whether Escape
//                             leaves the panel open, and saves a picture of the window
//   --undo-watch              (with --window) stand-ins in that window for what the plugin's Undo watching of Leica's own
//                             tools looks for (the DB tree's model, by its class name: it watches only then), and entries
//                             made by the same owners as Leica's, with the same words: the DB tree's right-click menu
//                             ("Toggle", "Toggle color", "Expand", "Edit scalar value"), Shaders & Filters ("EDL", "Remove Filter"),
//                             File > Open Recent ("C:/scans/an earlier scan.las"), 3D Views ("&1 3D View 1"), Edit > Delete
//                             (actionDelete: the plugin's Delete, which Undo takes back), Edit > Colors
//                             > "Set unique" (actionSetUniqueColor) and an unknown plugin's tool ("Harness plugin: paint red");
//                             those that change something change the selected clouds
//   --click <name | text>     a menu entry clicked as in Leica (a menu popped up, the mouse pressed and let go on it), found by
//                             its object name or its words (also the panel's: "Measure", "↶ Undo"; "panel:<words>" makes an
//                             entry of a menu of the panel's own, as its Style button pops up): prints how long the click
//                             took, the harness's private bytes before and just after it (a copy of the scan taken for Undo
//                             shows there), the step the Undo watching has open, then the longest pause of the next 0.6 s
//                             (the watching looks at what the click changed) and the Undo list
//   --steps-pdf               the step report's PDF of the day ("(test)" in its name, in Documents\Leica Cloud Mapper\Reports)
//   --preview-dump <folder>   the preview tab of the last model saved as KMZ / GDB as files (page, model, info) and its address
//   --preview-save <json|@f>  the preview tab's Save: {"formats":["kmz","gdb"],"placement":{"lat","lon","turn","sx","sy","sz"}}
//   --wait <seconds>          keep running that long (the preview tab's server answers a browser meanwhile)
//   --grab-dialogs <folder>   pictures of Settings with each AI chosen and of "Where on Earth is the scan?", and what they offer

#include <QAction>
#include <QApplication>
#include <QDockWidget>
#include <QKeyEvent>
#include <QLabel>
#include <QMainWindow>
#include <QMenu>
#include <QMenuBar>
#include <QToolBar>
#include <QDialogButtonBox>
#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QThread>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QImage>
#include <QInputDialog>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPluginLoader>
#include <QProgressDialog>
#include <QPushButton>
#include <QRegularExpression>
#include <QSet>
#include <QSettings>
#include <QTextBrowser>
#include <QTextStream>
#include <QTimer>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <vector>

#include <FileIOFilter.h>
#include <ccColorScalesManager.h>
#include <ccGenericMesh.h>
#include <ccHObject.h>
#include <ccIOPluginInterface.h>
#include <ccMaterialSet.h>
#include <ccMainAppInterface.h>
#include <ccMesh.h>
#include <ccOctreeProxy.h>
#include <ccPointCloud.h>
#include <ccPolyline.h>
#include <ccScalarField.h>
#include <ccStdPluginInterface.h>

#include <QAbstractItemModel>
#include <QMouseEvent>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <psapi.h>
#endif

static void say( const QString& text )
{
	fputs( text.toUtf8().constData(), stdout );
	fputc( '\n', stdout );
	fflush( stdout );
}

//! The harness's own memory now, in MB: its private bytes (what a copy of a cloud adds shows there)
static double privateMB()
{
#ifdef _WIN32
	PROCESS_MEMORY_COUNTERS_EX c{};
	c.cb = sizeof( c );
	if ( GetProcessMemoryInfo( GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>( &c ), sizeof( c ) ) )
		return static_cast<double>( c.PrivateUsage ) / 1048576.0;
#endif
	return -1.0;
}

// (--undo-watch) stand-ins with the class names of what the plugin's Undo watching looks for in Leica's window: the DB tree's
// model (it watches only once it found it), the plugin manager (the owner of Shaders & Filters' entries) and the recent files
// (File > Open Recent's). Nothing is in the stand-in tree: the harness's tree is its own, as before.
class ccDBRoot : public QAbstractItemModel
{
	Q_OBJECT
public:
	using QAbstractItemModel::QAbstractItemModel;
	using QObject::parent;
	QModelIndex index( int, int, const QModelIndex& ) const override { return QModelIndex(); }
	QModelIndex parent( const QModelIndex& ) const override { return QModelIndex(); }
	int         rowCount( const QModelIndex& ) const override { return 0; }
	int         columnCount( const QModelIndex& ) const override { return 1; }
	QVariant    data( const QModelIndex&, int ) const override { return QVariant(); }
};
class ccPluginUIManager : public QObject
{
	Q_OBJECT
public:
	using QObject::QObject;
};
class ccRecentFiles : public QObject
{
	Q_OBJECT
public:
	using QObject::QObject;
};

//! The stand-in for the main window
class HarnessApp : public ccMainAppInterface
{
public:
	ccHObject*            root = new ccHObject( "DB Tree" );
	ccHObject::Container  selected;
	QStringList           reports; //!< what the assistant reported ("[Leica AI] ..." console lines)

	QMainWindow*                window = nullptr; //!< (--window) a stand-in for Leica's window, for the panel's dock
	QMainWindow*                getMainWindow() override { return window; }
	ccGLWindowInterface*        getActiveGLWindow() override { return nullptr; }
	ccUniqueIDGenerator::Shared getUniqueIDGenerator() override { return ccObject::GetUniqueIDGenerator(); }
	ccColorScalesManager*       getColorScalesManager() override { return ccColorScalesManager::GetUniqueInstance(); }

	ccHObject* loadFile( QString filename, bool ) override
	{
		FileIOFilter::LoadParameters params;
		params.alwaysDisplayLoadDialog = false;
		params.shiftHandlingMode       = ccGlobalShiftManager::NO_DIALOG_AUTO_SHIFT;
		params.parentWidget            = nullptr;
		CC_FILE_ERROR result = CC_FERR_NO_ERROR;
		ccHObject* loaded = FileIOFilter::LoadFromFile( filename, params, result );
		if ( !loaded ) say( QStringLiteral( "LOAD FAILED (%1): %2" ).arg( static_cast<int>( result ) ).arg( filename ) );
		return loaded;
	}
	void addToDB( ccHObject* obj, bool, bool, bool, bool ) override
	{
		if ( obj && !obj->getParent() ) root->addChild( obj );
	}
	void removeFromDB( ccHObject* obj, bool autoDelete ) override
	{
		if ( !obj ) return;
		// what is inside it is no longer selected either (Leica's tree does the same): an Undo that removes a job's group
		// left the cloud inside it selected, deleted, and the next request crashed the harness on it
		for ( ccHObject* s : ccHObject::Container( selected ) )
			if ( s == obj || obj->isAncestorOf( s ) ) setSelectedInDB( s, false );
		ccHObject* parent = obj->getParent();
		if ( autoDelete )
		{
			if ( parent ) parent->removeChild( obj );
			else delete obj;
		}
		else if ( parent )
		{
			parent->detachChild( obj );
		}
	}
	ccHObjectContext removeObjectTemporarilyFromDBTree( ccHObject* obj ) override
	{
		ccHObjectContext context;
		if ( !obj ) return context;
		context.parent = obj->getParent();
		if ( context.parent )
		{
			context.parentFlags = context.parent->getDependencyFlagsWith( obj );
			context.childFlags  = obj->getDependencyFlagsWith( context.parent );
			context.parent->removeDependencyWith( obj );
			obj->removeDependencyWith( context.parent );
			context.parent->detachChild( obj );
		}
		return context;
	}
	void putObjectBackIntoDBTree( ccHObject* obj, const ccHObjectContext& context ) override
	{
		if ( !obj ) return;
		if ( context.parent )
		{
			context.parent->addChild( obj, context.parentFlags );
			obj->addDependency( context.parent, context.childFlags );
		}
		else
		{
			root->addChild( obj );
		}
	}
	void setSelectedInDB( ccHObject* obj, bool select ) override
	{
		if ( !obj ) return;
		auto it = std::find( selected.begin(), selected.end(), obj );
		if ( select && it == selected.end() ) selected.push_back( obj );
		if ( !select && it != selected.end() ) selected.erase( it );
		obj->setSelected( select );
	}
	const ccHObject::Container& getSelectedEntities() const override { return selected; }
	void dispToConsole( QString message, ConsoleMessageLevel level ) override
	{
		if ( message.startsWith( "[Leica AI] " ) || message.startsWith( "[Gemini AI] " ) )
		{
			// (each prefix cut by its own length: "[Leica AI] " is 11 characters, and a cut of 12 took every report's first
			// letter - "lassification of")
			const int prefix = message.startsWith( "[Leica AI] " ) ? 11 : 12;
			reports << message.mid( prefix ).replace( " | ", "\n" );
			return;
		}
		say( QStringLiteral( "%1%2" ).arg( level == ERR_CONSOLE_MESSAGE ? "CONSOLE ERROR: " : level == WRN_CONSOLE_MESSAGE ? "CONSOLE WARNING: " : "CONSOLE: " ).arg( message ) );
	}
	ccHObject* dbRootObject() override { return root; }
	void redrawAll( bool ) override {}
	void refreshAll( bool ) override {}
	void enableAll() override {}
	void disableAll() override {}
	void disableAllBut( ccGLWindowInterface* ) override {}
	void updateUI() override {}
	void freezeUI( bool ) override {}
	void setView( CC_VIEW_ORIENTATION ) override {}
	void toggleActiveWindowCenteredPerspective() override {}
	void toggleActiveWindowCustomLight() override {}
	void toggleActiveWindowSunLight() override {}
	void toggleActiveWindowViewerBasedPerspective() override {}
	void zoomOnSelectedEntities() override {}
	void setGlobalZoom() override {}
	void increasePointSize() override {}
	void decreasePointSize() override {}
};

//! The DB tree as text: one line per entity (type, name, size, hidden), polylines with their vertices when 'vertices'
static void dumpTree( ccHObject* obj, int depth, QTextStream& out, bool vertices )
{
	QString line = QString( depth * 2, ' ' );
	if ( obj->isA( CC_TYPES::POINT_CLOUD ) )
		line += QStringLiteral( "[cloud %1] " ).arg( static_cast<ccPointCloud*>( obj )->size() );
	else if ( obj->isA( CC_TYPES::POLY_LINE ) )
		line += QStringLiteral( "[polyline %1%2] " ).arg( static_cast<ccPolyline*>( obj )->size() ).arg( static_cast<ccPolyline*>( obj )->isClosed() ? " closed" : "" );
	else if ( obj->isKindOf( CC_TYPES::MESH ) )
	{
		// triangles, materials (with a texture picture or not), per point colours, and what the 3D view shows
		const ccGenericMesh* mesh = static_cast<ccGenericMesh*>( obj );
		const ccMaterialSet* materials = mesh->getMaterialSet();
		int textured = 0;
		if ( materials ) for ( const ccMaterial::CShared& m : *materials ) if ( m && m->hasTexture() ) ++textured;
		const ccGenericPointCloud* v = mesh->getAssociatedCloud();
		line += QStringLiteral( "[mesh %1 triangles, %2 materials (%3 textured)%4%5%6] " )
		            .arg( mesh->size() ).arg( materials ? static_cast<int>( materials->size() ) : 0 ).arg( textured )
		            .arg( mesh->hasTextures() ? QStringLiteral( ", texture coordinates" ) : QString() )
		            .arg( v && v->hasColors() ? QStringLiteral( ", point colours" ) : QString() )
		            .arg( mesh->materialsShown() ? QStringLiteral( ", materials shown" ) : ( mesh->colorsShown() ? QStringLiteral( ", colours shown" ) : QString() ) );
	}
	else
		line += QStringLiteral( "[%1] " ).arg( obj->getClassID() == CC_TYPES::HIERARCHY_OBJECT ? QStringLiteral( "group" ) : QString::number( static_cast<qulonglong>( obj->getClassID() ) ) );
	line += obj->getName();
	if ( !obj->isEnabled() ) line += QStringLiteral( "  (hidden)" );
	if ( obj->isA( CC_TYPES::POLY_LINE ) )
	{
		const QVariant layer = obj->getMetaData( "dxf_layer" );
		if ( layer.isValid() ) line += QStringLiteral( "  {layer %1}" ).arg( layer.toString() );
	}
	out << line << "\n";
	if ( vertices && obj->isA( CC_TYPES::POLY_LINE ) )
	{
		ccPolyline* poly = static_cast<ccPolyline*>( obj );
		QStringList pts;
		for ( unsigned i = 0; i < poly->size(); ++i )
		{
			const CCVector3* P = poly->getPoint( i );
			const CCVector3d G = poly->toGlobal3d( CCVector3d( P->x, P->y, P->z ) );
			pts << QStringLiteral( "%1 %2 %3" ).arg( G.x, 0, 'f', 3 ).arg( G.y, 0, 'f', 3 ).arg( G.z, 0, 'f', 3 );
		}
		out << QString( depth * 2 + 2, ' ' ) << "V " << pts.join( ", " ) << "\n";
	}
	for ( unsigned c = 0; c < obj->getChildrenNumber(); ++c ) dumpTree( obj->getChild( c ), depth + 1, out, vertices );
}

static ccHObject* findByName( ccHObject* root, const QString& text, bool cloudsOnly )
{
	ccHObject* found = nullptr;
	std::function<void( ccHObject* )> walk = [&]( ccHObject* o )
	{
		if ( found ) return;
		if ( o != root && o->getName().contains( text, Qt::CaseInsensitive ) && ( !cloudsOnly || o->isA( CC_TYPES::POINT_CLOUD ) ) ) { found = o; return; }
		for ( unsigned c = 0; c < o->getChildrenNumber(); ++c ) walk( o->getChild( c ) );
	};
	walk( root );
	return found;
}

//! The run's own settings folder (see main: it holds the AI key the run was given, Leica's own with --key-from-app), deleted
//! however main ends: at its normal end just before its _exit, and by this one's destructor on an early "return" (5: the
//! plugin not loaded, 6: no prompt box)
struct RunSettingsFolder
{
	QString dir;
	void remove()
	{
		if ( !dir.isEmpty() ) QDir( dir ).removeRecursively();
		dir.clear();
	}
	~RunSettingsFolder() { remove(); }
};

//! The settings folders left by runs that crashed or were killed (nothing of theirs ran at the end), deleted with the key in
//! them. Each is named <date>-<time>-<process number>; it goes when that process has ended, or when the process with that
//! number now was started after the folder was made (another program got the number), or when the folder was made before the
//! PC last started and its number now belongs to a process this user may not look at (a Windows service). A folder of a run
//! still going is kept, and so is one of this start of the PC whose number such a process has
static void removeLeftSettingsFolders( const QString& root )
{
#ifdef _WIN32
	static const QRegularExpression folderName( QStringLiteral( "^(\\d{8}-\\d{6})-(\\d+)$" ) );
	const QDateTime pcStarted = QDateTime::currentDateTime().addMSecs( -static_cast<qint64>( GetTickCount64() ) );
	for ( const QString& name : QDir( root ).entryList( QDir::Dirs | QDir::NoDotAndDotDot ) )
	{
		const QRegularExpressionMatch m = folderName.match( name );
		if ( !m.hasMatch() ) continue;
		const DWORD pid = m.captured( 2 ).toULong();
		if ( pid == GetCurrentProcessId() ) continue;
		const QDateTime made = QDateTime::fromString( m.captured( 1 ), QStringLiteral( "yyyyMMdd-HHmmss" ) );
		bool gone = false;
		if ( HANDLE process = OpenProcess( PROCESS_QUERY_LIMITED_INFORMATION | SYNCHRONIZE, FALSE, pid ) )
		{
			FILETIME created, exited, kernel, user;
			if ( WaitForSingleObject( process, 0 ) == WAIT_OBJECT_0 ) gone = true; // (ended; a handle to it is still open somewhere)
			else if ( made.isValid() && GetProcessTimes( process, &created, &exited, &kernel, &user ) )
			{
				const qint64 ms = static_cast<qint64>( ( static_cast<quint64>( created.dwHighDateTime ) << 32 | created.dwLowDateTime ) / 10000 ) - 11644473600000LL;
				gone = QDateTime::fromMSecsSinceEpoch( ms ) > made.addSecs( 60 ); // (a run makes its folder a second or so after it starts)
			}
			CloseHandle( process );
		}
		else
		{
			// no process has that number; or one this user may not look at has it, while the folder is older than the PC's last
			// start, so its run has ended (18 Nov 2026: the 9 folders left in the temp folder from 17 Nov, before the restart, were
			// kept, their numbers now Windows services')
			const DWORD why = GetLastError();
			gone = why == ERROR_INVALID_PARAMETER || ( why == ERROR_ACCESS_DENIED && made.isValid() && made < pcStarted );
		}
		if ( gone ) QDir( QDir( root ).filePath( name ) ).removeRecursively();
	}
#else
	Q_UNUSED( root );
#endif
}

int main( int argc, char** argv )
{
	// started without run_harness.cmd's environment, Qt finds no platform plugin and puts a message box on the screen of whoever
	// is at the PC (17 Nov 2026: one appeared on the owner's): refused, with a line saying why, before Qt is started
	if ( qEnvironmentVariableIsEmpty( "QT_PLUGIN_PATH" ) )
	{
		fputs( "HARNESS NOT STARTED: QT_PLUGIN_PATH is not set - run it through run_harness.cmd (or a copy of it), which sets Qt's paths\n", stdout );
		return 7;
	}
	bool gui = false;
	for ( int i = 1; i < argc; ++i ) if ( QString( argv[i] ) == "--gui" ) gui = true;
	if ( !gui && qEnvironmentVariableIsEmpty( "QT_QPA_PLATFORM" ) ) qputenv( "QT_QPA_PLATFORM", "offscreen" );
	RunSettingsFolder runSettings; // (before the application: let go last)
	QApplication app( argc, argv );
	QCoreApplication::setOrganizationName( "LCM harness" ); // its own settings: no Gemini key, nothing of the user's
	QCoreApplication::setApplicationName( "qAniqAI harness" );
	// ... and each run its own (an INI file in a folder of its own), unless --shared-settings: all runs shared one registry
	// key, and with two harness runs at once (this PC's jobs run theirs side by side) one run's "no key" reached the other's
	// panel between its settings being written and read - 3 of 662 routes with a key went the no-key way once (16 Nov 2026).
	// That folder is deleted when the run ends, however it ends: it holds the AI key the run was given, Leica's own with
	// --key-from-app (and its Tripo key with --tripo-from-app), and nothing deleted it (18 Nov 2026, release 1 review: 384
	// folders were left); the folders of runs that crashed or were killed are deleted by the next run
	{
		removeLeftSettingsFolders( QDir( QDir::tempPath() ).filePath( QStringLiteral( "LCM harness settings" ) ) );
		bool shared = false;
		for ( int i = 1; i < argc; ++i ) if ( QString( argv[i] ) == "--shared-settings" ) shared = true;
		if ( !shared )
		{
			const QString dir = QDir( QDir::tempPath() ).filePath( QStringLiteral( "LCM harness settings/%1-%2" )
			                                                           .arg( QDateTime::currentDateTime().toString( "yyyyMMdd-HHmmss" ) ).arg( QCoreApplication::applicationPid() ) );
			QDir().mkpath( dir );
			QSettings::setDefaultFormat( QSettings::IniFormat );
			QSettings::setPath( QSettings::IniFormat, QSettings::UserScope, dir );
			runSettings.dir = dir;
		}
	}
	{
		// --with-key: a stand-in key, so the requests are recognised as in the app with a key (routes only: nothing
		// is sent with it); without it, as with no key
		bool withKey = false, keyFromApp = false;
		QString provider = QStringLiteral( "gemini" );
		for ( int i = 1; i < argc; ++i ) if ( QString( argv[i] ) == "--with-key" ) withKey = true;
		for ( int i = 1; i + 1 < argc; ++i ) if ( QString( argv[i] ) == "--provider" ) provider = QString( argv[i + 1] ).toLower();
		// --key-from-app: Leica's own AI, key and model (its settings), for a live test - the requests really go to
		// Google, OpenAI or Anthropic (never printed)
		for ( int i = 1; i < argc; ++i ) if ( QString( argv[i] ) == "--key-from-app" ) keyFromApp = true;
		QString key = withKey ? QStringLiteral( "harness-stand-in" ) : QString(), model;
		// (the settings of each AI's key and model, as the plugin's AiProvider names them)
		auto keySetting   = []( const QString& p ) { return p == "openai" ? QStringLiteral( "openaiKey" ) : p == "claude" ? QStringLiteral( "claudeKey" ) : QStringLiteral( "apiKey" ); };
		auto modelSetting = []( const QString& p ) { return p == "openai" ? QStringLiteral( "openaiModel" ) : p == "claude" ? QStringLiteral( "claudeModel" ) : QStringLiteral( "model" ); };
		if ( keyFromApp )
		{
			QSettings app( QStringLiteral( "CCCorp" ), QStringLiteral( "Leica Cloud Mapper" ) );
			provider = app.value( "qAniqAI/provider", "gemini" ).toString();
			key      = app.value( "qAniqAI/" + keySetting( provider ) ).toString();
			model    = app.value( "qAniqAI/" + modelSetting( provider ) ).toString();
		}
		QSettings settings;
		settings.beginGroup( "qAniqAI" );
		for ( const char* k : { "apiKey", "openaiKey", "claudeKey", "tripoKey" } ) settings.remove( k ); // (no key left from an earlier run)
		settings.setValue( "provider", provider );
		settings.setValue( keySetting( provider ), key );
		if ( !model.isEmpty() ) settings.setValue( modelSetting( provider ), model );
		// --tripo-from-app: Leica's Tripo key, model and texture too (a real Tripo job: credits spent; the key never printed);
		// the Tripo button off unless the run asks for Tripo ("with tripo", "turn tripo on")
		for ( int i = 1; i < argc; ++i )
			if ( QString( argv[i] ) == "--tripo-from-app" )
			{
				QSettings app( QStringLiteral( "CCCorp" ), QStringLiteral( "Leica Cloud Mapper" ) );
				for ( const char* k : { "tripoKey", "tripoModel", "tripoTexture" } ) settings.setValue( k, app.value( QStringLiteral( "qAniqAI/" ) + k ) );
				settings.setValue( "tripoOn", false );
			}
		settings.endGroup();
		// nothing is sent with the stand-in key: unless the run is a live test (--key-from-app), every request the panel would
		// send is written to a file of its own instead - in --requests <dir>, else a new folder in the temp folder - and printed
		// as "REQUEST written, not sent" (16 Nov 2026: --with-key --prompt "what is a dtm" really posted the system text and
		// the scene with the stand-in key). A LCM_HARNESS_REQUEST_FILE set before is kept.
		// --replies <file.jsonl>: the mock AI - each request is answered by the next canned reply of the file (made by
		// docs/dev/tests/make_replies.py), as if it came back; with it nothing is ever sent, --key-from-app or not
		QString replies;
		for ( int i = 1; i + 1 < argc; ++i ) if ( QString( argv[i] ) == "--replies" ) replies = QString::fromLocal8Bit( argv[i + 1] );
		if ( !replies.isEmpty() ) qputenv( "LCM_HARNESS_REPLIES", QDir::toNativeSeparators( QFileInfo( replies ).absoluteFilePath() ).toLocal8Bit() );
		if ( ( !keyFromApp || !replies.isEmpty() ) && qEnvironmentVariableIsEmpty( "LCM_HARNESS_REQUEST_FILE" ) )
		{
			QString dir;
			for ( int i = 1; i + 1 < argc; ++i ) if ( QString( argv[i] ) == "--requests" ) dir = QString::fromLocal8Bit( argv[i + 1] );
			if ( dir.isEmpty() )
				dir = QDir( QDir::tempPath() ).filePath( QStringLiteral( "LCM harness requests/%1-%2" )
				                                             .arg( QDateTime::currentDateTime().toString( "yyyyMMdd-HHmmss" ) ).arg( QCoreApplication::applicationPid() ) );
			QDir().mkpath( dir );
			qputenv( "LCM_HARNESS_REQUEST_FILE", QDir( dir ).filePath( QStringLiteral( "request.*.json" ) ).toLocal8Bit() );
		}
		// the shared AI folder: --shared-folder <dir> (a test copy), --no-shared-ai (Leica's own script only; else the plugin's
		// default: Documents\Leica Cloud Mapper\Shared AI when it is there, or the copy built in). Neither is left from an
		// earlier run: with --shared-settings both stayed in the registry, and a later run without them had that run's test
		// folder, or no shared AI (18 Nov 2026, release 1 review)
		settings.remove( "AI/sharedFolder" );
		settings.remove( "AI/sharedEnabled" );
		for ( int i = 1; i < argc; ++i )
		{
			if ( QString( argv[i] ) == "--shared-folder" && i + 1 < argc )
			{
				settings.setValue( "AI/sharedFolder", QDir::fromNativeSeparators( QString::fromLocal8Bit( argv[i + 1] ) ) );
				settings.setValue( "AI/sharedEnabled", true );
			}
			if ( QString( argv[i] ) == "--no-shared-ai" ) settings.setValue( "AI/sharedEnabled", false );
		}
		// test runs are not counted in Documents\Leica Cloud Mapper\AI prompts.csv (the boss's prompts a day) unless asked
		bool logPrompts = false;
		for ( int i = 1; i < argc; ++i ) if ( QString( argv[i] ) == "--log-prompts" ) logPrompts = true;
		if ( !logPrompts ) qputenv( "LCM_PROMPT_LOG", "off" );
	}
	setvbuf( stdout, nullptr, _IOFBF, 1 << 16 );

	ccColorScalesManager::GetUniqueInstance();
	FileIOFilter::InitInternalFilters();
	HarnessApp stub;
	for ( int i = 1; i < argc; ++i )
		if ( QString( argv[i] ) == "--window" && !stub.window )
		{
			// (made before the plugin, which parents its panel to the main window)
			stub.window = new QMainWindow;
			QLabel* view = new QLabel( "3D view" );
			view->setAlignment( Qt::AlignCenter );
			view->setStyleSheet( "background: #3c4c6c; color: white; font-size: 28px;" );
			stub.window->setCentralWidget( view );
			stub.window->resize( 1600, 1000 );
			// a menu and a toolbar like Leica's, for the tool search (--test-search): Segment in a menu, Top View only on a
			// toolbar (as in Leica, where "top view" found nothing before the toolbars were searched too)
			QMenu* tools = stub.window->menuBar()->addMenu( "&Tools" );
			tools->addMenu( "Segmentation" )->addAction( "&Segment" )->setObjectName( "actionSegment" );
			tools->addAction( "Point picking" )->setObjectName( "actionPointPicking" );
			QToolBar* viewing = stub.window->addToolBar( "Viewing tools" );
			viewing->setObjectName( "toolBarView" );
			viewing->addAction( "Top View" )->setObjectName( "actionSetViewTop" );
			viewing->addAction( "Front View" )->setObjectName( "actionSetViewFront" );
		}
	for ( int i = 1; i < argc; ++i )
		if ( QString( argv[i] ) == "--undo-watch" && stub.window )
		{
			// (--undo-watch) what the Undo watching finds in Leica's window, and entries made by the same owners as Leica's, with
			// the same words; those that change something change the selected clouds, as the real ones do (16 Nov 2026: copies
			// of the scan before entries that leave it as it is, measured and taken out)
			QMainWindow* w = stub.window;
			auto clouds = [&stub]()
			{
				std::vector<ccPointCloud*> out;
				for ( ccHObject* s : stub.selected ) if ( s->isA( CC_TYPES::POINT_CLOUD ) ) out.push_back( static_cast<ccPointCloud*>( s ) );
				return out;
			};
			// the DB tree's right-click menu (qCC/db_tree/ccDBRoot.cpp): display switches (shown or not, its colours shown or not),
			// a tree-only entry, and the one that changes a value of a cloud (there, the value typed for the point a label is on;
			// here the first point's, plus one)
			ccDBRoot* tree = new ccDBRoot( w );
			QObject::connect( new QAction( "Toggle", tree ), &QAction::triggered, [clouds]() { for ( ccPointCloud* c : clouds() ) c->setEnabled( !c->isEnabled() ); } );
			QObject::connect( new QAction( "Toggle color", tree ), &QAction::triggered, [clouds]() { for ( ccPointCloud* c : clouds() ) c->showColors( !c->colorsShown() ); } );
			new QAction( "Expand", tree );
			QObject::connect( new QAction( "Edit scalar value", tree ), &QAction::triggered, [clouds]()
			{
				for ( ccPointCloud* c : clouds() )
				{
					CCCoreLib::ScalarField* sf = c->getCurrentDisplayedScalarField();
					if ( !sf && c->getNumberOfScalarFields() > 0 ) sf = c->getScalarField( 0 );
					if ( !sf || sf->size() == 0 ) continue;
					sf->setValue( 0, sf->getValue( 0 ) + 1 );
					sf->computeMinAndMax();
				}
			} );
			// Display > Shaders & Filters (qCC/pluginManager/ccPluginUIManager.cpp): a filter switched on, and off again
			ccPluginUIManager* filters = new ccPluginUIManager( w );
			new QAction( "EDL", filters );
			new QAction( "Remove Filter", filters );
			// File > Open Recent (qCC/ccRecentFiles.cpp): a file's entry (here it opens nothing)
			new QAction( "C:/scans/an earlier scan.las", new ccRecentFiles( w ) );
			// 3D Views > a view to bring to the front
			QMenu* views = w->menuBar()->addMenu( "3D Views" );
			views->setObjectName( "menu3DViews" );
			views->addAction( "&1 3D View 1" );
			// Edit > Colors > Set unique (named in mainWindow.ui): every point one colour
			QMenu* edit = w->menuBar()->addMenu( "&Edit" );
			// Edit > Delete (named in mainWindow.ui): the plugin points it at its own Delete, which Undo can take back, as in Leica
			// (16 Nov 2026: a deleted scan's memory, measured with --click actionDelete)
			edit->addAction( "Delete" )->setObjectName( "actionDelete" );
			QAction* unique = edit->addAction( "Set unique" );
			unique->setObjectName( "actionSetUniqueColor" );
			QObject::connect( unique, &QAction::triggered, [clouds]()
			{
				for ( ccPointCloud* c : clouds() )
				{
					c->setColor( ccColor::Rgba( 200, 120, 40, 255 ) );
					c->showColors( true );
				}
			} );
			// an unknown plugin's tool (no name, its plugin the owner): the first 1,000 points red (or their first field 0)
			QObject* plugin = new QObject( w );
			plugin->setObjectName( "qHarnessPlugin" );
			QObject::connect( new QAction( "Harness plugin: paint red", plugin ), &QAction::triggered, [clouds]()
			{
				for ( ccPointCloud* c : clouds() )
				{
					const unsigned n = std::min( 1000u, c->size() );
					if ( c->hasColors() )
						for ( unsigned k = 0; k < n; ++k ) c->setPointColor( k, ccColor::Rgba( 255, 0, 0, 255 ) );
					else if ( c->getNumberOfScalarFields() > 0 )
					{
						CCCoreLib::ScalarField* sf = c->getScalarField( 0 );
						for ( unsigned k = 0; k < n && k < sf->size(); ++k ) sf->setValue( k, 0 );
						sf->computeMinAndMax();
					}
				}
			} );
			break;
		}

	// message boxes and file dialogs: printed and answered Cancel (an operation that asks waits for nobody); with
	// --save-dir <folder>, save dialogs and folder pickers are answered with that folder
	QString saveDir;
	for ( int i = 1; i + 1 < argc; ++i ) if ( QString( argv[i] ) == "--save-dir" ) saveDir = QDir::fromNativeSeparators( QString::fromLocal8Bit( argv[i + 1] ) );
	if ( !saveDir.isEmpty() ) QDir().mkpath( saveDir );
	// --progress: every step a progress window shows, with the time since the start (where a job spends its time)
	bool showProgress = false;
	for ( int i = 1; i < argc; ++i ) if ( QString( argv[i] ) == "--progress" ) showProgress = true;
	QElapsedTimer sinceStart;
	sinceStart.start();
	QString lastStep;
	QTimer stepWatch;
	stepWatch.setInterval( 100 );
	QObject::connect( &stepWatch, &QTimer::timeout, [&]()
	{
		for ( QWidget* w : QApplication::topLevelWidgets() )
		{
			QProgressDialog* steps = qobject_cast<QProgressDialog*>( w );
			if ( !steps || !steps->isVisible() ) continue;
			const QString step = steps->windowTitle() + QStringLiteral( " | " ) + steps->labelText();
			if ( step != lastStep )
			{
				lastStep = step;
				say( QStringLiteral( "PROGRESS %1 s  %2" ).arg( sinceStart.elapsed() / 1000.0, 0, 'f', 1 ).arg( step ) );
			}
		}
	} );
	if ( showProgress ) stepWatch.start();
	QTimer watchdog;
	watchdog.setInterval( 250 );
	QObject::connect( &watchdog, &QTimer::timeout, [&]()
	{
		QWidget* modal = QApplication::activeModalWidget();
		if ( !modal ) return;
		if ( QMessageBox* box = qobject_cast<QMessageBox*>( modal ) )
		{
			say( QStringLiteral( "MESSAGE BOX (answered with Escape): %1 | %2" ).arg( box->windowTitle(), box->text() ) );
			box->reject();
		}
		else if ( QFileDialog* files = qobject_cast<QFileDialog*>( modal ); files && !saveDir.isEmpty()
		          && ( files->acceptMode() == QFileDialog::AcceptSave || files->fileMode() == QFileDialog::Directory ) )
		{
			// --save-dir: a save (or a folder for the files) goes to that folder, under the name the operation suggested
			if ( files->fileMode() == QFileDialog::Directory )
			{
				// the folder itself, opened, with nothing typed: selectFile( <the folder> ) typed its name into its parent, and
				// when the parent's listing had not come in yet the dialog answered with the parent - the levels went next to
				// the folder chosen (the live test's "potong tingkat 2 simpan las", and once in 2 runs of one session here)
				files->setDirectory( saveDir );
			}
			else
			{
				QString name = QFileInfo( files->selectedFiles().value( 0 ) ).fileName();
				if ( name.isEmpty() ) name = QStringLiteral( "export" );
				// a file of that name there already is replaced, as asked, without the dialog's "replace it?" question: asked from
				// inside this watchdog (a timer does not fire again while its slot runs), the question waited for ever - a second
				// save of the same name in one run hung the harness (16 Nov 2026)
				if ( QFileInfo::exists( QDir( saveDir ).filePath( name ) ) )
				{
					files->setOption( QFileDialog::DontConfirmOverwrite, true );
					say( QStringLiteral( "DIALOG (replacing %1 in %2)" ).arg( name, saveDir ) );
				}
				files->selectFile( QDir( saveDir ).filePath( name ) );
			}
			say( QStringLiteral( "DIALOG (accepted into %1): %2" ).arg( saveDir, modal->windowTitle() ) );
			static_cast<QDialog*>( files )->accept(); // (QFileDialog's own accept is protected; it is the one called)
		}
		else if ( qobject_cast<QFileDialog*>( modal ) || qobject_cast<QInputDialog*>( modal ) )
		{
			say( QStringLiteral( "DIALOG (cancelled): %1" ).arg( modal->windowTitle() ) );
			static_cast<QDialog*>( modal )->reject();
		}
		else if ( QDialog* options = qobject_cast<QDialog*>( modal ); options && !saveDir.isEmpty() && !qobject_cast<QProgressDialog*>( modal ) )
		{
			// --save-dir: a format's own options (the LAS version and fields...) are taken as they are, as OK would
			for ( QDialogButtonBox* buttons : options->findChildren<QDialogButtonBox*>() )
			{
				if ( QPushButton* ok = buttons->button( QDialogButtonBox::Ok ) )
				{
					say( QStringLiteral( "DIALOG (OK pressed): %1" ).arg( modal->windowTitle() ) );
					ok->click();
					return;
				}
			}
			// (the LAZ options have their own buttons: the harness waited on them for ever)
			QStringList seen;
			for ( QPushButton* b : options->findChildren<QPushButton*>() )
			{
				const QString text = b->text().remove( '&' ).trimmed();
				seen << text;
				if ( b->isEnabled() && QRegularExpression( "^(ok|save|apply|write|yes)$", QRegularExpression::CaseInsensitiveOption ).match( text ).hasMatch() )
				{
					say( QStringLiteral( "DIALOG (%1 pressed): %2" ).arg( text, modal->windowTitle() ) );
					b->click();
					return;
				}
			}
			say( QStringLiteral( "DIALOG (accepted, buttons %1): %2" ).arg( seen.join( "/" ), modal->windowTitle() ) );
			options->accept();
		}
	} );
	watchdog.start();

	QString pluginPath = QDir( QCoreApplication::applicationDirPath() ).filePath( "QANIQAI_PLUGIN.dll" );
	QWidget* dialog = nullptr;
	QPluginLoader* loader = nullptr;
	QList<QAction*> pluginActions;
	auto ensurePlugin = [&]() -> bool
	{
		if ( dialog ) return true;
		loader = new QPluginLoader( pluginPath );
		QObject* instance = loader->instance();
		ccStdPluginInterface* plugin = instance ? qobject_cast<ccStdPluginInterface*>( instance ) : nullptr;
		if ( !plugin )
		{
			say( QStringLiteral( "PLUGIN NOT LOADED: %1 (%2)" ).arg( pluginPath, loader->errorString() ) );
			return false;
		}
		plugin->setMainAppInterface( &stub );
		pluginActions = plugin->getActions(); // makes the panel (hidden)
		for ( QWidget* w : QApplication::topLevelWidgets() )
			if ( QString( w->metaObject()->className() ) == "ccAniqAIDlg" ) dialog = w;
		if ( !dialog ) say( "PLUGIN LOADED BUT NO PANEL" );
		else
		{
			say( QStringLiteral( "PLUGIN %1 (%2)" ).arg( QDir::toNativeSeparators( pluginPath ), QFileInfo( pluginPath ).lastModified().toString( "yyyy-MM-dd HH:mm:ss" ) ) );
			// which AI script it uses (the shared folder's VERSION, the one built in, or Leica's own)
			QString status;
			if ( QMetaObject::invokeMethod( dialog, "sharedAiStatus", Qt::DirectConnection, Q_RETURN_ARG( QString, status ) ) ) say( QStringLiteral( "AI SCRIPT %1" ).arg( status ) );
		}
		return dialog != nullptr;
	};
	QString chatSeen;
	auto newChat = [&]() -> QString
	{
		QTextBrowser* chat = dialog ? dialog->findChild<QTextBrowser*>() : nullptr;
		if ( !chat ) return QString();
		const QString all = chat->toPlainText();
		const QString fresh = all.startsWith( chatSeen ) ? all.mid( chatSeen.size() ) : all;
		chatSeen = all;
		return fresh.trimmed();
	};
	auto printReports = [&]( qint64 ms, const QString& error )
	{
		for ( const QString& r : stub.reports ) say( QStringLiteral( "REPORT:\n%1\nEND REPORT" ).arg( r ) );
		if ( !error.isEmpty() ) say( QStringLiteral( "ERROR: %1" ).arg( error ) );
		say( QStringLiteral( "TIME %1 s" ).arg( ms / 1000.0, 0, 'f', 1 ) );
		stub.reports.clear();
	};
	// the requests written to files instead of sent (LCM_HARNESS_REQUEST_FILE), each printed once ('quiet': only noted - the
	// files an earlier run left in the folder)
	QSet<QString> requestsSeen;
	auto printRequests = [&]( bool quiet )
	{
		const QString pattern = qEnvironmentVariable( "LCM_HARNESS_REQUEST_FILE" );
		if ( pattern.isEmpty() ) return;
		const QFileInfo where( pattern );
		const QStringList names = pattern.contains( '*' ) ? where.dir().entryList( { where.fileName() }, QDir::Files, QDir::Name ) : QStringList{ where.fileName() };
		for ( const QString& name : names )
		{
			const QFileInfo f( where.dir().filePath( name ) );
			if ( !f.exists() ) continue;
			const QString seen = name + QLatin1Char( '@' ) + QString::number( f.lastModified().toMSecsSinceEpoch() );
			if ( requestsSeen.contains( seen ) ) continue;
			requestsSeen.insert( seen );
			if ( !quiet ) say( QStringLiteral( "REQUEST written, not sent: %1 (%2 bytes)" ).arg( QDir::toNativeSeparators( f.filePath() ) ).arg( f.size() ) );
		}
	};
	printRequests( true );

	int status = 0;
	unsigned every = 1; // --clouds writes every n-th point
	QString  cleanUser; // --clean-user: the user's words for the next --clean-reply
	for ( int i = 1; i < argc; ++i )
	{
		const QString arg = QString::fromLocal8Bit( argv[i] );
		auto next = [&]() -> QString { return i + 1 < argc ? QString::fromLocal8Bit( argv[++i] ) : QString(); };
		if ( arg == "--gui" || arg == "--with-key" || arg == "--key-from-app" || arg == "--tripo-from-app" || arg == "--progress" || arg == "--undo-watch"
		     || arg == "--log-prompts" || arg == "--shared-settings" ) continue;
		if ( arg == "--provider" || arg == "--requests" || arg == "--replies" || arg == "--shared-folder" ) { next(); continue; }
		if ( arg == "--no-shared-ai" ) continue;
		if ( arg == "--shared-tests" )
		{
			// the shared AI folder's tests (Tests.tsv): routed here, turned back into shared json and compared; the examples
			// there and back; a planted ASK. Exit code 1 when one fails
			const QString tests = next();
			if ( !ensurePlugin() ) return 5;
			QString table;
			QMetaObject::invokeMethod( dialog, "sharedTests", Qt::DirectConnection, Q_RETURN_ARG( QString, table ), Q_ARG( QString, tests ) );
			say( table );
			if ( !table.trimmed().endsWith( QLatin1String( "PASSED" ) ) ) status = 1;
			continue;
		}
		if ( arg == "--clean-user" ) { cleanUser = next(); continue; }
		if ( arg == "--clean-reply" )
		{
			// an AI reply as the user would read it, without the model's leaked reasoning (the text, or @file; --clean-user
			// before it: what the user typed, for a reply in another script)
			auto textOf = []( QString t )
			{
				if ( t.startsWith( '@' ) )
				{
					QFile f( t.mid( 1 ) );
					t = f.open( QIODevice::ReadOnly ) ? QString::fromUtf8( f.readAll() ) : QString();
				}
				return t;
			};
			const QString reply = textOf( next() );
			if ( !ensurePlugin() ) return 5;
			QString clean;
			QMetaObject::invokeMethod( dialog, "cleanReply", Qt::DirectConnection, Q_RETURN_ARG( QString, clean ), Q_ARG( QString, reply ),
			                           Q_ARG( QString, textOf( cleanUser ) ) );
			say( QStringLiteral( "CLEAN REPLY (%1 -> %2 characters):\n%3\nEND CLEAN REPLY" ).arg( reply.size() ).arg( clean.size() ).arg( clean ) );
			cleanUser.clear();
			continue;
		}
		if ( arg == "--save-dir" ) { next(); continue; } // (read before the plugin loads, for the dialog watchdog)
		if ( arg == "--dll" ) { pluginPath = next(); continue; }
		if ( arg == "--every" ) { every = std::max( 1u, next().toUInt() ); continue; }
		if ( arg == "--io" )
		{
			const QDir dir( next() );
			for ( const QString& name : dir.entryList( { "*IO_PLUGIN.dll" }, QDir::Files ) )
			{
				QPluginLoader io( dir.filePath( name ) );
				ccIOPluginInterface* filters = qobject_cast<ccIOPluginInterface*>( io.instance() );
				if ( !filters ) { say( QStringLiteral( "IO plugin not loaded: %1 (%2)" ).arg( name, io.errorString() ) ); continue; }
				for ( const FileIOFilter::Shared& f : filters->getFilters() ) if ( f ) FileIOFilter::Register( f );
			}
			continue;
		}
		if ( arg == "--open" )
		{
			const QString file = next();
			ensurePlugin(); // (the plugin adds readers - glTF / GLB - as Leica loads it at start)
			QElapsedTimer clock;
			clock.start();
			ccHObject* loaded = stub.loadFile( file, true );
			if ( !loaded ) { status = 2; continue; }
			stub.addToDB( loaded, false, true, false, true );
			ccHObject::Container clouds;
			loaded->filterChildren( clouds, true, CC_TYPES::POINT_CLOUD, true );
			if ( loaded->isA( CC_TYPES::POINT_CLOUD ) ) clouds.insert( clouds.begin(), loaded );
			for ( ccHObject* s : ccHObject::Container( stub.selected ) ) stub.setSelectedInDB( s, false );
			if ( !clouds.empty() ) stub.setSelectedInDB( clouds.front(), true );
			say( QStringLiteral( "OPENED %1 in %2 s: %3 cloud(s), selected \"%4\" (%5 points)" )
			         .arg( file ).arg( clock.elapsed() / 1000.0, 0, 'f', 1 ).arg( clouds.size() )
			         .arg( clouds.empty() ? QString() : clouds.front()->getName() )
			         .arg( clouds.empty() ? 0u : static_cast<ccPointCloud*>( clouds.front() )->size() ) );
			continue;
		}
		if ( arg == "--select" )
		{
			const QString text = next();
			ccHObject* obj = findByName( stub.root, text, true );
			if ( !obj ) obj = findByName( stub.root, text, false );
			for ( ccHObject* s : ccHObject::Container( stub.selected ) ) stub.setSelectedInDB( s, false );
			if ( obj ) { stub.setSelectedInDB( obj, true ); say( QStringLiteral( "SELECTED \"%1\"" ).arg( obj->getName() ) ); }
			else { say( QStringLiteral( "NOTHING NAMED \"%1\"" ).arg( text ) ); status = 3; }
			continue;
		}
		if ( arg == "--select-also" )
		{
			// one more entity (any kind) whose name contains <text> added to the selection (several models saved together)
			const QString text = next();
			ccHObject* obj = nullptr;
			std::function<void( ccHObject* )> walk = [&]( ccHObject* o )
			{
				if ( obj ) return;
				if ( o != stub.root && o->getName().contains( text, Qt::CaseInsensitive ) && std::find( stub.selected.begin(), stub.selected.end(), o ) == stub.selected.end() )
				{
					obj = o;
					return;
				}
				for ( unsigned c = 0; c < o->getChildrenNumber(); ++c ) walk( o->getChild( c ) );
			};
			walk( stub.root );
			if ( obj ) { stub.setSelectedInDB( obj, true ); say( QStringLiteral( "ALSO SELECTED \"%1\"" ).arg( obj->getName() ) ); }
			else { say( QStringLiteral( "NOTHING MORE NAMED \"%1\"" ).arg( text ) ); status = 3; }
			continue;
		}
		if ( arg == "--run" )
		{
			QString text = next();
			if ( text.startsWith( '@' ) )
			{
				QFile f( text.mid( 1 ) );
				if ( f.open( QIODevice::ReadOnly ) ) text = QString::fromUtf8( f.readAll() );
			}
			QJsonParseError parseError;
			const QJsonDocument doc = QJsonDocument::fromJson( text.toUtf8(), &parseError );
			if ( !doc.isObject() ) { say( QStringLiteral( "BAD JSON: %1 (%2)" ).arg( text, parseError.errorString() ) ); status = 4; continue; }
			if ( !ensurePlugin() ) return 5;
			say( QStringLiteral( "RUN %1" ).arg( QString::fromUtf8( doc.toJson( QJsonDocument::Compact ) ) ) );
			QElapsedTimer clock;
			clock.start();
			QString error;
			QMetaObject::invokeMethod( dialog, "runFromMenu", Qt::DirectConnection, Q_RETURN_ARG( QString, error ), Q_ARG( QJsonObject, doc.object() ) );
			QCoreApplication::processEvents();
			newChat();
			printReports( clock.elapsed(), error );
			printRequests( false );
			continue;
		}
		if ( arg == "--prompt" )
		{
			const QString text = next();
			if ( !ensurePlugin() ) return 5;
			QPlainTextEdit* edit = dialog->findChild<QPlainTextEdit*>();
			if ( !edit ) { say( "NO PROMPT BOX" ); return 6; }
			newChat();
			say( QStringLiteral( "PROMPT %1" ).arg( text ) );
			QElapsedTimer clock;
			clock.start();
			edit->setPlainText( text );
			QMetaObject::invokeMethod( dialog, "onAsk", Qt::DirectConnection );
			for ( int k = 0; k < 20; ++k ) QCoreApplication::processEvents();
			// a request really sent (--key-from-app): its answer waited for, 5 minutes at most (Send is off meanwhile)
			if ( QPushButton* send = dialog->findChild<QPushButton*>( QStringLiteral( "aiSend" ) ) )
			{
				// ... and with the mock AI (--replies) until the panel stays idle a moment: its answer comes at once and can start
				// a job, and the job's summary request makes the panel busy again (without it nothing changes: the TIME lines
				// time the jobs)
				const bool mock = !qEnvironmentVariableIsEmpty( "LCM_HARNESS_REPLIES" );
				for ( int settle = 0; settle < 100 && clock.elapsed() < 300000; ++settle )
				{
					while ( !send->isEnabled() && clock.elapsed() < 300000 ) { QCoreApplication::processEvents( QEventLoop::AllEvents, 50 ); QThread::msleep( 10 ); }
					if ( !mock ) break;
					QElapsedTimer quiet;
					quiet.start();
					while ( quiet.elapsed() < 150 && send->isEnabled() ) { QCoreApplication::processEvents( QEventLoop::AllEvents, 20 ); QThread::msleep( 5 ); }
					if ( send->isEnabled() ) break;
				}
			}
			say( QStringLiteral( "CHAT:\n%1\nEND CHAT" ).arg( newChat() ) );
			printReports( clock.elapsed(), QString() );
			printRequests( false );
			continue;
		}
		if ( arg == "--route" || arg == "--routes" )
		{
			// where requests would go, nothing run: one, or a file of them (one a line; text after a tab is ignored)
			QStringList requests;
			if ( arg == "--route" ) requests << next();
			else
			{
				QFile f( next() );
				if ( f.open( QIODevice::ReadOnly | QIODevice::Text ) )
					for ( const QString& line : QString::fromUtf8( f.readAll() ).split( '\n' ) )
						if ( !line.trimmed().isEmpty() && !line.startsWith( '#' ) ) requests << line.section( '\t', 0, 0 ).trimmed();
			}
			if ( !ensurePlugin() ) return 5;
			for ( const QString& request : requests )
			{
				QString json;
				QMetaObject::invokeMethod( dialog, "routeRequest", Qt::DirectConnection, Q_RETURN_ARG( QString, json ), Q_ARG( QString, request ) );
				say( QStringLiteral( "ROUTE %1\t%2" ).arg( request, json.isEmpty() ? QStringLiteral( "GEMINI" ) : json ) );
			}
			continue;
		}
		if ( arg == "--steps-pdf" )
		{
			// the step report's PDF of the day (written in Documents\Leica Cloud Mapper\Reports, "(test)" in its name)
			if ( !ensurePlugin() ) return 5;
			QString path;
			QMetaObject::invokeMethod( dialog, "exportStepReport", Qt::DirectConnection, Q_RETURN_ARG( QString, path ) );
			say( QStringLiteral( "STEPS PDF %1" ).arg( path ) );
			continue;
		}
		if ( arg == "--steps-png" )
		{
			// the step report's first page as a picture
			const QString file = next();
			if ( !ensurePlugin() ) return 5;
			QString path;
			QMetaObject::invokeMethod( dialog, "exportStepReportPng", Qt::DirectConnection, Q_RETURN_ARG( QString, path ), Q_ARG( QString, file ) );
			say( QStringLiteral( "STEPS PNG %1" ).arg( path.isEmpty() ? QStringLiteral( "NOT SAVED" ) : path ) );
			continue;
		}
		if ( arg == "--attach" )
		{
			// a picture added to the next message, as the panel's Image button does
			const QString file = next();
			if ( !ensurePlugin() ) return 5;
			int waiting = 0;
			QMetaObject::invokeMethod( dialog, "attachPicture", Qt::DirectConnection, Q_RETURN_ARG( int, waiting ), Q_ARG( QString, file ) );
			say( QStringLiteral( "ATTACHED %1 (%2 picture(s) waiting)" ).arg( file ).arg( waiting ) );
			continue;
		}
		if ( arg == "--window" )
		{
			const QString file = next();
			if ( !ensurePlugin() ) return 5;
			if ( !stub.window || pluginActions.isEmpty() ) { say( "WINDOW: no window or no AI button" ); continue; }
			stub.window->show();
			pluginActions.front()->trigger();
			QApplication::processEvents();
			pluginActions.front()->trigger(); // (a second press: the same panel, not a second one)
			QApplication::processEvents();
			const QList<QDockWidget*> docks = stub.window->findChildren<QDockWidget*>();
			QStringList where;
			for ( QDockWidget* d : docks )
				where << QStringLiteral( "\"%1\" %2 at %3,%4 %5x%6%7" ).arg( d->windowTitle(), d->objectName() ).arg( d->x() ).arg( d->y() ).arg( d->width() ).arg( d->height() )
				                                                        .arg( d->isVisible() ? "" : " (hidden)" );
			QKeyEvent escape( QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier );
			QApplication::sendEvent( dialog, &escape );
			QApplication::processEvents();
			say( QStringLiteral( "WINDOW %1 dock(s): %2; panel in %3, %4x%5, %6 after Escape; 3D view %7x%8" )
			         .arg( docks.size() ).arg( where.join( "; " ) )
			         .arg( dialog->isWindow() ? QStringLiteral( "its own window" ) : QStringLiteral( "the window" ) )
			         .arg( dialog->width() ).arg( dialog->height() ).arg( dialog->isVisible() ? "open" : "CLOSED" )
			         .arg( stub.window->centralWidget()->width() ).arg( stub.window->centralWidget()->height() ) );
			say( QStringLiteral( "WINDOW PICTURE %1" ).arg( stub.window->grab().save( file ) ? file : QStringLiteral( "NOT SAVED" ) ) );
			continue;
		}
		if ( arg == "--test-mesh-cut" )
		{
			// the first mesh cut as the segmentation tool cuts it, then Undo, Redo, Undo: --test-mesh-cut
			if ( !ensurePlugin() ) return 5;
			QString result;
			QMetaObject::invokeMethod( dialog, "testMeshCutUndo", Qt::DirectConnection, Q_RETURN_ARG( QString, result ) );
			say( QStringLiteral( "MESH CUT TEST\n%1" ).arg( result ) );
			continue;
		}
		if ( arg == "--click" )
		{
			// a menu entry clicked as in Leica: a menu popped up with it, the mouse pressed and let go on it - the Undo watching
			// sees the click first, as in the app, then the entry runs. How long that took and the memory it left taken (with
			// --undo-watch the watching is on: a copy of the selected scan taken for Undo shows in the private bytes)
			const QString what = next();
			if ( !ensurePlugin() ) return 5;
			if ( !stub.window ) { say( "CLICK: needs --window" ); status = 8; continue; }
			for ( int k = 0; k < 5; ++k ) QCoreApplication::processEvents(); // (the watching starts once the window is up)
			QAction* action = nullptr;
			QMenu*   own    = nullptr;
			if ( what.startsWith( "panel:" ) )
			{
				// an entry of a menu of the panel's own, as its Style, Effort and Chat buttons pop them up
				own    = new QMenu( dialog );
				action = own->addAction( what.mid( 6 ) );
			}
			else
			{
				QList<QAction*> all = stub.window->findChildren<QAction*>();
				for ( QAction* a : dialog->findChildren<QAction*>() ) if ( !all.contains( a ) ) all << a;
				const QString words = QString( what ).remove( '&' );
				for ( QAction* a : all ) if ( !action && a->objectName() == what ) action = a;
				for ( QAction* a : all ) if ( !action && QString( a->text() ).remove( '&' ) == words ) action = a;
				for ( QAction* a : all ) if ( !action && !a->isSeparator() && QString( a->text() ).remove( '&' ).contains( words ) ) action = a;
			}
			if ( !action ) { say( QStringLiteral( "CLICK: no entry \"%1\"" ).arg( what ) ); status = 8; continue; }
			QMenu* menu = own ? own : new QMenu( stub.window );
			if ( !own ) menu->addAction( action );
			menu->popup( QPoint( 300, 200 ) );
			for ( int k = 0; k < 3; ++k ) QCoreApplication::processEvents();
			const QPoint  at     = menu->actionGeometry( action ).center();
			const QPointF global = menu->mapToGlobal( QPointF( at ) );
			auto watching = [&]()
			{
				QString s;
				return QMetaObject::invokeMethod( dialog, "testNativeStep", Qt::DirectConnection, Q_RETURN_ARG( QString, s ) ) ? s : QStringLiteral( "(this plugin does not tell)" );
			};
			const QObject* owner = action->parent();
			say( QStringLiteral( "CLICK \"%1\" (%2, made by %3)" )
			         .arg( QString( action->text() ).remove( '&' ), action->objectName().isEmpty() ? QStringLiteral( "no name" ) : action->objectName(),
			               owner ? QString::fromLatin1( owner->metaObject()->className() ) : QStringLiteral( "nothing" ) ) );
			const double before = privateMB();
			QElapsedTimer clock;
			clock.start();
			QMouseEvent press( QEvent::MouseButtonPress, QPointF( at ), global, Qt::LeftButton, Qt::LeftButton, Qt::NoModifier );
			QApplication::sendEvent( menu, &press );
			QMouseEvent release( QEvent::MouseButtonRelease, QPointF( at ), global, Qt::LeftButton, Qt::NoButton, Qt::NoModifier );
			QApplication::sendEvent( menu, &release );
			const qint64 ms    = clock.elapsed();
			const double after = privateMB();
			say( QStringLiteral( "CLICK COST %1 ms, private bytes %2 -> %3 MB (%4 MB)" ).arg( ms ).arg( before, 0, 'f', 0 ).arg( after, 0, 'f', 0 ).arg( after - before, 0, 'f', 0 ) );
			say( QStringLiteral( "CLICK WATCHING just after: %1" ).arg( watching() ) );
			// the next 0.8 s of the event loop: the watching's timer looks at what the click changed (a copy compared, then let go)
			qint64 longest = 0;
			QElapsedTimer waited;
			waited.start();
			while ( waited.elapsed() < 800 )
			{
				QElapsedTimer pass;
				pass.start();
				QCoreApplication::processEvents( QEventLoop::AllEvents, 20 );
				longest = std::max<qint64>( longest, pass.elapsed() );
				QThread::msleep( 5 );
			}
			say( QStringLiteral( "CLICK COST then: the longest pause %1 ms, private bytes %2 MB" ).arg( longest ).arg( privateMB(), 0, 'f', 0 ) );
			say( QStringLiteral( "CLICK WATCHING then: %1" ).arg( watching() ) );
			menu->deleteLater();
			continue;
		}
		if ( arg == "--wait" )
		{
			// keep the program running (its event loop) for some seconds: --wait 120 (the preview tab's server answers then)
			const int seconds = next().toInt();
			QElapsedTimer clock;
			clock.start();
			while ( clock.elapsed() < seconds * 1000LL ) { QCoreApplication::processEvents( QEventLoop::AllEvents, 50 ); QThread::msleep( 10 ); }
			say( QStringLiteral( "WAITED %1 s" ).arg( seconds ) );
			continue;
		}
		if ( arg == "--grab-dialogs" )
		{
			// Settings with each AI chosen and "Where on Earth is the scan?": pictures in the folder, and what they offer
			const QString value = next();
			if ( !ensurePlugin() ) return 5;
			QString result;
			QMetaObject::invokeMethod( dialog, "testGrabDialogs", Qt::DirectConnection, Q_RETURN_ARG( QString, result ), Q_ARG( QString, value ) );
			say( QStringLiteral( "DIALOGS\n%1" ).arg( result ) );
			continue;
		}
		if ( arg == "--test-measure" )
		{
			// the Measure tab (needs --window and LCM_TEST_MAPCHECK): --test-measure {"mode":"area","points":[[x,y,z],...],
			// "finish":true,"csv":"out.csv","png":"panel.png"} - the points clicked at real-world X Y Z on the selection
			const QString value = next();
			if ( !ensurePlugin() ) return 5;
			QString result;
			QMetaObject::invokeMethod( dialog, "testMeasure", Qt::DirectConnection, Q_RETURN_ARG( QString, result ), Q_ARG( QString, value ) );
			say( QStringLiteral( "MEASURE\n%1" ).arg( result ) );
			continue;
		}
		if ( arg == "--test-edit" )
		{
			// the Edit tab (needs --window and LCM_TEST_MAPCHECK): --test-edit {"load":true,"ops":[...],"apply":true,"save_dxf":true}
			const QString value = next();
			if ( !ensurePlugin() ) return 5;
			QString result;
			QMetaObject::invokeMethod( dialog, "testEdit", Qt::DirectConnection, Q_RETURN_ARG( QString, result ), Q_ARG( QString, value ) );
			say( QStringLiteral( "EDIT" ) + QLatin1Char( 10 ) + result );
			continue;
		}
		if ( arg == "--test-cad" )
		{
			// the CAD engine: its own check, then commands on the outline just made: --test-cad {"ops":[{"op":"drop","n":3},...],"save_dxf":true}
			const QString value = next();
			if ( !ensurePlugin() ) return 5;
			QString result;
			QMetaObject::invokeMethod( dialog, "testCad", Qt::DirectConnection, Q_RETURN_ARG( QString, result ), Q_ARG( QString, value ) );
			say( QStringLiteral( "CAD\n%1" ).arg( result ) );
			continue;
		}
		if ( arg == "--test-review" )
		{
			// the Review tab (the roof lines the 3D outline is unsure of): --test-review {"show":0,"png":"panel.png","keep":[0],"drop":[0],"keep_all":true}
			const QString value = next();
			if ( !ensurePlugin() ) return 5;
			QString result;
			QMetaObject::invokeMethod( dialog, "testReview", Qt::DirectConnection, Q_RETURN_ARG( QString, result ), Q_ARG( QString, value ) );
			say( QStringLiteral( "REVIEW\n%1" ).arg( result ) );
			continue;
		}
		if ( arg == "--test-map-check" )
		{
			// the Map check tab of the last model saved as KMZ / GDB (needs --window and LCM_TEST_MAPCHECK):
			// --test-map-check {"lat":..,"lon":..,"turn":30,"scale":1.5,"png":"panel.png","groundGlb":"photo.glb"}
			const QString value = next();
			if ( !ensurePlugin() ) return 5;
			QString result;
			QMetaObject::invokeMethod( dialog, "testMapCheck", Qt::DirectConnection, Q_RETURN_ARG( QString, result ), Q_ARG( QString, value ) );
			say( QStringLiteral( "MAP CHECK\n%1" ).arg( result ) );
			continue;
		}
		if ( arg == "--preview-dump" || arg == "--preview-save" )
		{
			// the preview tab of the last model saved as KMZ / GDB: --preview-dump <folder> (its page, model and info as
			// files), --preview-save <json | @file> (its Save, e.g. {"formats":["kmz","gdb"],"placement":{"lat":..}})
			QString value = next();
			if ( !ensurePlugin() ) return 5;
			if ( arg == "--preview-save" && value.startsWith( '@' ) )
			{
				QFile f( value.mid( 1 ) );
				value = f.open( QIODevice::ReadOnly ) ? QString::fromUtf8( f.readAll() ) : QString();
			}
			QString result;
			QMetaObject::invokeMethod( dialog, arg == "--preview-dump" ? "testPreviewDump" : "testPreviewSave", Qt::DirectConnection,
			                           Q_RETURN_ARG( QString, result ), Q_ARG( QString, value ) );
			say( QStringLiteral( "%1 %2" ).arg( arg == "--preview-dump" ? "PREVIEW DUMP" : "PREVIEW SAVE", result ) );
			continue;
		}
		if ( arg == "--test-search" )
		{
			// what the tool search lists for a text (needs --window for a main window): --test-search "top v"
			const QString text = next();
			if ( !ensurePlugin() ) return 5;
			for ( int k = 0; k < 5; ++k ) QCoreApplication::processEvents();
			QObject* shell = loader->instance()->findChild<QObject*>( "LeicaShell" );
			QString result = QStringLiteral( "no shell" );
			if ( shell ) QMetaObject::invokeMethod( shell, "testSearch", Qt::DirectConnection, Q_RETURN_ARG( QString, result ), Q_ARG( QString, text ) );
			say( QStringLiteral( "SEARCH \"%1\": %2" ).arg( text, result ) );
			continue;
		}
		if ( arg == "--cut-area" )
		{
			// the 3D view's "Cut out this area" at a point: --cut-area X,Y,Z [inside | outside], X Y Z the scan's own coordinates
			// (as Leica's point picking shows them), or the view's when the selected cloud has no shift
			const QStringList xyz = next().split( ',' );
			const QString keep = ( i + 1 < argc && !QString( argv[i + 1] ).startsWith( "--" ) ) ? next() : QString();
			if ( !ensurePlugin() ) return 5;
			for ( int k = 0; k < 5; ++k ) QCoreApplication::processEvents(); // (the shell is made once the window is up)
			QObject* shell = loader->instance()->findChild<QObject*>( "LeicaShell" );
			if ( !shell || xyz.size() != 3 ) { say( "CUT AREA: no shell, or not x,y,z" ); status = 7; continue; }
			CCVector3d P( xyz[0].toDouble(), xyz[1].toDouble(), xyz[2].toDouble() );
			for ( ccHObject* s : stub.selected )
				if ( s->isKindOf( CC_TYPES::POINT_CLOUD ) ) { P = static_cast<ccGenericPointCloud*>( s )->toLocal3d( P ); break; }
			QElapsedTimer clock;
			clock.start();
			QString result;
			QMetaObject::invokeMethod( shell, "testCutArea", Qt::DirectConnection, Q_RETURN_ARG( QString, result ), Q_ARG( double, P.x ),
			                           Q_ARG( double, P.y ), Q_ARG( double, P.z ), Q_ARG( QString, keep ) );
			QCoreApplication::processEvents();
			say( QStringLiteral( "CUT AREA %1" ).arg( result ) );
			if ( !keep.isEmpty() )
			{
				newChat();
				printReports( clock.elapsed(), QString() );
			}
			continue;
		}
		if ( arg == "--grab-panel" )
		{
			// a picture of the assistant panel: --grab-panel <png> [steps | classic]
			const QString file = next();
			const QString style = ( i + 1 < argc && !QString( argv[i + 1] ).startsWith( "--" ) ) ? next() : QString();
			if ( !ensurePlugin() ) return 5;
			bool ok = false;
			QMetaObject::invokeMethod( dialog, "grabPanel", Qt::DirectConnection, Q_RETURN_ARG( bool, ok ), Q_ARG( QString, file ), Q_ARG( QString, style ) );
			say( QStringLiteral( "PANEL %1 %2" ).arg( ok ? "SAVED" : "NOT SAVED", file ) );
			continue;
		}
		if ( arg == "--tree" )
		{
			const QString file = ( i + 1 < argc && !QString( argv[i + 1] ).startsWith( "--" ) ) ? next() : QString();
			QString text;
			QTextStream out( &text );
			dumpTree( stub.root, 0, out, !file.isEmpty() );
			out.flush();
			if ( file.isEmpty() ) say( QStringLiteral( "TREE:\n%1END TREE" ).arg( text ) );
			else
			{
				QFile f( file );
				if ( f.open( QIODevice::WriteOnly | QIODevice::Truncate ) ) { f.write( text.toUtf8() ); say( QStringLiteral( "TREE WRITTEN %1" ).arg( file ) ); }
			}
			continue;
		}
		if ( arg == "--stats" )
		{
			// each cloud whose name has <text>: its points, its box in real-world coordinates, its mean colour and its fields
			// (to compare a file saved and opened back - the SLPK round trip)
			const QString text = next();
			qulonglong meshTotals[4] = { 0, 0, 0, 0 };
			std::function<void( ccHObject* )> walk = [&]( ccHObject* o )
			{
				if ( o->isA( CC_TYPES::POINT_CLOUD ) && o->getName().contains( text, Qt::CaseInsensitive ) && o->getName() != QLatin1String( "vertices" ) )
				{
					ccPointCloud* c = static_cast<ccPointCloud*>( o );
					double lo[3] = { 1e300, 1e300, 1e300 }, hi[3] = { -1e300, -1e300, -1e300 }, rgb[3] = { 0, 0, 0 };
					for ( unsigned k = 0; k < c->size(); ++k )
					{
						const CCVector3d g = c->toGlobal3d( *c->getPoint( k ) );
						const double v[3] = { g.x, g.y, g.z };
						for ( int a = 0; a < 3; ++a ) { lo[a] = std::min( lo[a], v[a] ); hi[a] = std::max( hi[a], v[a] ); }
						if ( c->hasColors() )
						{
							const ccColor::Rgba& col = c->getPointColor( k );
							rgb[0] += col.r; rgb[1] += col.g; rgb[2] += col.b;
						}
					}
					QStringList fields;
					for ( unsigned s = 0; s < c->getNumberOfScalarFields(); ++s )
					{
						CCCoreLib::ScalarField* sf = c->getScalarField( static_cast<int>( s ) );
						sf->computeMinAndMax();
						double sum = 0;
						for ( unsigned k = 0; k < sf->size(); ++k ) sum += sf->getValue( k );
						fields << QStringLiteral( "%1 [%2 .. %3, mean %4]" ).arg( QString::fromStdString( sf->getName() ) ).arg( sf->getMin() ).arg( sf->getMax() )
						              .arg( sf->size() ? sum / sf->size() : 0.0, 0, 'f', 3 );
					}
					const double n = std::max( 1u, c->size() );
					say( QStringLiteral( "STATS %1: %2 points, box %3 %4 %5 .. %6 %7 %8, colours %9, fields: %10, EPSG %11" )
					         .arg( c->getName() ).arg( c->size() )
					         .arg( lo[0], 0, 'f', 3 ).arg( lo[1], 0, 'f', 3 ).arg( lo[2], 0, 'f', 3 )
					         .arg( hi[0], 0, 'f', 3 ).arg( hi[1], 0, 'f', 3 ).arg( hi[2], 0, 'f', 3 )
					         .arg( c->hasColors() ? QStringLiteral( "mean %1 %2 %3" ).arg( rgb[0] / n, 0, 'f', 2 ).arg( rgb[1] / n, 0, 'f', 2 ).arg( rgb[2] / n, 0, 'f', 2 )
					                              : QStringLiteral( "none" ) )
					         .arg( fields.isEmpty() ? QStringLiteral( "none" ) : fields.join( "; " ) )
					         .arg( c->hasMetaData( "LCM.epsg" ) ? c->getMetaData( "LCM.epsg" ).toString() : QStringLiteral( "-" ) ) );
				}
				if ( o->isKindOf( CC_TYPES::MESH ) && !o->isA( CC_TYPES::SUB_MESH ) && o->getName().contains( text, Qt::CaseInsensitive ) )
				{
					// a model: its vertices, triangles, box (real-world), materials with a picture
					ccGenericMesh* m = static_cast<ccGenericMesh*>( o );
					ccGenericPointCloud* v = m->getAssociatedCloud();
					double lo[3] = { 1e300, 1e300, 1e300 }, hi[3] = { -1e300, -1e300, -1e300 };
					std::vector<std::array<long long, 3>> places; // (corners in exactly the same place counted once)
					for ( unsigned k = 0; v && k < v->size(); ++k )
					{
						const CCVector3d g = v->toGlobal3d( *v->getPoint( k ) );
						const double p[3] = { g.x, g.y, g.z };
						for ( int a = 0; a < 3; ++a ) { lo[a] = std::min( lo[a], p[a] ); hi[a] = std::max( hi[a], p[a] ); }
						const CCVector3* raw = v->getPoint( k ); // (exactly: the same float coordinates)
						long long bits[3] = { 0, 0, 0 };
						std::memcpy( &bits[0], &raw->x, sizeof( raw->x ) );
						std::memcpy( &bits[1], &raw->y, sizeof( raw->y ) );
						std::memcpy( &bits[2], &raw->z, sizeof( raw->z ) );
						places.push_back( { bits[0], bits[1], bits[2] } );
					}
					std::sort( places.begin(), places.end() );
					const size_t distinct = static_cast<size_t>( std::unique( places.begin(), places.end() ) - places.begin() );
					int textured = 0;
					const ccMaterialSet* materials = m->getMaterialSet();
					if ( materials ) for ( const ccMaterial::CShared& mat : *materials ) if ( mat && mat->hasTexture() ) ++textured;
					meshTotals[0] += 1;
					meshTotals[1] += v ? v->size() : 0;
					meshTotals[2] += m->size();
					meshTotals[3] += distinct;
					say( QStringLiteral( "STATS MESH %1: %2 vertices (%14 places), %3 triangles, box %4 %5 %6 .. %7 %8 %9, %10 materials (%11 with a picture)%12, EPSG %13" )
					         .arg( m->getName() ).arg( v ? v->size() : 0 ).arg( m->size() )
					         .arg( lo[0], 0, 'f', 3 ).arg( lo[1], 0, 'f', 3 ).arg( lo[2], 0, 'f', 3 )
					         .arg( hi[0], 0, 'f', 3 ).arg( hi[1], 0, 'f', 3 ).arg( hi[2], 0, 'f', 3 )
					         .arg( materials ? static_cast<int>( materials->size() ) : 0 ).arg( textured )
					         .arg( m->hasTextures() ? QStringLiteral( ", texture coordinates" ) : QString() )
					         .arg( o->hasMetaData( "LCM.epsg" ) ? o->getMetaData( "LCM.epsg" ).toString() : QStringLiteral( "-" ) )
					         .arg( distinct ) );
				}
				for ( unsigned k = 0; k < o->getChildrenNumber(); ++k ) walk( o->getChild( k ) );
			};
			walk( stub.root );
			if ( meshTotals[0] > 0 )
				say( QStringLiteral( "STATS MESHES: %1 models, %2 vertices (%4 places), %3 triangles" ).arg( meshTotals[0] ).arg( meshTotals[1] ).arg( meshTotals[2] ).arg( meshTotals[3] ) );
			continue;
		}
		if ( arg == "--hash" )
		{
			// each cloud whose name has <text>: a 64-bit FNV-1a hash of its coordinates, colours, normal codes and every field
			// (its offset, its stored 4-byte values and the values as read), and how it is shown - two runs that print the same
			// lines have the very same clouds (the speed-up work of 11 Nov 2026: results and Undo checked byte for byte)
			const QString text = next();
			auto fnv = []( const void* data, size_t bytes, quint64 h = 1469598103934665603ULL ) -> quint64
			{
				const unsigned char* p = static_cast<const unsigned char*>( data );
				for ( size_t k = 0; k < bytes; ++k ) { h ^= p[k]; h *= 1099511628211ULL; }
				return h;
			};
			auto hex = []( quint64 h ) { return QStringLiteral( "%1" ).arg( h, 16, 16, QLatin1Char( '0' ) ); };
			std::function<void( ccHObject* )> walk = [&]( ccHObject* o )
			{
				if ( o->isA( CC_TYPES::POINT_CLOUD ) && o->getName().contains( text, Qt::CaseInsensitive ) )
				{
					ccPointCloud* c = static_cast<ccPointCloud*>( o );
					const unsigned n = c->size();
					quint64 xyz = 1469598103934665603ULL;
					for ( unsigned k = 0; k < n; ++k ) xyz = fnv( c->getPoint( k ), sizeof( CCVector3 ), xyz );
					QString colours = QStringLiteral( "none" ), normals = QStringLiteral( "none" );
					if ( c->hasColors() ) colours = hex( fnv( c->rgbaColors()->data(), c->rgbaColors()->size() * sizeof( ccColor::Rgba ) ) );
					if ( c->hasNormals() ) normals = hex( fnv( c->normals()->data(), c->normals()->size() * sizeof( CompressedNormType ) ) );
					QStringList fields;
					for ( unsigned s = 0; s < c->getNumberOfScalarFields(); ++s )
					{
						const CCCoreLib::ScalarField* sf = c->getScalarField( static_cast<int>( s ) );
						quint64 values = 1469598103934665603ULL;
						for ( size_t k = 0; k < sf->size(); ++k ) { const double v = sf->getValue( k ); values = fnv( &v, sizeof( v ), values ); }
						fields << QStringLiteral( "%1 (offset %2, stored %3, values %4)" ).arg( QString::fromStdString( sf->getName() ) )
						              .arg( sf->getOffset(), 0, 'g', 17 ).arg( hex( fnv( sf->getLocalValues(), sf->size() * sizeof( float ) ) ) ).arg( hex( values ) );
					}
					const CCVector3d shift = c->getGlobalShift();
					ccGLMatrix gl = c->getGLTransformationHistory();
					say( QStringLiteral( "HASH %1: %2 points, xyz %3, colours %4, normals %5, fields: %6; shown: colours %7, field %8 (%9), normals %10; "
					                     "shift %11 %12 %13, scale %14, transform %15" )
					         .arg( c->getName() ).arg( n ).arg( hex( xyz ) ).arg( colours ).arg( normals )
					         .arg( fields.isEmpty() ? QStringLiteral( "none" ) : fields.join( "; " ) )
					         .arg( c->colorsShown() ? 1 : 0 ).arg( c->getCurrentDisplayedScalarFieldIndex() ).arg( c->sfShown() ? 1 : 0 ).arg( c->normalsShown() ? 1 : 0 )
					         .arg( shift.x, 0, 'f', 6 ).arg( shift.y, 0, 'f', 6 ).arg( shift.z, 0, 'f', 6 ).arg( c->getGlobalScale(), 0, 'g', 17 )
					         .arg( hex( fnv( gl.data(), 16 * sizeof( float ) ) ) ) );
				}
				if ( o->isA( CC_TYPES::MESH ) && o->getName().contains( text, Qt::CaseInsensitive ) )
				{
					// a model (16 Nov 2026, the 3D model job's sorts on every core): its triangles' corners, its per-triangle normals,
					// texture corners and materials when it has them, its texture coordinates and pictures (its vertices, their
					// colours and normals are a cloud of their own: the line above, for its "vertices" child)
					const ccMesh* m = static_cast<const ccMesh*>( o );
					quint64 corners = 1469598103934665603ULL, triNormals = corners, texCorners = corners, triMaterials = corners;
					for ( unsigned t = 0; t < m->size(); ++t )
					{
						const CCCoreLib::VerticesIndexes* v = m->getTriangleVertIndexes( t );
						const unsigned c[3] = { v->i1, v->i2, v->i3 };
						corners = fnv( c, sizeof( c ), corners );
						int q[3] = { 0, 0, 0 };
						if ( m->hasTriNormals() ) { m->getTriangleNormalIndexes( t, q[0], q[1], q[2] ); triNormals = fnv( q, sizeof( q ), triNormals ); }
						if ( m->hasPerTriangleTexCoordIndexes() ) { m->getTriangleTexCoordinatesIndexes( t, q[0], q[1], q[2] ); texCorners = fnv( q, sizeof( q ), texCorners ); }
						if ( m->hasPerTriangleMtlIndexes() ) { const int k = m->getTriangleMtlIndex( t ); triMaterials = fnv( &k, sizeof( k ), triMaterials ); }
					}
					const TextureCoordsContainer* uv = m->getTexCoordinatesTable();
					QStringList pictures;
					if ( const ccMaterialSet* materials = m->getMaterialSet() )
						for ( const ccMaterial::CShared& mat : *materials )
						{
							if ( !mat || !mat->hasTexture() ) { pictures << QStringLiteral( "-" ); continue; }
							const QImage img = mat->getTexture();
							quint64 h = 1469598103934665603ULL;
							const size_t row = ( static_cast<size_t>( img.width() ) * img.depth() + 7 ) / 8; // (the pixels of each row, not its padding)
							for ( int y = 0; y < img.height(); ++y ) h = fnv( img.constScanLine( y ), row, h );
							pictures << QStringLiteral( "%1x%2 %3" ).arg( img.width() ).arg( img.height() ).arg( hex( h ) );
						}
					say( QStringLiteral( "HASH MESH %1: %2 vertices, %3 triangles, corners %4, triangle normals %5, texture corners %6, materials %7, "
					                     "texture coordinates %8, pictures: %9" )
					         .arg( m->getName() ).arg( m->getAssociatedCloud() ? m->getAssociatedCloud()->size() : 0 ).arg( m->size() ).arg( hex( corners ) )
					         .arg( m->hasTriNormals() ? hex( triNormals ) : QStringLiteral( "none" ) )
					         .arg( m->hasPerTriangleTexCoordIndexes() ? hex( texCorners ) : QStringLiteral( "none" ) )
					         .arg( m->hasPerTriangleMtlIndexes() ? hex( triMaterials ) : QStringLiteral( "none" ) )
					         .arg( uv ? hex( fnv( uv->data(), uv->size() * sizeof( TexCoords2D ) ) ) : QStringLiteral( "none" ) )
					         .arg( pictures.isEmpty() ? QStringLiteral( "none" ) : pictures.join( "; " ) ) );
				}
				for ( unsigned k = 0; k < o->getChildrenNumber(); ++k ) walk( o->getChild( k ) );
			};
			walk( stub.root );
			continue;
		}
		if ( arg == "--fields" )
		{
			// each cloud whose name has <text>: one line a field with what --hash leaves out of how it is shown - its min / max,
			// its ranges (displayed, saturation, log saturation: min start stop max), colour scale, steps, flags and a hash of its
			// histogram (16 Nov 2026: the LAS reader's min / max on every core, checked field for field against the old reader)
			const QString text = next();
			auto num = []( double v ) { return QString::number( v, 'g', 17 ); };
			auto range = [&num]( const ccScalarField::Range& r )
			{ return QStringLiteral( "%1 %2 %3 %4" ).arg( num( r.min() ), num( r.start() ), num( r.stop() ), num( r.max() ) ); };
			std::function<void( ccHObject* )> walk = [&]( ccHObject* o )
			{
				if ( o->isA( CC_TYPES::POINT_CLOUD ) && o->getName().contains( text, Qt::CaseInsensitive ) )
				{
					ccPointCloud* c = static_cast<ccPointCloud*>( o );
					for ( unsigned s = 0; s < c->getNumberOfScalarFields(); ++s )
					{
						const ccScalarField* sf = static_cast<const ccScalarField*>( c->getScalarField( static_cast<int>( s ) ) );
						const ccScalarField::Histogram& h = sf->getHistogram();
						quint64 bins = 1469598103934665603ULL;
						const unsigned char* p = reinterpret_cast<const unsigned char*>( h.data() );
						for ( size_t k = 0; k < h.size() * sizeof( unsigned ); ++k ) { bins ^= p[k]; bins *= 1099511628211ULL; }
						const ccColorScale::Shared& scale = sf->getColorScale();
						say( QStringLiteral( "FIELD %1 / %2: min %3, max %4; displayed %5; saturation %6; log saturation %7; scale %8; steps %9; "
						                     "symmetrical %10, log %11, NaN grey %12, zero shown %13; histogram %14 bins, max %15, hash %16" )
						         .arg( c->getName(), QString::fromStdString( sf->getName() ), num( sf->getMin() ), num( sf->getMax() ) )
						         .arg( range( sf->displayRange() ), range( sf->saturationRange() ), range( sf->logSaturationRange() ) )
						         .arg( scale ? scale->getName() + " " + scale->getUuid() : QStringLiteral( "none" ) )
						         .arg( sf->getColorRampSteps() )
						         .arg( sf->symmetricalScale() ? 1 : 0 ).arg( sf->logScale() ? 1 : 0 ).arg( sf->areNaNValuesShownInGrey() ? 1 : 0 )
						         .arg( sf->isZeroAlwaysShown() ? 1 : 0 )
						         .arg( h.size() ).arg( h.maxValue ).arg( bins, 16, 16, QLatin1Char( '0' ) ) );
					}
				}
				for ( unsigned k = 0; k < o->getChildrenNumber(); ++k ) walk( o->getChild( k ) );
			};
			walk( stub.root );
			continue;
		}
		if ( arg == "--octree" )
		{
			// each cloud whose name has <text>: its octree (or none) - the points in it, hashes of their cell codes in order and of
			// the points' order, how it is shown and its entry under the cloud (16 Nov 2026: a deleted scan's octree let go while
			// Undo holds it, and built again by Undo: the same octree, the same entry)
			const QString text = next();
			auto fnv = []( const void* data, size_t bytes, quint64 h ) -> quint64
			{
				const unsigned char* p = static_cast<const unsigned char*>( data );
				for ( size_t k = 0; k < bytes; ++k ) { h ^= p[k]; h *= 1099511628211ULL; }
				return h;
			};
			auto hex = []( quint64 h ) { return QStringLiteral( "%1" ).arg( h, 16, 16, QLatin1Char( '0' ) ); };
			std::function<void( ccHObject* )> walk = [&]( ccHObject* o )
			{
				if ( o->isA( CC_TYPES::POINT_CLOUD ) && o->getName().contains( text, Qt::CaseInsensitive ) )
				{
					// every octree entry under the cloud, one line each (17 Nov 2026: a cloud can hold two), with the octree's box,
					// the box of its points, its smallest cell and how many points share their smallest cell with the one before
					ccPointCloud* c = static_cast<ccPointCloud*>( o );
					auto vec = []( const CCVector3& v ) { return QStringLiteral( "%1 %2 %3" ).arg( v.x, 0, 'g', 9 ).arg( v.y, 0, 'g', 9 ).arg( v.z, 0, 'g', 9 ); };
					int entries = 0;
					for ( unsigned k = 0; k < c->getChildrenNumber(); ++k )
					{
						if ( !c->getChild( k )->isA( CC_TYPES::POINT_OCTREE ) ) continue;
						++entries;
						ccOctreeProxy*         proxy = static_cast<ccOctreeProxy*>( c->getChild( k ) );
						const ccOctree::Shared tree  = proxy->getOctree();
						const QString entry = QStringLiteral( "entry \"%1\" id %2, child %3 of %4, %5%6" )
						                          .arg( proxy->getName() ).arg( proxy->getUniqueID() ).arg( k ).arg( c->getChildrenNumber() )
						                          .arg( proxy->isEnabled() ? QStringLiteral( "enabled" ) : QStringLiteral( "disabled" ) )
						                          .arg( proxy->isVisible() ? QStringLiteral( ", visible" ) : QString() );
						if ( !tree ) { say( QStringLiteral( "OCTREE %1: no octree; %2" ).arg( c->getName(), entry ) ); continue; }
						quint64 codes = 1469598103934665603ULL, order = 1469598103934665603ULL;
						size_t  shared = 0;
						const CCCoreLib::DgmOctree::cellsContainer& cells = tree->pointsAndTheirCellCodes();
						for ( size_t j = 0; j < cells.size(); ++j )
						{
							codes = fnv( &cells[j].theCode, sizeof( cells[j].theCode ), codes );
							order = fnv( &cells[j].theIndex, sizeof( cells[j].theIndex ), order );
							if ( j > 0 && cells[j].theCode == cells[j - 1].theCode ) ++shared;
						}
						const ccBBox points = tree->getPointsBB();
						say( QStringLiteral( "OCTREE %1: %2 points, codes %3, order %4, %5 sharing a cell; box %6 / %7, points %8 / %9, cell %10; "
						                     "shown level %11 mode %12; %13" )
						         .arg( c->getName() ).arg( tree->getNumberOfProjectedPoints() ).arg( hex( codes ) ).arg( hex( order ) ).arg( shared )
						         .arg( vec( tree->getOctreeMins() ), vec( tree->getOctreeMaxs() ), vec( points.minCorner() ), vec( points.maxCorner() ) )
						         .arg( tree->getCellSize( CCCoreLib::DgmOctree::MAX_OCTREE_LEVEL ), 0, 'g', 9 )
						         .arg( tree->getDisplayedLevel() ).arg( static_cast<int>( tree->getDisplayMode() ) ).arg( entry ) );
					}
					if ( entries == 0 ) say( QStringLiteral( "OCTREE %1: none" ).arg( c->getName() ) );
				}
				for ( unsigned k = 0; k < o->getChildrenNumber(); ++k ) walk( o->getChild( k ) );
			};
			walk( stub.root );
			continue;
		}
		if ( arg == "--octree-compute" || arg == "--scale" )
		{
			// --octree-compute <text> <default | cell size>: an octree for each cloud whose name has <text>, as a pick computes one
			// ("default": computeOctree - it replaces the cloud's first octree entry, if any, and adds its own) or as Edit > Octree
			// > Compute's "Cell size at max level" does (ccEntityAction: a box of 2^21 cells of that size round the cloud's centre).
			// --scale <text> <factor>: the clouds scaled as Leica's feet-to-metres step does (ccPointCloud::scale about 0 0 0: an
			// octree's box multiplied, its cells kept). Neither is an Undo step. 17 Nov 2026: octrees a Delete must not let go
			const QString text = next(), how = next();
			std::function<void( ccHObject* )> walk = [&]( ccHObject* o )
			{
				for ( unsigned k = 0; k < o->getChildrenNumber(); ++k ) walk( o->getChild( k ) );
				if ( !o->isA( CC_TYPES::POINT_CLOUD ) || !o->getName().contains( text, Qt::CaseInsensitive ) ) return;
				ccPointCloud* c = static_cast<ccPointCloud*>( o );
				if ( arg == "--scale" )
				{
					const PointCoordinateType f = static_cast<PointCoordinateType>( how.toDouble() );
					c->scale( f, f, f, CCVector3( 0, 0, 0 ) );
					say( QStringLiteral( "SCALED %1 by %2" ).arg( c->getName() ).arg( f, 0, 'g', 9 ) );
					return;
				}
				if ( how == "default" )
				{
					const ccOctree::Shared tree = c->computeOctree( nullptr );
					say( QStringLiteral( "OCTREE COMPUTED %1: default, %2 points" ).arg( c->getName() ).arg( tree ? tree->getNumberOfProjectedPoints() : 0u ) );
					return;
				}
				const double              cellSize = how.toDouble();
				const PointCoordinateType half     = static_cast<PointCoordinateType>( cellSize * ( 1 << ccOctree::MAX_OCTREE_LEVEL ) / 2.0 );
				const ccBBox              own      = c->getOwnBB();
				const CCVector3           centre   = own.getCenter();
				c->deleteOctree();
				ccOctree::Shared tree( new ccOctree( c ) );
				if ( tree->build( centre - CCVector3( half, half, half ), centre + CCVector3( half, half, half ), nullptr, nullptr, nullptr ) > 0 )
				{
					ccOctreeProxy* proxy = new ccOctreeProxy( tree );
					proxy->setDisplay( c->getDisplay() );
					c->addChild( proxy );
				}
				say( QStringLiteral( "OCTREE COMPUTED %1: cell size %2, %3 points" ).arg( c->getName() ).arg( cellSize, 0, 'g', 9 ).arg( tree->getNumberOfProjectedPoints() ) );
			};
			walk( stub.root );
			continue;
		}
		if ( arg == "--clouds" )
		{
			const QString dirName = next(), text = next();
			QDir().mkpath( dirName );
			QFile names( QDir( dirName ).filePath( "names.txt" ) );
			if ( !names.open( QIODevice::WriteOnly | QIODevice::Truncate ) ) continue;
			int n = 0;
			bool haveOrigin = false;
			double ox = 0, oy = 0, oz = 0;
			std::function<void( ccHObject* )> walk = [&]( ccHObject* o )
			{
				if ( o->isA( CC_TYPES::POINT_CLOUD ) && o->getName().contains( text, Qt::CaseInsensitive ) )
				{
					ccPointCloud* c = static_cast<ccPointCloud*>( o );
					QFile f( QDir( dirName ).filePath( QStringLiteral( "%1.f32" ).arg( n ) ) );
					if ( f.open( QIODevice::WriteOnly | QIODevice::Truncate ) && c->size() )
					{
						if ( !haveOrigin )
						{
							const CCVector3d G = c->toGlobal3d( *c->getPoint( 0 ) );
							ox = std::floor( G.x ); oy = std::floor( G.y ); oz = 0.0;
							haveOrigin = true;
						}
						std::vector<float> buf;
						buf.reserve( static_cast<size_t>( c->size() / every + 1 ) * 3 );
						for ( unsigned p = 0; p < c->size(); p += every )
						{
							const CCVector3d G = c->toGlobal3d( *c->getPoint( p ) );
							buf.push_back( static_cast<float>( G.x - ox ) ); buf.push_back( static_cast<float>( G.y - oy ) ); buf.push_back( static_cast<float>( G.z - oz ) );
						}
						f.write( reinterpret_cast<const char*>( buf.data() ), static_cast<qint64>( buf.size() * sizeof( float ) ) );
						// its colours too, when it has them (<n>.rgb, three bytes a point: the floors in the scan's own colours)
						if ( c->hasColors() )
						{
							std::vector<unsigned char> rgb;
							rgb.reserve( buf.size() );
							for ( unsigned p = 0; p < c->size(); p += every )
							{
								const ccColor::Rgba& col = c->getPointColor( p );
								rgb.push_back( col.r ); rgb.push_back( col.g ); rgb.push_back( col.b );
							}
							QFile fr( QDir( dirName ).filePath( QStringLiteral( "%1.rgb" ).arg( n ) ) );
							if ( fr.open( QIODevice::WriteOnly | QIODevice::Truncate ) ) fr.write( reinterpret_cast<const char*>( rgb.data() ), static_cast<qint64>( rgb.size() ) );
						}
						// the LAS classes too, when it has them (<n>.cls, one byte a point)
						const int sfIndex = c->getScalarFieldIndexByName( "Classification" );
						if ( sfIndex >= 0 )
						{
							const CCCoreLib::ScalarField* sf = c->getScalarField( sfIndex );
							std::vector<unsigned char> classes;
							classes.reserve( buf.size() / 3 );
							for ( unsigned p = 0; p < c->size(); p += every )
							{
								const ScalarType v = sf->getValue( p );
								classes.push_back( static_cast<unsigned char>( std::isfinite( v ) ? std::max( 0.0f, std::min( 255.0f, static_cast<float>( v ) ) ) : 0.0f ) );
							}
							QFile fc( QDir( dirName ).filePath( QStringLiteral( "%1.cls" ).arg( n ) ) );
							if ( fc.open( QIODevice::WriteOnly | QIODevice::Truncate ) ) fc.write( reinterpret_cast<const char*>( classes.data() ), static_cast<qint64>( classes.size() ) );
						}
					}
					names.write( QStringLiteral( "%1\t%2\t%3\t%4 %5\n" ).arg( n ).arg( c->size() ).arg( c->getName() ).arg( ox, 0, 'f', 0 ).arg( oy, 0, 'f', 0 ).toUtf8() );
					++n;
				}
				for ( unsigned k = 0; k < o->getChildrenNumber(); ++k ) walk( o->getChild( k ) );
			};
			walk( stub.root );
			say( QStringLiteral( "CLOUDS WRITTEN %1: %2" ).arg( dirName ).arg( n ) );
			continue;
		}
		say( QStringLiteral( "UNKNOWN ARGUMENT %1" ).arg( arg ) );
		status = 1;
	}
	// this run's own settings folder (see above) deleted, the key in it too (nothing writes settings after this: _exit below,
	// which skips runSettings' destructor)
	runSettings.remove();
	fflush( stdout );
	// leave without tearing down the plugin and the clouds (fast, and no shutdown order to get right)
	_exit( status );
}

#include "harness.moc" // (the stand-ins with the class names of Leica's window, --undo-watch)
