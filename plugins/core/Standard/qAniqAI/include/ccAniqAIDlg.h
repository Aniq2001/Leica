//##########################################################################
//#                                                                        #
//#                 LEICA CLOUD MAPPER PLUGIN: qAniqAI                     #
//#                                                                        #
//##########################################################################

#ifndef CC_ANIQ_AI_DLG_HEADER
#define CC_ANIQ_AI_DLG_HEADER

#include "ccChatStyles.h"
#include <QByteArray>
#include <QDialog>
#include <QImage>
#include <QJsonArray>
#include <QJsonObject>
#include <QList>
#include <QString>

#include <functional>
#include <memory>
#include <vector>

//qCC_db
#include <ccHObject.h>

#include "ccAiProvider.h"

// LCM_WITH_TRIPO (LcmAiSources.cmake): 1 in the developer edition; 0 in the user edition (the dongle one), which has no
// Tripo at all - no button, no key, no code. Not defined counts as 0
// LCM_WITH_USAGE: the same for Credits and tokens (the window, its button, the "credits" operation, the token count)

class ccGenericMesh;
class ccGLWindowInterface;
class ccMainAppInterface;
class ccMapCheckPanel;
class ccMeasurePanel;
class ccReviewPanel;
class ccCadPanel;
class QAction;
class ccModelPreview;
class ccPointCloud;

class QCheckBox;
class QDockWidget;
class QDragEnterEvent;
class QDropEvent;
class QLabel;
class QLineEdit;
class QMainWindow;
class QMimeData;
class QModelIndex;
class QNetworkAccessManager;
class QNetworkReply;
class QPlainTextEdit;
class QPushButton;
class QScrollArea;
class QSplitter;
class QStackedWidget;
class QTextBrowser;
class QTimer;
class QWheelEvent;

namespace StepReport
{
	class View;
}

//! Assistant panel: a conversation that stays open beside the 3D view. Answers questions,
//! and runs operations straight away (Action), then sums up the result (Assistant).
class ccAniqAIDlg : public QDialog
{
	Q_OBJECT

public:
	ccAniqAIDlg( ccMainAppInterface* app, QWidget* parent = nullptr );

	//! Called before each question for a description of the current selection
	void setContextProvider( std::function<QString()> provider );

	//! Puts the cursor in the message box
	void focusPrompt();
	//! The panel shown in Leica's window, docked on the right of the 3D view (the dock made the first time): what the AI
	//! button and the DSM to DTM menu entry show. Without a main window (the harness), a window of its own
	void showDocked();

	//! For the launchers (the floating button, the greeting, the tab, Ask AI, the command bar): the quick-job buttons'
	//! labels and prompts, and a request asked as if typed in the box
	QList<QPair<QString, QString>> quickPrompts() const { return m_quickPrompts; }
	void askNow( const QString& prompt );
	//! The start screen (the user, 2 Nov: "when you open the AI agent it opens a bunch of options - you wanna chat or just
	//! use buttons only?"): shown when the panel is opened from the AI button or the floating button, unless the choice is
	//! remembered
	void offerStart();
	//! 0 chat (the box to type in, the buttons small), 1 buttons only (no box, the buttons big)
	void setWorkMode( int mode, bool store = true );

	//! Runs an action straight away (used by the DSM to DTM menu entry); the result shows
	//! in the conversation as usual. Returns false and fills 'error' when it fails.
	//! 'from' names where it was asked in the conversation ("Extensions": the menu entry; "3D view": the right-click menu)
	bool runNow( const QJsonObject& action, QString& error, const QString& from = QStringLiteral( "Extensions" ) );

	//! The part kept by the last "cut_area" (the shell's "Save it as..." saves it); 0 when none
	unsigned lastCutPartID() const { return m_lastCutPart; }

	//! A request from outside the panel (the tool search box, the 3D view's right-click menu): the panel shown, and the
	//! prompt sent as if typed ('send'), or put in the box to finish typing it (also when a job is running)
	void ask( const QString& prompt, bool send );

	//! The quick-job buttons' standard set: the button's name and the prompt it runs (also listed by the tool search)
	static QList<QPair<QString, QString>> standardQuickPrompts();

	//! Same as runNow, callable by name from another plugin (the DSM to DTM menu entry finds the
	//! assistant by its object name, so its runs land on the same Undo / Redo list). Shows the
	//! panel. Returns the error, empty when it worked.
	Q_INVOKABLE QString runFromMenu( const QJsonObject& action );

	//! Where a typed request would go, without running anything (the test harness's --route): the JSON action of a
	//! teaching example matched word for word ("_from": "example" / "teaching file"), of the local phrase recognisers,
	//! "undo" / "redo" - or empty when it would go to Gemini.
	Q_INVOKABLE QString routeRequest( const QString& prompt );

	//! An AI reply as the user reads it: without the model's leaked reasoning (AiReply::WithoutLeakedThinking); 'userText'
	//! is what the user typed (the test harness's --clean-reply)
	Q_INVOKABLE QString cleanReply( const QString& answer, const QString& userText );

