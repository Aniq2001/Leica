#include "ccManualDialog.h"

#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QTabWidget>
#include <QTextBrowser>
#include <QDialogButtonBox>
#include <QPushButton>
#include <QLabel>
#include <QDesktopServices>
#include <QUrl>
#include <QCoreApplication>
#include <QStandardPaths>
#include <QFile>
#include <QFileDialog>
#include <QMessageBox>

ccManualDialog::ccManualDialog(QWidget* parent)
    : QDialog(parent)
{
	setWindowTitle(QStringLiteral("Leica Cloud Mapper - Official User Manual & Complete Menu Reference"));
	setAttribute(Qt::WA_DeleteOnClose, false);
	resize(1080, 750);
	setMinimumSize(900, 600);

	QVBoxLayout* mainLayout = new QVBoxLayout(this);
	mainLayout->setContentsMargins(12, 12, 12, 12);
	mainLayout->setSpacing(10);

	// Header banner
	QHBoxLayout* headerLayout = new QHBoxLayout();
	QLabel* titleLabel = new QLabel(this);
	titleLabel->setTextFormat(Qt::RichText);
	titleLabel->setText(QStringLiteral(
		"<div style='background-color:#c8102e; color:#ffffff; padding:10px 16px; border-radius:5px;'>"
		"<span style='font-size:16pt; font-weight:bold;'>Leica Cloud Mapper</span> "
		"<span style='font-size:12pt; opacity:0.9;'>| Official User Manual &amp; Complete Menu Reference</span>"
		"</div>"
	));
	headerLayout->addWidget(titleLabel);
	mainLayout->addLayout(headerLayout);

	// Tabs
	QTabWidget* tabWidget = new QTabWidget(this);
	setupTabs(tabWidget);
	mainLayout->addWidget(tabWidget, 1);

	// Bottom control bar
	QHBoxLayout* bottomLayout = new QHBoxLayout();

	QPushButton* openPdfButton = new QPushButton(QStringLiteral("📄 Open PDF Manual"), this);
	openPdfButton->setCursor(Qt::PointingHandCursor);
	openPdfButton->setToolTip(QStringLiteral("Open the complete printable User Manual PDF"));
	openPdfButton->setStyleSheet(QStringLiteral("QPushButton { background-color: #c8102e; color: white; font-weight: bold; padding: 6px 14px; border-radius: 4px; border: none; } QPushButton:hover { background-color: #e01e38; }"));
	connect(openPdfButton, &QPushButton::clicked, this, []() {
		QString pdfPath = QCoreApplication::applicationDirPath() + "/Leica_Cloud_Mapper_User_Manual.pdf";
		if (!QFile::exists(pdfPath)) {
			pdfPath = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation) + "/Leica Cloud Mapper/Leica_Cloud_Mapper_User_Manual.pdf";
		}
		if (QFile::exists(pdfPath)) {
			QDesktopServices::openUrl(QUrl::fromLocalFile(pdfPath));
		} else {
			QMessageBox::warning(nullptr, "PDF Manual", "User manual PDF not found at:\n" + pdfPath);
		}
	});
	bottomLayout->addWidget(openPdfButton);

	QPushButton* savePdfButton = new QPushButton(QStringLiteral("💾 Save PDF Copy As..."), this);
	savePdfButton->setCursor(Qt::PointingHandCursor);
	savePdfButton->setToolTip(QStringLiteral("Save a copy of the User Manual PDF to another folder"));
	savePdfButton->setStyleSheet(QStringLiteral("QPushButton { padding: 6px 12px; border-radius: 4px; }"));
	connect(savePdfButton, &QPushButton::clicked, this, [this]() {
		QString srcPath = QCoreApplication::applicationDirPath() + "/Leica_Cloud_Mapper_User_Manual.pdf";
		if (!QFile::exists(srcPath)) {
			srcPath = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation) + "/Leica Cloud Mapper/Leica_Cloud_Mapper_User_Manual.pdf";
		}
		if (!QFile::exists(srcPath)) {
			QMessageBox::warning(this, "Save PDF", "Source PDF manual was not found.");
			return;
		}
		QString dest = QFileDialog::getSaveFileName(this, "Save User Manual PDF", "Leica_Cloud_Mapper_User_Manual.pdf", "PDF Documents (*.pdf)");
		if (!dest.isEmpty()) {
			if (QFile::exists(dest)) {
				QFile::remove(dest);
			}
			if (QFile::copy(srcPath, dest)) {
				QMessageBox::information(this, "Saved", "User manual PDF saved successfully to:\n" + dest);
			} else {
				QMessageBox::warning(this, "Save Failed", "Could not copy PDF to selected destination.");
			}
		}
	});
	bottomLayout->addWidget(savePdfButton);

	bottomLayout->addStretch(1);

	QDialogButtonBox* buttonBox = new QDialogButtonBox(QDialogButtonBox::Close, this);
	connect(buttonBox, &QDialogButtonBox::rejected, this, &QDialog::accept);
	bottomLayout->addWidget(buttonBox);

	mainLayout->addLayout(bottomLayout);
}