	//! The AI script in use: "AI script v3 (shared)", "AI script v3 (built in)", "AI script: Leica's own (<why>)" (the status
	//! line; the test harness prints it)
	Q_INVOKABLE QString sharedAiStatus();
	//! The shared AI folder's tests (its Tests.tsv, or another): each request routed here and compared with the shared answer,
	//! the examples turned to Leica and back, a planted ASK example; a table, the counts, and "PASSED" or "FAILED n" last
	//! (the test harness's --shared-tests)
	Q_INVOKABLE QString sharedTests( const QString& testsPath );

	//! The day's step report as a PDF (Report (PDF)); its path, or empty (the test harness's --steps-pdf)
	Q_INVOKABLE QString exportStepReport();
	//! Its first page as a picture (the test harness's --steps-png)
	Q_INVOKABLE QString exportStepReportPng( const QString& path );
	//! A picture of the panel as it is (the test harness's --grab-panel), 'style' "steps" or "classic" (empty: as set)
	Q_INVOKABLE bool grabPanel( const QString& path, const QString& style );
	//! (test harness) adds a picture file to the next message, as the Image button does; the pictures waiting after it
	Q_INVOKABLE int attachPicture( const QString& path );
	//! (test harness, --test-mesh-cut) the first mesh in the tree cut as the segmentation tool cuts it (the triangles whose
	//! vertices are all in the first half of its box, taken out of it into a new mesh), then Undo, Redo and Undo again: the
	//! triangle and vertex counts at each stage, and whether the model came back whole
	Q_INVOKABLE QString testMeshCutUndo();
	//! (test harness, --click) the watching of the application's own tools: the step open (its name, the copies of the
	//! selected clouds taken before it, in MB) and the Undo list's length and last step
	Q_INVOKABLE QString testNativeStep();
	//! (test harness, --preview-dump) the preview tab of the last model saved as KMZ / GDB, as files in 'folder' (its page,
	//! model and info) and its address
	Q_INVOKABLE QString testPreviewDump( const QString& folder );
	//! (test harness, --preview-save) the preview tab's Save, with its request as JSON ({"formats": [...], "placement": {...}})
	Q_INVOKABLE QString testPreviewSave( const QString& json );
	//! (test harness, --test-map-check, with LCM_TEST_MAPCHECK set) the Map check of the last model saved as KMZ / GDB:
	//! opened (the satellite photo waited for), the place in 'json' set ({"lat","lon","turn","scale","png","groundGlb"}),
	//! what it shows (the model's display matrix, the photo's corners) and a picture of the panel and a GLB of the photo
	Q_INVOKABLE QString testMapCheck( const QString& json );
	//! (test harness, --test-measure, with LCM_TEST_MAPCHECK set) the Measure tab: {"mode": "distance" | "height" |
	//! "area", "points": [[x, y, z], ...], "finish": true, "csv": path} - points clicked at real-world X Y Z on the
	//! selected entity; the results (and the table written) returned
	Q_INVOKABLE QString testMeasure( const QString& json );

	//! The Measure tab (distances, heights, areas clicked in the 3D view - no AI): opened beside the assistant
	void openMeasure();
	//! Its button (the plugin's toolbar, Leica's everyday toolbar, the 3D view's right-click menu)
	QAction* measureAction();
	//! The Review tab (the roof lines the 3D outline is unsure of, one at a time: Keep or Drop - what is decided reaches the DXF)
	void openReview();
	QAction* reviewAction();
	//! The Edit tab (the outline's lines as a CAD drawing, edited by clicking in the 3D view; Apply puts it back into the outline kept for saving)
	void openEdit();
	QAction* editAction();
	//! (test harness) the Edit tab: {"load":true,"ops":[{"tool":"draw"},{"click_on":["ROOF_LINES",3,dx,dy]},{"pick":["ROOF_LINES",3]},{"finish":true},{"undo":2}...],"apply":true,"save_dxf":true,"png":path}
	Q_INVOKABLE QString testEdit( const QString& json );
	//! (test harness) the Review tab's lines; JSON {"show":row} {"keep":row} {"drop":row} {"png":path}; the rows and counts back
	Q_INVOKABLE QString testReview( const QString& json );
	//! (test harness) the CAD engine's own check, then {"ops":[...]} on the kept outline - see cadEditKept
	Q_INVOKABLE QString testCad( const QString& json );
	//! (test harness, --grab-dialogs) pictures in 'folder' of Settings with each AI chosen and of "Where on Earth is the
	//! scan?" (shown, not answered); what they offer, as text
	Q_INVOKABLE QString testGrabDialogs( const QString& folder );