static QTextBrowser* createTabBrowser(QWidget* parent, const QString& htmlContent)
{
	QTextBrowser* browser = new QTextBrowser(parent);
	browser->setOpenExternalLinks(true);
	browser->setReadOnly(true);

	QString styledHtml = QStringLiteral(
		"<html><head><style>"
		"body { font-family: -apple-system, BlinkMacSystemFont, 'Segoe UI', Roboto, Helvetica, Arial, sans-serif; font-size: 10pt; line-height: 1.48; color: #e0e0e0; background-color: #1e1e1e; margin: 14px; }"
		"h1 { color: #ffffff; border-bottom: 2px solid #c8102e; padding-bottom: 4px; font-size: 14pt; margin-top: 8px; }"
		"h2 { color: #f28b82; font-size: 12pt; margin-top: 12px; margin-bottom: 6px; border-left: 3px solid #c8102e; padding-left: 6px; }"
		"h3 { color: #ffffff; font-size: 10.5pt; margin-top: 8px; margin-bottom: 4px; }"
		"p, li { margin-bottom: 5px; }"
		"table { border-collapse: collapse; width: 100%; margin: 8px 0; background-color: #262626; border-radius: 4px; font-size: 9.2pt; }"
		"th { background-color: #333333; color: #ffffff; text-align: left; padding: 7px 10px; font-weight: bold; border-bottom: 1px solid #444; }"
		"td { padding: 6px 10px; border-bottom: 1px solid #333; vertical-align: top; }"
		"tr:hover { background-color: #2d2d2d; }"
		"code { font-family: 'Consolas', 'Courier New', monospace; background-color: #2d2d2d; color: #4fc3f7; padding: 1px 5px; border-radius: 3px; font-size: 9pt; }"
		"pre { font-family: 'Consolas', 'Courier New', monospace; background-color: #262626; color: #81c784; padding: 8px; border-left: 3px solid #c8102e; border-radius: 3px; }"
		".badge { display: inline-block; padding: 2px 7px; border-radius: 3px; font-size: 8pt; font-weight: bold; background: #c8102e; color: #fff; margin-right: 5px; }"
		".note { background: #2a2d34; border-left: 4px solid #4fc3f7; padding: 7px 10px; margin: 8px 0; border-radius: 3px; }"
		".tip { background: #263328; border-left: 4px solid #81c784; padding: 7px 10px; margin: 8px 0; border-radius: 3px; }"
		".tool-item { background: #262626; border-left: 3px solid #c8102e; padding: 6px 10px; margin-bottom: 8px; border-radius: 3px; }"
		".tool-title { font-size: 10pt; font-weight: bold; color: #ffffff; margin-bottom: 3px; }"
		"</style></head><body>"
	) + htmlContent + QStringLiteral("</body></html>");

	browser->setHtml(styledHtml);
	return browser;
}

void ccManualDialog::setupTabs(QTabWidget* tabWidget)
{
	// ---------------- Tab 1: Navigation ----------------
	QString tab1 = QStringLiteral(
		"<h1>1. Overview & 3D Navigation</h1>"
		"<p>Leica Cloud Mapper is a high-performance reality capture application designed for aerial, drone, mobile, and terrestrial laser scanning datasets.</p>"
		"<h2>Two Ways to Access Documentation</h2>"
		"<div class='tip'><b>1. Inside Leica Cloud Mapper:</b> Click <code>Help -> Manual ...</code> or press <code>F1</code> to browse this interactive reference anytime.<br>"
		"<b>2. Standalone PDF:</b> Click <code>Help -> User Manual (PDF) ...</code> or click the <b>Open PDF Manual</b> button below to view or print the complete document.</div>"
		"<h2>3D View Mouse Navigation</h2>"
		"<table>"
		"<tr><th>Action</th><th>Mouse / Gesture</th><th>Description</th></tr>"
		"<tr><td><b>Rotate 3D View</b></td><td>Left Mouse Button Drag</td><td>Rotates around current rotation center</td></tr>"
		"<tr><td><b>Pan / Move</b></td><td>Right Mouse Button Drag</td><td>Translates view horizontally / vertically</td></tr>"
		"<tr><td><b>Zoom In / Out</b></td><td>Mouse Wheel Scroll</td><td>Zooms in towards cursor position</td></tr>"
		"<tr><td><b>Pick Rotation Center</b></td><td>Double Click on Point</td><td>Centers 3D rotation pivot on that surface</td></tr>"
		"</table>"
		"<h2>Top Menu Bar Architecture</h2>"
		"<p>The top menu bar in Leica Cloud Mapper comprises 7 main menus:</p>"
		"<ul>"
		"<li><b>File:</b> Loading, saving, project workspace management, UTM global shift, 3D mouse.</li>"
		"<li><b>Edit:</b> Point cloud operations, 23 scalar tools, 14 color tools, 10 normal tools, mesh filters.</li>"
		"<li><b>Tools:</b> Survey algorithms: SOR noise cleaning, DEM rasterization, registration (ICP), distances, volumes.</li>"
		"<li><b>View:</b> Viewport rendering, perspectives, live coordinate readouts, turntable locks, shaders.</li>"
		"<li><b>Extensions:</b> AI Assistant, DSM to DTM, CSF filter, CANUPO machine learning, Poisson 3D meshing.</li>"
		"<li><b>3D Views:</b> Multi-window layout, zooming, tiling, cascading.</li>"
		"<li><b>Help:</b> In-app manual (F1), PDF user manual, About.</li>"
		"</ul>"
	);
	tabWidget->addTab(createTabBrowser(tabWidget, tab1), QStringLiteral("1. Navigation"));

	// ---------------- Tab 2: File Menu ----------------
	QString tab2 = QStringLiteral(
		"<h1>2. File Menu (menuFile)</h1>"
		"<p>The <b>File Menu</b> manages data inputs, exports, session persistence, and hardware controllers:</p>"
		"<table>"
		"<tr><th>Action</th><th>Shortcut</th><th>Purpose &amp; Operation</th></tr>"
		"<tr><td><b>Open</b></td><td>Ctrl + O</td><td>Universal 3D importer: loads LAS/LAZ, E57, DXF, SHP, PLY, OBJ, PTS, XYZ with coordinates, RGB, and classifications.</td></tr>"
		"<tr><td><b>Open Recent...</b></td><td>&ndash;</td><td>Quick launcher maintaining a list of the last 10 loaded project files.</td></tr>"
		"<tr><td><b>Save</b></td><td>Ctrl + S</td><td>Exports selected entity to disk in chosen format with full scalar fields and classification.</td></tr>"
		"<tr><td><b>Save Project</b></td><td>Ctrl + Shift + S</td><td>Compiles entire workspace state into a single compressed <code>.bin</code> file preserving coordinate shifts and color ramps.</td></tr>"
		"<tr><td><b>Global Shift Settings</b></td><td>&ndash;</td><td>Handles large UTM / State Plane coordinates by applying temporary origin offset to eliminate single-precision GPU jitter; restores coordinates on export.</td></tr>"
		"<tr><td><b>Shortcut Settings</b></td><td>&ndash;</td><td>Customizes keyboard hotkeys for any menu item, toolbar button, or plugin tool.</td></tr>"
		"<tr><td><b>Primitive Factory</b></td><td>&ndash;</td><td>Parametric 3D CAD shape creator (Plane, Box, Sphere, Cylinder, Cone, Torus, Dish).</td></tr>"
		"<tr><td><b>3D Mouse</b></td><td>&ndash;</td><td>Configures 3Dconnexion SpaceMouse hardware controllers: sensitivity, axis inversion, and flight navigation.</td></tr>"
		"<tr><td><b>Close All</b></td><td>&ndash;</td><td>Closes all loaded entities and clears database RAM buffers.</td></tr>"
		"<tr><td><b>Quit</b></td><td>&ndash;</td><td>Safely exits Leica Cloud Mapper, prompting to save changes.</td></tr>"
		"</table>"
	);
	tabWidget->addTab(createTabBrowser(tabWidget, tab2), QStringLiteral("2. File Menu"));

	// ---------------- Tab 3: Edit Menu ----------------
	QString tab3 = QStringLiteral(
		"<h1>3. Edit Menu (menuEdit)</h1>"
		"<h2>Direct Actions</h2>"
		"<table>"
		"<tr><th>Action</th><th>Purpose &amp; Operation</th></tr>"
		"<tr><td><b>Clone &amp; Merge</b></td><td>Duplicates entity for safe backup, or combines multiple clouds into a single unified cloud.</td></tr>"
		"<tr><td><b>Subsample</b></td><td>Decimates clouds using Spatial (minimum distance, e.g. 0.05 m), Random (target count), or Octree algorithms.</td></tr>"
		"<tr><td><b>Apply Transformation</b></td><td>Applies 4x4 matrix, rotation angles, or translation vector (dx, dy, dz).</td></tr>"
		"<tr><td><b>Multiply / Scale</b></td><td>Scales coordinates along X, Y, Z (e.g. feet to meters conversion factor 0.3048).</td></tr>"
		"<tr><td><b>Translate / Rotate</b></td><td>Interactive on-screen 3D gizmo with rotation rings and translation arrows.</td></tr>"
		"<tr><td><b>Segment (Scissors)</b></td><td>Interactive polygon scissors cut tool: slices points inside or outside a 2D screen polygon.</td></tr>"
		"<tr><td><b>Crop &amp; Edit Global Shift</b></td><td>Crops to bounding box and inspects/edits coordinate offset origin.</td></tr>"
		"<tr><td><b>Delete</b></td><td>Permanently purges selected entity from database.</td></tr>"
		"</table>"

		"<h2>Scalar Fields Submenu (23 Tools)</h2>"
		"<p><b>SF Manager</b> (channel control), <b>Show Histogram</b> (value frequency curve), <b>Compute Stat. Params</b> (Gauss/Weibull fit), <b>Gradient</b> (spatial derivative), <b>Gaussian / Bilateral Filter</b> (spatial smoothing), <b>Filter By Value</b> (threshold extractor), <b>Convert to RGB / Random RGB</b> (bakes colors), <b>Add Classification / ID SF</b>, <b>Export/Set Coord &amp; Normals</b>, <b>Interpolate SF</b>, <b>Split Cloud (Integer Values)</b>, <b>Arithmetic</b> (<code>+</code>, <code>-</code>, <code>*</code>, <code>/</code>), <b>Color Scales Manager</b>, <b>Delete / Delete All</b>.</p>"

		"<h2>Colors &amp; Normals Submenus</h2>"
		"<p><b>Colors:</b> Set unique solid color, apply ramp from scalar field, colorize tint, adjust levels, height rainbow ramp, greyscale conversion, enhance with intensities, and RGB noise filters (Mean, Median, Gaussian, Bilateral).<br>"
		"<b>Normals:</b> Compute surface normals (Plane/Quadric fit), invert normals, orient consistently via Minimum Spanning Tree (MST) or Fast Marching, convert to HSV colors, convert to geological Dip &amp; Dip-Direction, and shift points along normals.</p>"

		"<h2>Mesh, Sensors &amp; Toggle Submenus</h2>"
		"<p><b>Mesh:</b> Delaunay 2.5D TIN surface triangulation (XY plane or best fit), surface between 2 polylines, mesh scan grids, convert texture to RGB, sample points, Laplacian smooth, subdivide, measure surface area, and measure watertight volume.<br>"
		"<b>Sensors:</b> TLS/GBL scanner modeling, depth buffer inspection, camera sensor frustum, error uncertainty projection, sensor ranges, and scattering angles.<br>"
		"<b>Toggle:</b> Toggle visibility (<code>V</code>), colors (<code>C</code>), normals (<code>N</code>), scalar fields (<code>S</code>), materials (<code>M</code>), and 3D floating name labels (<code>D</code>).</p>"
	);
	tabWidget->addTab(createTabBrowser(tabWidget, tab3), QStringLiteral("3. Edit Menu"));

	// ---------------- Tab 4: Tools Menu ----------------
	QString tab4 = QStringLiteral(
		"<h1>4. Tools Menu (menuTools)</h1>"
		"<h2>Clean Submenu</h2>"
		"<table>"
		"<tr><th>Menu Item</th><th>Purpose &amp; Operation</th></tr>"
		"<tr><td><b>SOR Filter</b></td><td>Statistical Outlier Removal: removes airborne dust, rain/fog scatter, and multipath errors by calculating mean distance to k-nearest neighbors and rejecting outliers beyond n standard deviations.</td></tr>"
		"<tr><td><b>Noise Filter</b></td><td>Density-based radius filter: removes points that have fewer than N neighbors within a given spherical search radius.</td></tr>"
		"<tr><td><b>Remove Duplicate Points</b></td><td>Finds and removes duplicate points sharing identical XYZ coordinates within tolerance.</td></tr>"
		"</table>"

		"<h2>Projection &amp; Registration Submenus</h2>"
		"<table>"
		"<tr><th>Menu Item</th><th>Purpose &amp; Operation</th></tr>"
		"<tr><td><b>Rasterize (and Contour Plot)</b></td><td>Grids 3D cloud into 2.5D raster DEM, hillshade, slope map, and generates vector contour intervals exported directly to AutoCAD DXF or Shapefiles.</td></tr>"
		"<tr><td><b>Unroll</b></td><td>Unrolls cylindrical, conical, or profile surfaces (tunnels, pipes, tanks) onto flat 2D planes for inspection.</td></tr>"
		"<tr><td><b>Match BB Centers / Scales</b></td><td>Coarse alignment: aligns bounding box centers or scales moving cloud to reference cloud.</td></tr>"
		"<tr><td><b>Align (Point Pairs Picking)</b></td><td>Interactive tie-point alignment: computes rigid 6-DOF transformation from picked point pairs using Horn's quaternion algorithm.</td></tr>"
		"<tr><td><b>Fine Registration (ICP)</b></td><td>Sub-millimeter automated registration: locks overlapping scans together using Iterative Closest Point algorithm.</td></tr>"
		"<tr><td><b>Move BB Center to Origin</b></td><td>Translates cloud bounding-box center, minimum, or maximum corner to <code>(0, 0, 0)</code>.</td></tr>"
		"</table>"

		"<h2>Distances &amp; Volume Submenus</h2>"
		"<table>"
		"<tr><th>Menu Item</th><th>Purpose &amp; Operation</th></tr>"
		"<tr><td><b>Cloud / Cloud Dist</b></td><td>Computes true 3D Euclidean distances between compared and reference clouds with colored heatmap and histogram.</td></tr>"
		"<tr><td><b>Cloud / Mesh Dist</b></td><td>Measures orthogonal signed distance from points to 3D CAD mesh polygons for BIM tolerance checks.</td></tr>"
		"<tr><td><b>Cloud / Primitive Dist</b></td><td>Measures radial or planar distances to fitted cylinder, sphere, plane, or cone.</td></tr>"
		"<tr><td><b>Compute 2.5D Volume</b></td><td>Calculates cut and fill earthworks quantities above/below a datum plane or between two survey clouds.</td></tr>"
		"</table>"

		"<h2>Segmentation, Fit &amp; Picking</h2>"
		"<table>"
		"<tr><th>Menu Item</th><th>Purpose &amp; Operation</th></tr>"
		"<tr><td><b>Label Connected Components</b></td><td>Unsupervised spatial clustering: isolates distinct trees, cars, poles, or buildings.</td></tr>"
		"<tr><td><b>Cross Section &amp; Extract Sections</b></td><td>Interactive 3D clipping box and stationed corridor profile generator along polylines.</td></tr>"
		"<tr><td><b>Fit: Plane / Sphere / Circle / Quadric</b></td><td>Fits mathematical shapes to selected points and outputs centroid, normal, radius, RMS, and residuals.</td></tr>"
		"<tr><td><b>Level</b></td><td>Picks 3 points on a flat floor/pad to rotate entire cloud so the plane is perfectly horizontal (Z=0).</td></tr>"
		"<tr><td><b>Point / List Picking &amp; Trace Polyline</b></td><td>Interactive spot coordinate queries, CSV coordinate logging, and 3D CAD breakline digitizing (Ctrl+P).</td></tr>"
		"<tr><td><b>Sand Box (Research)</b></td><td>Experimental algorithms: Kd-tree, PCA fit, Best-fit quadric, Auto align, SNE/CNE tests, Inner rectangle.</td></tr>"
		"</table>"
	);
	tabWidget->addTab(createTabBrowser(tabWidget, tab4), QStringLiteral("4. Tools Menu"));

	// ---------------- Tab 5: View Menu ----------------
	QString tab5 = QStringLiteral(
		"<h1>5. View Menu (menuDisplay)</h1>"
		"<table>"
		"<tr><th>Action</th><th>Shortcut</th><th>Purpose &amp; Operation</th></tr>"
		"<tr><td><b>Full Screen</b></td><td>F9</td><td>Maximizes application window across entire monitor.</td></tr>"
		"<tr><td><b>Full Screen (3D View)</b></td><td>F11</td><td>Maximizes exclusive 3D viewport, hiding all toolbars and panels.</td></tr>"
		"<tr><td><b>Refresh</b></td><td>F5</td><td>Forces redrawing and cache revalidation of the 3D scene.</td></tr>"
		"<tr><td><b>Toggle Centered Perspective</b></td><td>F3</td><td>Orbits camera around the active scene rotation center.</td></tr>"
		"<tr><td><b>Toggle Viewer Based Perspective</b></td><td>F4</td><td>First-person walk-through camera perspective mode.</td></tr>"
		"<tr><td><b>Show Cursor Coordinates</b></td><td>&ndash;</td><td>Displays live 3D coordinates (X, Y, Z) under mouse cursor in real time.</td></tr>"
		"<tr><td><b>Lock Rotation About Axis</b></td><td>L</td><td>Restricts turntable rotation strictly about Z-axis for architectural viewing.</td></tr>"
		"<tr><td><b>Enter Bubble-View Mode</b></td><td>B</td><td>Enters panoramic spherical scanner viewpoint mode.</td></tr>"
		"<tr><td><b>Camera Link</b></td><td>&ndash;</td><td>Synchronizes camera movements across multiple tiled 3D viewports.</td></tr>"
		"<tr><td><b>Render to File</b></td><td>&ndash;</td><td>Renders current 3D view to high-resolution PNG, TIFF, or JPEG images.</td></tr>"
		"<tr><td><b>Display Settings</b></td><td>&ndash;</td><td>Configures OpenGL MSAA anti-aliasing, background color, point size.</td></tr>"
		"<tr><td><b>Camera Settings</b></td><td>&ndash;</td><td>Sets exact numeric eye position, pivot target, and FOV angle.</td></tr>"
		"<tr><td><b>Toggle Clipping Planes</b></td><td>F12</td><td>Enables 6 orthogonal clipping planes to slice through 3D models.</td></tr>"
		"<tr><td><b>Save Viewport as Object</b></td><td>Ctrl + V</td><td>Saves camera view bookmark in database tree.</td></tr>"
		"<tr><td><b>Adjust Zoom / View Info</b></td><td>&ndash;</td><td>Displays current camera distance and scene bounding box metrics.</td></tr>"
		"<tr><td><b>Lights Submenu</b></td><td>&ndash;</td><td>Toggles Sun light, Custom light, and sets custom light position.</td></tr>"
		"<tr><td><b>Shaders &amp; Filters Submenu</b></td><td>&ndash;</td><td>Enables Eye Dome Lighting (EDL), SSAO, and Color Ramp shaders.</td></tr>"
		"<tr><td><b>Active Scalar Field Submenu</b></td><td>&ndash;</td><td>Toggles color scale visibility and cycles previous/next scalar fields.</td></tr>"
		"<tr><td><b>Console</b></td><td>F8</td><td>Toggles the bottom log console panel.</td></tr>"
		"<tr><td><b>Toolbars Submenu</b></td><td>&ndash;</td><td>Toggles visibility of Main, Scalar Fields, and View toolbars.</td></tr>"
		"<tr><td><b>Reset GUI Positions &amp; VBOs</b></td><td>&ndash;</td><td>Restores default panel docking layout and reinitializes GPU vertex buffers.</td></tr>"
		"</table>"
	);
	tabWidget->addTab(createTabBrowser(tabWidget, tab5), QStringLiteral("5. View Menu"));

	// ---------------- Tab 6: Extensions Menu ----------------
	QString tab6 = QStringLiteral(
		"<h1>6. Extensions Menu (menuPlugins)</h1>"
		"<div class='tool-item'><div class='tool-title'>1. CANUPO</div><p><b>Multi-scale 3D Classifier:</b> Analyzes geometric dimensionality across multiple spherical scales to separate complex classes (vegetation vs rock, gravel vs pavement).</p></div>"
		"<div class='tool-item'><div class='tool-title'>2. CSF Filter</div><p><b>Cloth Simulation Filter:</b> Inverts point cloud and simulates a virtual cloth dropping over it to extract bare-earth ground models from steep topography.</p></div>"
		"<div class='tool-item'><div class='tool-title'>3. PoissonRecon</div><p><b>Watertight 3D Meshing:</b> Converts point clouds into continuous, watertight 3D meshes with closed holes for 3D printing and GIS 3D Tiles.</p></div>"
		"<div class='tool-item'><div class='tool-title'>4. VoxFall</div><p><b>Rockfall Simulation:</b> Voxel-based slope stability and rockfall trajectory modeling along cliff faces.</p></div>"
		"<div class='tool-item'><div class='tool-title'>5. Gemini AI Assistant</div><p><b>Conversational AI Engine:</b> Executes complete survey pipelines from plain English or Bahasa Malaysia text.</p></div>"
		"<div class='tool-item'><div class='tool-title'>6. Batch Processor</div><p><b>Automated Batch Runner:</b> Processes hundreds of LAS, E57, or DXF files in batch script mode.</p></div>"
		"<div class='tool-item'><div class='tool-title'>7. Cloud Layers</div><p><b>CAD/GIS Layer Manager:</b> Organizes complex survey sites with hundreds of objects into logical layers.</p></div>"
		"<div class='tool-item'><div class='tool-title'>8. Colorimetric Segmenter</div><p><b>Color Space Segmentation:</b> Clusters points based on RGB, HSV, or Lab color distributions.</p></div>"
		"<div class='tool-item'><div class='tool-title'>9. DSM to DTM</div><p><b>Bare-Earth Terrain Extractor:</b> Strips vegetation and buildings to generate DTM point clouds, grids, and contours.</p></div>"
		"<div class='tool-item'><div class='tool-title'>10. Layout Plan &amp; 11. MPlane &amp; 12. TreeIso</div><p><b>Layout Plan:</b> Slices buildings floor-by-floor with architectural DXF/PDF export.<br><b>MPlane:</b> Multiple plane segmentation and facade fitting.<br><b>TreeIso:</b> Individual tree canopy segmentation and height metric extraction.</p></div>"
	);
	tabWidget->addTab(createTabBrowser(tabWidget, tab6), QStringLiteral("6. Extensions"));

	// ---------------- Tab 7: 3D Views & Help ----------------
	QString tab7 = QStringLiteral(
		"<h1>7. 3D Views &amp; Help Menus</h1>"
		"<h2>3D Views Menu (menu3DViews)</h2>"
		"<table>"
		"<tr><th>Action</th><th>Shortcut</th><th>Purpose &amp; Operation</th></tr>"
		"<tr><td><b>New</b></td><td>Ctrl + F3</td><td>Spawns a new independent 3D viewport window.</td></tr>"
		"<tr><td><b>Zoom in</b></td><td>+</td><td>Magnifies camera view towards screen center.</td></tr>"
		"<tr><td><b>Zoom out</b></td><td>=</td><td>Expands camera view outwards.</td></tr>"
		"<tr><td><b>Close</b></td><td>Ctrl + F4</td><td>Closes the active 3D viewport.</td></tr>"
		"<tr><td><b>Close All</b></td><td>&ndash;</td><td>Closes all secondary 3D viewports.</td></tr>"
		"<tr><td><b>Tile</b></td><td>&ndash;</td><td>Arranges open 3D viewports in side-by-side tiled grid.</td></tr>"
		"<tr><td><b>Cascade</b></td><td>&ndash;</td><td>Arranges open 3D viewports in overlapping cascade.</td></tr>"
		"<tr><td><b>Next / Previous</b></td><td>&ndash;</td><td>Cycles focus through open 3D viewports.</td></tr>"
		"<tr><td><b>1 3D View 1</b></td><td>&ndash;</td><td>Selects and activates specific open 3D viewport.</td></tr>"
		"</table>"

		"<h2>Help Menu (menuHelp)</h2>"
		"<table>"
		"<tr><th>Action</th><th>Shortcut</th><th>Purpose &amp; Operation</th></tr>"
		"<tr><td><b>Manual ...</b></td><td>F1</td><td>Opens this interactive in-app user manual dialog.</td></tr>"
		"<tr><td><b>User Manual (PDF) ...</b></td><td>&ndash;</td><td>Opens the complete printable PDF manual in external PDF viewer.</td></tr>"
		"<tr><td><b>About ...</b></td><td>&ndash;</td><td>Displays Leica Cloud Mapper version, release build date, and licensing credits.</td></tr>"
		"<tr><td><b>Enable Qt Warnings</b></td><td>&ndash;</td><td>Toggles diagnostic Qt framework messages in the bottom console panel.</td></tr>"
		"</table>"
	);
	tabWidget->addTab(createTabBrowser(tabWidget, tab7), QStringLiteral("7. 3D Views & Help"));

	// ---------------- Tab 8: Ribbon Buttons ----------------
	QString tab8 = QStringLiteral(
		"<h1>8. Ribbon Buttons Reference (47 Buttons)</h1>"
		"<h2>Main Tools Ribbon (24 Buttons)</h2>"
		"<p><b>Open / Save / Save Project:</b> Imports data, exports selected clouds/meshes, or saves full workspace session (.bin).<br>"
		"<b>Point / List Picking &amp; Trace Polyline:</b> Measures XYZ coordinates, 3D distances, slopes; logs GCP tables; traces 3D CAD vectors (Ctrl+P).<br>"
		"<b>Clone / Merge / Delete:</b> Duplicates entities for safe backup; concatenates multiple clouds; clears memory.<br>"
		"<b>Align &amp; Fine Registration (ICP):</b> Manual tie-point coarse alignment followed by automated sub-millimeter ICP locking.<br>"
		"<b>Subsample &amp; Sample Points on Mesh:</b> Thins dense point clouds (Spatial/Random/Octree); generates points on mesh faces.<br>"
		"<b>Cloud/Cloud, Mesh &amp; Primitive Dist:</b> Computes 3D deviation heatmaps against clouds, CAD design meshes, or primitives.<br>"
		"<b>Label Connected Components:</b> Unsupervised spatial clustering isolating trees, cars, poles, and buildings.<br>"
		"<b>Primitive Factory:</b> Creates exact mathematical 3D boxes, spheres, cylinders, cones, and planes.<br>"
		"<b>Rasterize (and Contour Plot):</b> Generates 2.5D Digital Elevation Models and vector contour lines exported to DXF.<br>"
		"<b>SOR Filter:</b> Statistical Outlier Removal removing airborne dust, rain scatter, and laser noise.<br>"
		"<b>Segment (Scissors):</b> Interactive 2D screen polygon cutter for isolating structures or trimming boundaries.<br>"
		"<b>Translate / Rotate:</b> Interactive 3D manipulator gizmo for real-time spatial adjustments.<br>"
		"<b>Cross Section &amp; Extract Sections:</b> Interactive 3D clipping box and stationed corridor profile generator along polylines.</p>"

		"<h2>Scalar Field Ribbon (8 Buttons)</h2>"
		"<p><b>SF Manager</b> (channel control), <b>Show Histogram</b> (value frequency curve), <b>Compute Stat. Params</b> (Gauss/Weibull fit), <b>Filter By Value</b> (threshold extractor), <b>Delete SF</b>, <b>Add Constant SF</b>, <b>Arithmetic</b> (<code>+</code>, <code>-</code>, <code>*</code>, <code>/</code>), <b>Color Scales Manager</b>.</p>"

		"<h2>Viewing Ribbon (15 Buttons)</h2>"
		"<p><b>Display &amp; Camera Settings</b>, <b>Global Zoom</b>, <b>Lock Rotation Axis (L)</b>, <b>Pick (P) &amp; Auto-Pick (Shift+P) Rotation Center</b>, <b>Zoom &amp; Center (Z)</b>, <b>8 Orthogonal Views</b> (Top <code>8</code>, Front <code>5</code>, Left <code>4</code>, Right <code>6</code>, Back <code>0</code>, Bottom <code>2</code>, Iso 1 <code>7</code>, Iso 2 <code>9</code>), <b>Stereo 3D (F10)</b>.</p>"
	);
	tabWidget->addTab(createTabBrowser(tabWidget, tab8), QStringLiteral("8. Ribbon Buttons"));

	// ---------------- Tab 9: AI Assistant ----------------
	QString tab9 = QStringLiteral(
		"<h1>9. Embedded AI Assistant (Gemini)</h1>"
		"<p>Leica Cloud Mapper includes an integrated AI Assistant. You can speak to it in plain English or Bahasa Malaysia to execute complex workflows automatically without navigating menus.</p>"
		"<div class='tip'><b>How to use:</b> Open the AI Panel on the right, type your request, and press Enter. The AI directly commands Leica's algorithms.</div>"
		"<h2>Top Commands (English &amp; Bahasa Malaysia)</h2>"
		"<table>"
		"<tr><th>Goal</th><th>Example Phrase (English)</th><th>Frasa Bahasa Malaysia</th></tr>"
		"<tr><td><b>Bare Earth / DTM</b></td><td><code>dsm to dtm</code>, <code>bare earth model</code></td><td><code>buat dtm</code>, <code>dsm kepada dtm</code></td></tr>"
		"<tr><td><b>Forest DTM</b></td><td><code>dsm to dtm forest</code></td><td><code>buat dtm hutan</code></td></tr>"
		"<tr><td><b>Building Outlines</b></td><td><code>building outlines save as dxf</code></td><td><code>buat outline bangunan simpan dxf</code></td></tr>"
		"<tr><td><b>3D Wireframe</b></td><td><code>building outline on all sides</code></td><td><code>outline semua sisi bangunan</code></td></tr>"
		"<tr><td><b>Floor Plan</b></td><td><code>floor plan with doors and windows</code></td><td><code>buat pelan lantai simpan pdf</code></td></tr>"
		"<tr><td><b>Stockpile Volume</b></td><td><code>cut and fill volume</code></td><td><code>kira isipadu</code></td></tr>"
		"<tr><td><b>Road Cross Sections</b></td><td><code>cross sections every 20 m 30 m wide</code></td><td><code>keratan rentas setiap 20 m</code></td></tr>"
		"<tr><td><b>Mesh / 3D Model</b></td><td><code>make a 3d model</code></td><td><code>buat model 3d</code></td></tr>"
		"<tr><td><b>Clean Noise</b></td><td><code>clean the noise</code></td><td><code>bersihkan noise</code></td></tr>"
		"<tr><td><b>Filter Trees</b></td><td><code>filter all the trees</code></td><td><code>buang semua pokok</code>, <code>tapis pokok</code></td></tr>"
		"<tr><td><b>Subsample Cloud</b></td><td><code>subsample to 1 million points</code></td><td><code>kurangkan point kepada 10%</code></td></tr>"
		"<tr><td><b>Export File</b></td><td><code>save as las</code>, <code>export as ifc</code></td><td><code>simpan sebagai las</code>, <code>simpan sebagai dxf</code></td></tr>"
		"</table>"
		"<h2>Customizing AI Examples</h2>"
		"<p>Leica loads custom phrases live without recompiling from:</p>"
		"<pre>Documents\\Leica Cloud Mapper\\AI teaching.txt</pre>"
		"<p>Edit this file in Notepad, add new <code>phrase =&gt; {json}</code> rules, save, and Leica will recognise them immediately!</p>"
	);
	tabWidget->addTab(createTabBrowser(tabWidget, tab9), QStringLiteral("9. AI Assistant"));

	// ---------------- Tab 10: Formats & Shortcuts ----------------
	QString tab10 = QStringLiteral(
		"<h1>10. Formats, Export &amp; Shortcuts</h1>"
		"<h2>Supported Formats</h2>"
		"<ul>"
		"<li><b>Point Clouds:</b> LAS / LAZ, E57, PLY, XYZ, PTS, BIN.</li>"
		"<li><b>CAD &amp; GIS:</b> AutoCAD DXF, ESRI Shapefile (.shp), ESRI Geodatabase (.gdb), GeoJSON, KML / KMZ.</li>"
		"<li><b>BIM &amp; 3D Web:</b> IFC (Revit/ArchiCAD), OGC 3D Tiles (.3dtiles / .3tz), ESRI Scene Layer (.slpk), GLB / glTF, OBJ, STL.</li>"
		"</ul>"
		"<h2>Keyboard Shortcuts</h2>"
		"<table>"
		"<tr><th>Shortcut</th><th>Function</th></tr>"
		"<tr><td><code>F1</code></td><td>Open this User Manual &amp; Reference Guide</td></tr>"
		"<tr><td><code>V</code></td><td>Toggle visibility of selected entity on/off</td></tr>"
		"<tr><td><code>Delete</code></td><td>Delete selected entity from database tree</td></tr>"
		"<tr><td><code>Ctrl + O</code></td><td>Open file(s)</td></tr>"
		"<tr><td><code>Ctrl + S</code></td><td>Save selected entity to disk</td></tr>"
		"<tr><td><code>Ctrl + Shift + S</code></td><td>Save the whole project</td></tr>"
		"<tr><td><code>Z</code></td><td>Zoom and center on the selected entity</td></tr>"
		"<tr><td><code>8</code></td><td>Top view (Nadir)</td></tr>"
		"<tr><td><code>5</code></td><td>Front elevation view</td></tr>"
		"<tr><td><code>4</code> / <code>6</code></td><td>Left / right side elevation view</td></tr>"
		"<tr><td><code>0</code> / <code>2</code></td><td>Back view / bottom view</td></tr>"
		"<tr><td><code>7</code> / <code>9</code></td><td>Iso view 1 / iso view 2</td></tr>"
		"<tr><td><code>+</code> / <code>=</code></td><td>Zoom in / zoom out</td></tr>"
		"<tr><td><code>T</code></td><td>Segment (scissors)</td></tr>"
		"<tr><td><code>X</code></td><td>Cross section</td></tr>"
		"<tr><td><code>Ctrl + P</code></td><td>Trace polyline</td></tr>"
		"</table>"
		"<div class='note'><b>Technical Support:</b> For assistance with Leica Cloud Mapper and AI workflows, consult the official manual PDF or contact your Leica Positioning Solution partner.</div>"
	);
	tabWidget->addTab(createTabBrowser(tabWidget, tab10), QStringLiteral("10. Formats & Shortcuts"));
}