	//! A 3D model saved as KMZ or GDB: its preview tab opened in the browser, to check it on a satellite photo (move,
	//! turn, resize it) before ArcGIS Pro - or the tab already open for it told of the new file
	void modelSaved( ccGenericMesh* mesh, const QString& path, const QString& format, int epsg, const QString& wkt );
	//! A 3D model to save as KMZ / GDB: shown in the Map check tab first, nothing written - the folder and the name set
	//! there ('path' offered), and the tab's Save KMZ / Save GDB / Save both writes the files once (the user, 30 Oct 2026:
	//! "instead saving twice i want it save by using that only for KMZ AND GDB"). False when the tab cannot open (no
	//! main window, the model not placed on Earth): the file is then written as before
	bool saveViaMapCheck( ccGenericMesh* mesh, const QString& path, int epsg, const QString& wkt );
	//! Where on Earth a model is for the Map check: 'asked' (an EPSG code), else its scan's system, else the user is
	//! asked (Malaysia's systems). False when cancelled
	bool mapCheckCrs( ccGenericMesh* mesh, int asked, int& epsg, QString& wkt );
	//! The assistant's "save the model as kmz / gdb": the model in the Map check tab, offered 'name' in the last save
	//! folder (saveViaMapCheck). 1: there; 0: the tab cannot open (written as before); -1: cancelled (where on Earth)
	int mapCheckOffer( ccGenericMesh* mesh, const QString& name, const QString& format, int askedEpsg );

	//! Makes this panel's Undo / Redo the application's: Ctrl+Z / Ctrl+Y anywhere in the main
	//! window, and CloudCompare's Delete (toolbar, Del key, DB tree menu) made undoable. Called
	//! once, for the main assistant only.
	void installAppWideUndo();

public slots:
	//! Deletes the selected entities the way Delete does, but undoably: they leave the DB tree
	//! and are kept until Undo puts them back (or they drop off the end of the Undo list).
	void deleteSelectedUndoable();
	//! The panel's Undo and Redo (also the everyday toolbar's Undo button)
	void onUndo();
	void onRedo();

protected slots:
	void onAsk();
	void onRun();
	void onClear();
	void onSettings();
	//! Settings: the AI (Gemini, ChatGPT, Claude), its key and model (a list: the key's own models once it is read),
	//! the picture key, and the panel's own choices. With 'grabTo' it is shown with 'provider' chosen, pictured into
	//! that file and closed (the test harness); its offer is returned as text
	QString settingsDialog( const QString& grabTo = QString(), const QString& provider = QString() );
#if LCM_WITH_USAGE
	//! Credits and tokens: Tripo's credits and jobs, the AI's tokens today and this month ('grabTo': the harness's picture)
	QString creditsDialog( const QString& grabTo = QString() );
#endif
	void onReplyFinished( QNetworkReply* reply );
	//! An answer of the AI as it came: from the network (onReplyFinished) or from the test harness's mock AI
	//! (LCM_HARNESS_REPLIES); 'retryAfterMs' from a Retry-After header, -1 without one
	void onReplyBody( int status, const QByteArray& payload, const QString& networkError, int retryAfterMs );

protected:
	//! Lets Ctrl+Z / Ctrl+Y through to Undo / Redo while the typing box has nothing of its own to undo
	bool eventFilter( QObject* watched, QEvent* event ) override;
	//! Esc closes the panel only when it is a window of its own: in Leica's window (a dock) it would leave an empty panel
	void reject() override;
	//! Pictures dropped on the panel go with the next message
	void dragEnterEvent( QDragEnterEvent* event ) override;
	void dropEvent( QDropEvent* event ) override;

	//! A picture added to the next message (the Image button, dragged onto the panel or pasted with Ctrl+V): what Gemini
	//! is sent, and how the panel shows it
	struct Attachment
	{
		QString    path;            //!< its file (empty when pasted)
		QString    name;
		QByteArray jpeg;            //!< what Gemini gets: at most 1,600 pixels across (empty: a grid Gemini cannot read)
		QImage     thumb;           //!< 56 pixels high, above the typing box
		QImage     preview;         //!< at most 220 pixels, in the conversation
		bool       raster = false;  //!< a GeoTIFF / ASC grid (heights, a map image): Leica opens it itself
	};
	//! Adds a picture (a file, or a pasted image with 'name'); false with 'error' in plain words
	bool addAttachment( const QString& path, const QImage& pasted, const QString& name, QString& error );
	//! The files dropped or chosen: the pictures and grids among them added, the rest named in the status line
	void addImageFiles( const QStringList& paths );
	//! The thumbnails above the typing box, each with its x
	void refreshAttachments();
	//! Pictures (files or an image) from a drop or the clipboard added; false when there were none
	bool takePictures( const QMimeData* mime );
	//! The pictures of a message, small, under it in the conversation
	void appendImages( const QList<Attachment>& images );
	//! the conversation kept, each entry drawn in the chat style in use (and all of it again when the style changes)
	void addChatEntry( const ChatStyles::Message& entry );
	void renderChat();
	void onAddImage();

	//! What a request to Gemini is for
	enum RequestKind
	{
		Question,      //!< the user's message
		Summary,       //!< summing up an operation that ran
		FailureReview  //!< explaining an operation that failed (and maybe proposing a fix)
	};

	void loadSettings();
	void saveSettings();
	void setBusy( bool busy, const QString& what = QString() );

	//! The quick-job buttons above the typing box: one click runs the prompt behind the button, as if it were typed
	//! (28 Oct, "add a button for prompts, or type a prompt by hand"). Right-click edits, removes or adds buttons; the
	//! list is kept in the settings (qAniqAI/quickPrompts: "label<TAB>prompt" each), the standard set when there is none
	void buildQuickBar();
	void runQuickPrompt( int index, bool intoBoxOnly );
	void quickPromptMenu( int index, const QPoint& where );
	bool editQuickPrompt( QString& label, QString& prompt, const QString& title );
	void saveQuickPrompts();
	void updateStatus( const QString& text = QString() );

	//! Adds one block ("You", "Action", "Assistant"...) to the conversation
	void appendBlock( const QString& who, const QString& colour, const QString& text, bool markdown = false );

	//! Sends a user turn (plus the remembered conversation) to the AI chosen in Settings
	void sendToAi( const QString& text, RequestKind kind );

	//! Runs an action now, or waits for Run when running straight away is switched off
	void handleAction( const QJsonObject& action, bool runNow );

	//! Runs the pending action and reports the result
	void runPending();
	//! the next of several jobs asked for at once ("remove the trees then classify"), when the one before it has finished
	void runNextQueued();

	//! Pulls a fenced JSON block out of the reply, if there is one
	static QJsonObject extractAction( const QString& text );

	//! Human-readable description of a pending action
	static QString describeAction( const QJsonObject& action );

	//! Runs one action. Returns false and fills 'error' on failure.
	bool runAction( const QJsonObject& action, QString& error );

	// individual operations
	bool opBuild( const QJsonObject& action, QString& error );
	bool opCreateSphere( double radius, double x, double y, double z, QString& error );
	bool opCreateBox( double w, double d, double h, double x, double y, double z, QString& error );
	bool opCreateCylinder( double radius, double height, double x, double y, double z, QString& error );
	bool opSamplePoints( ccHObject* entity, int count, QString& error );
	bool opSubsample( ccPointCloud* cloud, int count, QString& error );
	bool opSubsampleSpacing( ccPointCloud* cloud, double spacing, QString& error );
	bool opColorByHeight( ccPointCloud* cloud, const QString& axis, QString& error );
	bool opMoveToOrigin( ccHObject* entity, QString& error );
	bool opComputeOctree( ccPointCloud* cloud, QString& error );
	//! DSM to DTM: CSF ground extraction, then a gridded terrain surface (optionally saved as .asc)
	bool opDsmToDtm( ccPointCloud* cloud, const QJsonObject& action, QString& error );
	//! Cut and fill volume: one cloud against a base level, or two clouds against each other
	bool opVolume( const QJsonObject& action, QString& error );
	//! Keeps or removes points at / above / below a height
	bool opSlice( ccPointCloud* cloud, const QJsonObject& action, QString& error );
	//! Saves the selection (or everything, as BIN) in any format CloudCompare can write
	bool opSave( const QJsonObject& action, QString& error );
	bool opConvert( const QJsonObject& action, QString& error );
	bool opSections( const QJsonObject& action, QString& error );
	bool opOpenRaster( const QJsonObject& action, QString& error );
	bool opEditDtm( const QJsonObject& action, QString& error );
	bool opGroundVegetation( ccPointCloud* cloud, const QJsonObject& action, QString& error );
	bool opGroundVegetationView( const QJsonObject& action, QString& error );
	bool opSplitLevels( const QJsonObject& action, QString& error );
	//! A building's 2D drawings (building_2d_drawings): the footprint plan, the roof plan and a flat elevation of each side,
	//! flattened from its 3D outline (made too), as DXF and PNG
	bool opBuilding2dDrawings( ccPointCloud* cloud, const QJsonObject& action, QString& error );
	//! Traces building footprints (LAS class 6, or height above the ground) and saves them as DXF, SHP...
	bool opBuildingOutlines( ccPointCloud* cloud, const QJsonObject& action, QString& error );
	//! Background colour, point size, standard views, zoom, projection, colour mode
	bool opDisplay( const QJsonObject& action, QString& error );
	//! Keeps the points whose scalar field value (e.g. LAS class) is in a range or list
	bool opFilterByValue( const QJsonObject& action, QString& error );
	//! CSF: splits a cloud into ground and off-ground points
	bool opGroundFilter( ccPointCloud* cloud, const QJsonObject& action, QString& error );
	//! Runs a CloudCompare command-line sequence on the selection (this application, in the
	//! background) and loads the results back into the DB tree
	bool opCommandLine( const QJsonObject& action, QString& error );
	//! Automatic classification: ground, low / medium / high vegetation, buildings (LAS classes)
	bool opClassify( ccPointCloud* cloud, const QJsonObject& action, QString& error );
	//! Manual classification by rules: from classes, heights, a box, inside a polyline, a field range
	bool opSetClass( const QJsonObject& action, QString& error );
	//! Finds noise (isolated points, statistical outliers, points below or far above the ground)
	bool opCleanNoise( ccPointCloud* cloud, const QJsonObject& action, QString& error );
	//! Hillshade, slope, aspect and roughness maps of the ground, with optional contours
	bool opTerrain( ccPointCloud* cloud, const QJsonObject& action, QString& error );
	//! Takes the trees (and other vegetation) out of a cloud, or keeps only them
	bool opFilterTrees( ccPointCloud* cloud, const QJsonObject& action, QString& error );
	//! "Cut out this area" (the 3D view's right-click menu): what is inside an outline ("polygon", the view's X Y) of a
	//! cloud or a model ("entity") kept, or taken out ("keep": "inside" / "outside"); the rest hidden, nothing deleted
	bool opCutArea( const QJsonObject& action, QString& error );
	//! Keep or remove classes (buildings, vegetation...) of a scan with no classes yet: sorted by their shape first
	bool opFilterByShapeClasses( ccPointCloud* cloud, const QJsonObject& action, QString& error );
	//! Grids the cloud (highest / lowest / mean per cell) into a raster cloud, a surface, an ASC or a PNG
	bool opRasterize( ccPointCloud* cloud, const QJsonObject& action, QString& error );
	//! A solid, coloured 3D model (mesh) of the scan: screened Poisson, trimmed back to the scan
	bool opMakeModel( ccPointCloud* cloud, const QJsonObject& action, QString& error );
	bool opOptimizeModel( const QJsonObject& action, QString& error );
	//! Floor plans of an indoor scan: the floors found by height, the walls of each from a cut at
	//! 1.2 m, doors and windows in them, as lines (and a DXF)
	bool opFloorPlan( ccPointCloud* cloud, const QJsonObject& action, QString& error );
	//! "see inside the building": the roof and the ground cut off, the rest black, a plan picture from above (PNG)
	bool opSeeInside( ccPointCloud* cloud, const QJsonObject& action, QString& error );
	//! "make a fly-around video": viewpoints round the scan and an MP4 of the camera going round
	bool opFlyAround( const QJsonObject& action, QString& error );
	//! Pictures of the 3D view ("take a picture", "take 4 pictures"): PNG in Documents\Leica Cloud Mapper\Pictures
	bool opSnapshot( const QJsonObject& action, QString& error );
	//! "generate an image of the Kuching waterfront": a picture made by Gemini's picture model from the words (and from a
	//! picture to start from: the one sent with the request, or the last one made), saved as a PNG and shown
	bool opGeneratePicture( const QJsonObject& action, QString& error );
	//! A picture made by the AI, large, in the conversation (a click on it opens it)
	void appendPicture( const QString& path );
	//! "make a 3D model from this photo", "image to las": a building read off a photo (Gemini: its size, storeys, roof,
	//! windows, colours; the front wall cut out of the photo, straightened, as the front's texture) - a textured model and
	//! the same building as coloured points
	bool opBuildingFromPhoto( const QJsonObject& action, QString& error );
#if LCM_WITH_TRIPO
	//! Tripo on or off ("turn tripo on"), as the Tripo button does
	bool opTripoSwitch( const QJsonObject& action, QString& error );
#endif
	//! A 3D model of the selected scan from four pictures drawn from its points (front, back, left, right)
	bool opScanViewsModel( const QJsonObject& action, QString& error );
	//! The building alone, out of a scan (the ground round it left out, every point under it kept); null: not told apart
	ccPointCloud* buildingPointsOf( ccPointCloud* cloud, QString& how );
#if LCM_WITH_TRIPO
	void setTripoOn( bool on );
#endif
	//! "make it 4 angle": the back, left and right of the building in a picture (sent, or the last made) drawn by the picture
	//! model, the four shown side by side; "image to 3d model" next builds from them
	bool opPictureViews( const QJsonObject& action, QString& error );
	//! A building from fewer than four photos of the user's: asks for the other sides first (front, back, left, right - for
	//! an accurate model) and keeps the photos; true when it asked
	bool askForBuildingSides( const QJsonObject& action );
	//! "open C:\data\city.gdb": files opened with Leica's own readers (point clouds, models, GIS files), added to the tree
	bool opOpenFile( const QJsonObject& action, QString& error );
	bool opFootprintLines( ccPointCloud* cloud, const QJsonObject& action, QString& error );
	bool opFootprintColour( const QJsonObject& action, QString& error );
	bool opFootprintPolygons( const QJsonObject& action, QString& error );
	bool opFootprint3d( const QJsonObject& action, QString& error );
	bool opPolylinesToPolygons( const QJsonObject& action, QString& error );
	ccHObject* footprintGroup() const;
	//! What changed between two scans of one place: the areas that rose or sank, each with its
	//! area, volume and kind (new building, vegetation cut, stockpile...)
	bool opCompareScans( const QJsonObject& action, QString& error );
	//! A 3D model (GLB, OBJ...) or another scan laid over a scan: made its size, turned and moved onto it (Overlay::Fit)
	bool opOverlay( const QJsonObject& action, QString& error );
	//! Splits the selected cloud into square tiles saved as files in a folder
	bool opSplitTiles( ccPointCloud* cloud, const QJsonObject& action, QString& error );
	//! Runs steps (outlines, tree removal, classification...) on every file of a folder, or on the
	//! selected cloud tile by tile, saving each result as it goes
	bool opBatch( const QJsonObject& action, QString& error );
	//! One batch step on one cloud (the operations that work on a single cloud)
	bool runStepOnCloud( ccPointCloud* cloud, const QJsonObject& step, QString& error );

	//! Proposes an action without calling Gemini (Run still has to be pressed)
	void proposeLocally( const QJsonObject& action, const QString& prompt );

	//! The local phrase recognisers, in order (the order matters): the action for a request, empty when none owns it
	QJsonObject recogniseRequest( const QString& request );
	//! Adds one turn to the remembered conversation
	void remember( const QString& role, const QString& text );
	//! The shared AI folder's notes, each once a session (the user's lines it replaced, why it is not used)
	void showSharedNotes( const QStringList& notes );
	//! A shared example's action, or Leica's own reading of 'prompt' when it agrees with it (the same job, every key of the
	//! shared one the same) - Leica's own then runs with the details it adds
	QJsonObject sharedOrOwn( const QString& prompt, const QJsonObject& shared );

	//! Every file extension the installed I/O filters can save to (las, e57, ply...)
	static QStringList savableFormats();
	//! Adds "glTF binary (*.glb)" to the program's save formats (once; called when the panel is made)
	static void registerGlbFilter();

	//! Adds a result report on top of the answer box (and to the console)
	void showReport( const QString& report );

	//! First selected entity, or nullptr
	ccHObject* firstSelected() const;
	//! First selected cloud (looking inside a selected file or group), or nullptr
	ccPointCloud* firstSelectedCloud() const;
	//! Selection where plain groups (such as a loaded file's entry) are replaced by the clouds and meshes inside them
	ccHObject::Container resolvedSelection() const;

	ccMainAppInterface* m_app;

	QTextBrowser*   m_chat;
	QPlainTextEdit* m_promptEdit;
	QPushButton*    m_askButton;
	QPushButton*    m_runButton;
	QPushButton*    m_undoButton;
	QPushButton*    m_redoButton;
	QPushButton*    m_clearButton;
	QPushButton*    m_settingsButton;
#if LCM_WITH_USAGE
	QPushButton*    m_creditsButton = nullptr; //!< Credits and tokens
#endif
	QCheckBox*      m_includeScene;
#if LCM_WITH_TRIPO
	QPushButton*    m_tripoButton = nullptr; //!< Tripo on / off: 3D models from photos made by Tripo
#endif
	QPushButton*    m_styleButton = nullptr; //!< the panel's look: the ten themes of Settings > Style, one click away
	QPushButton*    m_effortButton = nullptr; //!< how hard the AI thinks: Auto, Low, Medium, High, Max
	QPushButton*    m_chatButton = nullptr;   //!< the chat's look: twenty chat styles
	class AiLauncher* m_launcher = nullptr;   //!< how the AI opens in Leica: the docked panel, a floating button, a tab...
	int             m_workMode = 0;           //!< 0 chat, 1 buttons only
	QWidget*        m_inputPane = nullptr;    //!< the box to type in with Send and Image
	QWidget*        m_startPage = nullptr;    //!< chat or buttons only?
	class QToolButton* m_modeChat = nullptr;
	class QToolButton* m_modeButtons = nullptr;
	QList<ChatStyles::Message> m_chatLog;     //!< the conversation, to draw again in another chat style
	QLabel*         m_statusLabel;
	QStackedWidget*   m_views = nullptr; //!< the classic text chat, or the step report
	StepReport::View* m_steps = nullptr; //!< the step report (each job a card; the day's PDF report)
	QPushButton*      m_imageButton = nullptr; //!< adds a picture to the next message
	QWidget*          m_attachBar   = nullptr; //!< the pictures waiting to go, above the typing box
	QWidget*          m_quickBar    = nullptr; //!< the quick-job buttons, above the typing box
	QSplitter*        m_split       = nullptr; //!< the steps above, the controls below, a bar between them to drag
	QScrollArea*      m_quickScroll = nullptr; //!< the quick-job buttons' room (smaller when the bar is dragged down)
	QWidget*          m_lower       = nullptr; //!< the controls under the bar
	//! The quick-job buttons folded away (the steps take their room) or all shown; remembered
	void foldQuickJobs( bool fold );
	//! The bar where it was left, else the quick-job buttons all shown
	void placeSplit();
	QList<QPair<QString, QString>> m_quickPrompts; //!< their label and prompt
	bool              m_quickLoaded = false;   //!< (the list read from the settings)
	unsigned          m_lastCutPart = 0;       //!< the part kept by the last cut_area (lastCutPartID)
	QList<Attachment> m_attachments;           //!< ... those pictures
	QList<Attachment> m_sending;               //!< the pictures of the message being sent to Gemini (cleared once sent)
	int               m_imageCount  = 0;       //!< (names of the pictures shown in the conversation)
	QList<QByteArray> m_lastAttached;          //!< the pictures of the last message that had some (JPEG): "make this photo look like night" starts from them
	QList<int>        m_lastAttachedSides;     //!< the side each of them is, as that message named them in turn ("front, back, left and right"); empty: not named
	QString           m_lastPicture;           //!< the last picture the AI made (a file): "make it night instead" starts from it
	bool              m_madeIsNewer = false;   //!< the last picture made is newer than the pictures last sent ("image to 3d" takes the newer)
	QList<QByteArray> m_buildingPhotos;        //!< the photos of a building gathered so far (its four sides asked for)
	QList<int>        m_buildingSides;         //!< the side each of them is, as its message named it (-1 not named)
	QJsonObject       m_buildingAction;        //!< ... the job to run once they are all here
	bool              m_waitingForSides = false; //!< the AI asked for the other sides of a building
	QList<QByteArray> m_lastViews;             //!< the last 4 views made (front, back, left, right): "image to 3d model" takes them
	bool              m_viewsNewer = false;    //!< ... and they are the newest pictures

	QString m_provider = QStringLiteral( "gemini" ); //!< the AI that answers: "gemini", "openai", "claude" (AiProvider)
	QString m_apiKey;    //!< ... its key in use (the developer edition: the environment's when set - AiProvider::EffectiveKey)
	QString m_savedApiKey;    //!< ... its key as saved in Settings (never the environment's: only this one is written back)
	QString m_savedGeminiKey; //!< the Gemini key as saved in Settings (m_geminiKey: the one in use)
	QString m_model;     //!< ... its model
	QString m_geminiKey; //!< the Gemini key: pictures are made by Google's models whichever AI answers
#if LCM_WITH_TRIPO
	QString m_tripoKey;  //!< the Tripo key (Settings): 3D models from photos made by Tripo, on the user's credits
	bool    m_tripoOn = false; //!< the Tripo button: photos to 3D by Tripo instead of Leica's own way
	QString m_tripoModel;   //!< Tripo's model (Settings; empty: its newest)
	QString m_tripoTexture; //!< ... and texture quality ("standard", "detailed")
#endif
	ccHObject* m_lastBuildingGroup = nullptr; //!< the group opBuildingFromPhoto added last (for opScanViewsModel, right after it)
	bool    m_runAtOnce = true; //!< run actions straight away (no Run button)
	QString m_chatStyle;          //!< "steps" (the step report) or one of ChatStyles' text styles ("classic", "bubbles"...)
	QString m_reportName;         //!< the name on the PDF report
	bool    m_inRequest = false;  //!< a typed request is being answered (the AI's words go to its step)

	QNetworkAccessManager*   m_network;
	std::function<QString()> m_contextProvider;
	QJsonObject              m_pendingAction;
	QString                  m_lastReport;        //!< the report of the operation that just ran
	QString                  m_lastError;         //!< why the last operation failed (empty when it worked)
	RequestKind              m_requestKind = Question;
	QJsonArray             m_history;       //!< recent turns, so "run it" or "make it white instead" make sense
	QString                m_lastPrompt;    //!< the question waiting for an answer
	AiProvider::Request          m_lastRequest; //!< the request sent, for a retry
	QString                      m_lastSystem;  //!< ... what it told the AI
	QList<AiProvider::Turn>      m_lastTurns;   //!< ... and the conversation it sent (asked again with another model)
	bool                         m_noFallbacks = false; //!< Claude's fallbacks were refused: asked without them
	int                    m_attempt = 0;   //!< retries of the request in flight
	bool                   m_triedLatest = false; //!< the model alias was tried after the chosen model was not found
	void postRequest();
	bool                   m_autoRun = false; //!< run the answer as soon as it arrives ("do it for me")
	bool                   m_nudged = false;    //!< this request was already sent back once for its operation (no loops)
	QString                m_nudgedFor;         //!< the request that was sent back
	QString                m_answeredInWords;  //!< the last request Gemini answered in words, not with an action: "do it for me" looks at it again
	QString                m_lastLocalRequest;   //!< the last request recognised here (a follow-up "include the windows" is added to it)
	QString                m_lastLocalOperation; //!< ... and the job it made
	unsigned               m_lastLocalCloud = 0; //!< ... and the cloud it ran on (a follow-up runs on it again)
	std::vector<unsigned>  m_selectionAfterJob;  //!< what was selected when the last job was done (picked since: "save it" saves that)
	QStringList            m_queuedRequests;     //!< the jobs still to run of a request that asked for several, one after the other

	// set by a batch while its steps run: where operations that write files put them (no dialogs),
	// the files they wrote, and (tiles) the part of the cloud a raster covers, in real coordinates
	QString     m_batchOutputFolder;
	QString     m_batchJobName;
	QStringList m_batchFiles;
	bool        m_rasterClip = false;
	double      m_rasterClipX0 = 0.0, m_rasterClipY0 = 0.0, m_rasterClipX1 = 0.0, m_rasterClipY1 = 0.0;

private:
	//! The model in the Map check (its triangles, place, files) and the web page's server (ccModelPreview, for --preview-dump)
	struct PreviewSession;
	std::shared_ptr<PreviewSession> m_preview;
	ccModelPreview*                 m_previewServer = nullptr;
	//! The Map check tab beside the assistant: a model saved as KMZ / GDB on a satellite photo in the 3D view, moved, turned
	//! or resized there before ArcGIS Pro (the user, 29 Oct 2026: "i dont want the thing open the user google chrome i want
	//! it like AI tab its compact")
	ccMeasurePanel*        m_measurePanel  = nullptr;
	QDockWidget*           m_measureDock   = nullptr;
	QAction*               m_measureAction = nullptr;
	ccReviewPanel*         m_reviewPanel   = nullptr;
	QDockWidget*           m_reviewDock    = nullptr;
	QAction*               m_reviewAction  = nullptr;
	ccCadPanel*            m_editPanel     = nullptr;
	QDockWidget*           m_editDock      = nullptr;
	QAction*               m_editAction    = nullptr;
	ccMapCheckPanel*       m_mapPanel    = nullptr;
	QDockWidget*           m_mapDock     = nullptr;
	QNetworkAccessManager* m_mapNet      = nullptr;
	unsigned               m_mapModelId  = 0; //!< the model, shown where the panel puts it (its display only)
	unsigned               m_mapGroundId = 0; //!< the satellite photo laid under it
	int                    m_mapFetch    = 0; //!< (the newest photo asked for)
	int                    m_groundFetch   = 0; //!< (the newest ground height asked for)
	int                    m_groundAnswers = 0; //!< ground heights come back (the test harness waits on them)
	double                 m_mapFetchedLat = 0.0, m_mapFetchedLon = 0.0; //!< where the photo and the ground were looked up
	QTimer*                m_mapRefetch    = nullptr; //!< ... looked up again where the model is moved to, once the typing stops
	void openMapCheck( ccGenericMesh* mesh );
	void showMapPlacement();
	void fetchMapPhoto();
	//! ArcGIS's ground under the model (Esri's World Elevation, over the internet) for the panel's base height
	void fetchMapGround();
	void layMapPhoto( const QImage& image, int x0, int y0, int cols, int rows, int zoom, int failed );
	void dropMapPhoto();
	void releaseMapModel();
	void saveFromMapCheck( const QStringList& formats );
	//! The preview tab's Save: the files written again with the place set there
	QJsonObject previewSave( const QJsonObject& request );
	QJsonObject previewInfo() const;

	//! What one action changed, with what is needed to take it back (Undo) and put it back again
	//! (Redo), like a word processor. Defined in the .cpp; this header only holds pointers to it.
	struct UndoRecord;
	std::vector<std::shared_ptr<UndoRecord>> m_undoStack; //!< most recent action last; capped (kMaxUndoSteps)
	std::vector<std::shared_ptr<UndoRecord>> m_redoStack; //!< actions undone, most recent undo last; cleared by a new action

	//! Enables the Undo / Redo buttons and names the step each would take in its tooltip
	void refreshUndoButtons();

	//! Shows the classic text chat or the step report (Settings > Chat style)
	void applyChatStyle();
	//! The look of the theme in use (Settings > Style) on the panel and its step report
	void applyTheme();
	//! Selects what a step made and shows it in the 3D view (a step's Show in 3D)
	void showStepResults( const QList<unsigned>& ids );
	//! what the last job made (its new entries in the tree), for a save of "the newest result" (target "newest")
	QList<unsigned> m_newestResults;
	//! the part of the last job's results that suits a file format (its lines, its model, its cloud...): see opSave
	ccHObject::Container newestResultsFor( const QString& format ) const;

	//! Adds a finished step to the Undo list (and clears Redo, as a new edit does in Word - a move of the 3D view does not)
	void pushUndo( const std::shared_ptr<UndoRecord>& step, bool clearRedo = true );
	//! Drops the oldest Undo steps while the list holds more than its memory budget (never the newest step, nor the newest
	//! one that holds something), and says in the Console which can no longer be undone
	void trimUndo();

	// ---- Leica Cloud Mapper's own tools and menus (segment, cross section, merge, colours, normals, scalar
	// fields, moves...) on the same Undo list, like Word: a step is opened just before one of them runs (a menu
	// entry, a toolbar or tool button, a shortcut), what it is about to touch is kept, and the step is filed
	// when it has run and changed something ----
	struct NativeStep;
	std::shared_ptr<NativeStep> m_native;       //!< the step being watched, until it is filed or found to have changed nothing
	int                         m_suspendNative = 0; //!< > 0 while the assistant itself changes the DB tree (its actions, Undo, Redo, Delete)
	QTimer*                     m_nativeTimer   = nullptr;
	bool                        m_nativeInstalled = false;

	//! Hooks the DB tree model, the menus, toolbars and tool dialogs of the main window
	void installNativeUndo( QMainWindow* window );
	//! A tool or menu entry is about to run: keeps what it may change ('heavy': copies of the selected clouds too)
	void openNativeStep( const QString& label, bool heavy, bool closing );
	//! Files the watched step if it changed something (now, or once the tool has finished and no dialog is open)
	void closeNativeStep( bool now );
	//! What the application's menus, buttons and keys are about to do (the application-wide event filter)
	void nativeHook( QObject* watched, QEvent* event );
	bool wheelGuard( QObject* watched, QWheelEvent* wheel ); //!< the wheel over an unclicked drop-down / spin box scrolls the panel instead
	void onTreeRowsAboutToBeRemoved( const QModelIndex& parent, int first, int last );
	void onTreeRowsInserted( const QModelIndex& parent, int first, int last );
	//! The segmentation tool is about to apply: keeps which points leave each cloud (from the tool's own visibility tables)
	void keepSegmentation( bool deleting );
	//! Keeps a 3D view's camera as it is now in the watched step (an accidental turn of the view goes back with Ctrl+Z)
	void watchView( ccGLWindowInterface* win );
};

#endif
