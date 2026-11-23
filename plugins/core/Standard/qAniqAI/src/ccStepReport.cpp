//##########################################################################
//#  Leica Cloud Mapper AI - the "step report" style of the assistant panel   #
//##########################################################################

#include "ccStepReport.h"
#include "ccAiTheme.h"

#include <QApplication>
#include <QClipboard>
#include <QCoreApplication>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QImageReader>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLabel>
#include <QLocale>
#include <QPageSize>
#include <QPainter>
#include <QPainterPath>
#include <QPdfWriter>
#include <QPushButton>
#include <QRegularExpression>
#include <QScrollArea>
#include <QScrollBar>
#include <QStandardPaths>
#include <QTextStream>
#include <QTimer>
#include <QToolButton>
#include <QUrl>
#include <QVBoxLayout>

#include <algorithm>

namespace StepReport
{
	// ---- the look: the theme chosen in Settings > Style (Leica Dark, Leica's red on a dark panel, by default) ----
	static const AiTheme::Theme& T() { return AiTheme::Current(); }
#define kRed    T().accent
#define kCard   T().card
#define kLine   T().line
#define kText   T().text
#define kDim    T().dim
#define kAmber  T().warn
#define kBlue   T().info
#define kGreenC QColor( T().good )
#define kAmberC QColor( T().warn )
#define kBlueC  QColor( T().info )
#define kGreyC  QColor( T().dim )

	static bool inHarness()
	{
		return QCoreApplication::applicationName().contains( QStringLiteral( "harness" ), Qt::CaseInsensitive );
	}

	static QString documents()
	{
		return QStandardPaths::writableLocation( QStandardPaths::DocumentsLocation ) + QStringLiteral( "/Leica Cloud Mapper" );
	}

	//! "3 s", "1 min 52 s", "2 min" (a whole minute and more: no seconds past two minutes)
	static QString duration( qint64 ms )
	{
		const qint64 s = ( ms + 500 ) / 1000;
		if ( s < 60 ) return QStringLiteral( "%1 s" ).arg( s );
		if ( s < 120 ) return QStringLiteral( "1 min %1 s" ).arg( s - 60 );
		if ( s < 3600 ) return QStringLiteral( "%1 min" ).arg( ( s + 30 ) / 60 );
		return QStringLiteral( "%1 h %2 min" ).arg( s / 3600 ).arg( ( s % 3600 ) / 60 );
	}

	static QString points( qint64 n )
	{
		if ( n <= 0 ) return QString();
		if ( n >= 1000000 ) return QStringLiteral( "%1 million points" ).arg( QLocale( QLocale::English ).toString( n / 1.0e6, 'f', 1 ) );
		return QStringLiteral( "%1 points" ).arg( QLocale( QLocale::English ).toString( n ) );
	}

	//! The state's mark: a green tick, an amber "!", a blue ring, a grey dash
	static QPixmap mark( Step::State state, int s = 18 )
	{
		QPixmap pm( s * 2, s * 2 );
		pm.fill( Qt::transparent );
		QPainter p( &pm );
		p.setRenderHint( QPainter::Antialiasing );
		p.scale( 2.0, 2.0 );
		pm.setDevicePixelRatio( 2.0 );
		const QRectF r( 1, 1, s - 2, s - 2 );
		switch ( state )
		{
			case Step::Done:
			{
				p.setPen( Qt::NoPen ); p.setBrush( kGreenC ); p.drawEllipse( r );
				QPen pen( QColor( 30, 30, 33 ), s / 8.0, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin ); p.setPen( pen );
				p.drawPolyline( QPolygonF( { QPointF( 0.27 * s, 0.52 * s ), QPointF( 0.44 * s, 0.69 * s ), QPointF( 0.75 * s, 0.33 * s ) } ) );
				break;
			}
			case Step::Failed:
			case Step::Cancelled:
			{
				p.setPen( Qt::NoPen ); p.setBrush( state == Step::Failed ? kAmberC : kGreyC ); p.drawEllipse( r );
				p.setPen( QPen( QColor( 30, 30, 33 ), s / 7.0, Qt::SolidLine, Qt::RoundCap ) );
				p.drawLine( QPointF( s / 2.0, 0.26 * s ), QPointF( s / 2.0, 0.58 * s ) );
				p.drawPoint( QPointF( s / 2.0, 0.74 * s ) );
				break;
			}
			case Step::Running:
			case Step::Waiting:
			{
				p.setPen( QPen( kBlueC, s / 7.0 ) ); p.setBrush( Qt::NoBrush ); p.drawEllipse( r.adjusted( 1, 1, -1, -1 ) );
				p.setPen( QPen( Qt::white, s / 7.0, Qt::SolidLine, Qt::RoundCap ) ); p.drawArc( r.adjusted( 1, 1, -1, -1 ), 30 * 16, 110 * 16 );
				break;
			}
			default:
			{
				p.setPen( Qt::NoPen ); p.setBrush( kGreyC ); p.drawEllipse( r );
				p.setPen( QPen( QColor( 30, 30, 33 ), s / 7.0, Qt::SolidLine, Qt::RoundCap ) );
				p.drawLine( QPointF( 0.3 * s, s / 2.0 ), QPointF( 0.7 * s, s / 2.0 ) );
			}
		}
		return pm;
	}

	//! The "Key:   value" lines of a report (the reports line their numbers up that way)
	static QList<QPair<QString, QString>> tableOf( const QString& report, int most = 6 )
	{
		QList<QPair<QString, QString>> rows;
		static const QRegularExpression line( "^\\s{0,6}([A-Z][A-Za-z0-9 ()/.'-]{1,28}):\\s+(\\S.*)$" );
		const QStringList lines = report.split( '\n' );
		// (the numbers of the result, not where things went)
		static const QStringList notResults = { "In the tree", "In 3D", "Grid of this run", "Other heights", "Files", "Saved", "Next", "Note",
		                                        "Shown", "Other views", "Saved as" };
		for ( int i = 0; i < lines.size() && i < 40 && rows.size() < most; ++i )
		{
			const QRegularExpressionMatch m = line.match( lines[i] );
			if ( !m.hasMatch() || notResults.contains( m.captured( 1 ).trimmed() ) ) continue;
			QString value = m.captured( 2 ).trimmed();
			if ( value.size() > 90 ) value = value.left( 88 ) + QStringLiteral( "..." );
			rows << qMakePair( m.captured( 1 ).trimmed(), value );
		}
		return rows;
	}

	//! The files a report names (full paths that exist). A name can hold another file's extension ("kch.las - inside
	//! 2026.png"): from each drive letter, the longest path that ends at an extension and exists.
	static QStringList filesIn( const QString& report )
	{
		QStringList files;
		static const QRegularExpression start( "[A-Za-z]:[\\\\/]" );
		static const QRegularExpression ending( "\\.(?:png|jpe?g|tiff?|asc|dxf|shp|las|laz|csv|pdf|mp4|obj|ply|glb|e57|bin|geojson|pgw|jgw|txt|xyz|stl|gdb|gpkg|kml)"
		                                        "(?=[\\s,;)\"]|$)",
		                                        QRegularExpression::CaseInsensitiveOption );
		for ( const QString& text : report.split( '\n' ) )
		{
			QRegularExpressionMatchIterator it = start.globalMatch( text );
			while ( it.hasNext() )
			{
				const int from = static_cast<int>( it.next().capturedStart() );
				QList<int> ends;
				QRegularExpressionMatchIterator e = ending.globalMatch( text, from );
				while ( e.hasNext() ) ends.prepend( static_cast<int>( e.next().capturedEnd() ) );
				for ( int end : ends )
				{
					const QString p = QDir::toNativeSeparators( text.mid( from, end - from ).trimmed() );
					// (a file geodatabase is a folder: "x.gdb" was left off the card, the GLB and OBJ beside it listed)
					if ( QFileInfo( p ).isFile() || ( p.endsWith( QLatin1String( ".gdb" ), Qt::CaseInsensitive ) && QFileInfo( p ).isDir() ) )
					{
						if ( !files.contains( p ) ) files << p;
						break;
					}
				}
			}
		}
		return files;
	}

	static QString pictureOf( const Step& s )
	{
		for ( const QString& f : s.files )
		{
			const QString e = QFileInfo( f ).suffix().toLower();
			if ( e == "png" || e == "jpg" || e == "jpeg" ) return f;
		}
		return QString();
	}

	//! One line saying what a step did (its card closed)
	static QString summaryOf( const Step& s )
	{
		const QList<QPair<QString, QString>> rows = tableOf( s.report, 2 );
		if ( !rows.isEmpty() ) return rows.first().first + QStringLiteral( ": " ) + rows.first().second;
		QString text;
		for ( const QString& l : s.report.split( '\n' ) ) // the first line that says what was done
		{
			const QString t = l.trimmed();
			if ( t.isEmpty() || t.startsWith( QLatin1String( "In the tree" ) ) || t.startsWith( QLatin1String( "Set aside first" ) ) ) continue;
			text = t;
			break;
		}
		const int dot = text.indexOf( QRegularExpression( "[.;] " ) );
		if ( dot > 30 ) text = text.left( dot );
		if ( text.size() > 150 ) text = text.left( 148 ) + QStringLiteral( "..." );
		return text;
	}

	PromptCount promptsOn( const QDate& day )
	{
		PromptCount count;
		QFile file( documents() + QStringLiteral( "/AI prompts.csv" ) );
		if ( !file.open( QIODevice::ReadOnly | QIODevice::Text ) ) return count;
		const QString date = day.toString( "yyyy-MM-dd" );
		QTextStream in( &file );
		in.setEncoding( QStringConverter::Utf8 );
		while ( !in.atEnd() )
		{
			const QString line = in.readLine();
			if ( !line.startsWith( date ) ) continue;
			const QString where = line.section( ',', 2, 2 ).trimmed();
			if ( where == QLatin1String( "app" ) ) ++count.app;
			else if ( where == QLatin1String( "test" ) ) ++count.test;
			else if ( where == QLatin1String( "button" ) ) ++count.buttons;
			else ++count.autoTest;
		}
		return count;
	}

	QString View::titleFor( const QJsonObject& action, const QString& asked )
	{
		static const QHash<QString, QString> names = {
		    { "dsm_to_dtm", "DSM to DTM" }, { "building_outlines", "Building outlines" }, { "footprints", "Footprints" },
		    { "filter_trees", "Remove the trees" }, { "remove_trees", "Remove the trees" }, { "classify", "Classify" }, { "cut_area", "Cut out an area" }, { "snapshot", "Pictures of the view" },
		    { "clean_noise", "Clean the noise" }, { "ground_filter", "Ground filter (CSF)" }, { "ground_vegetation", "Ground and trees" },
		    { "ground_vegetation_view", "Ground and trees: the view" }, { "terrain", "Terrain map" }, { "rasterize", "Raster" },
		    { "volume", "Volume" }, { "slice", "Slice" }, { "subsample", "Subsample" }, { "filter_by_value", "Filter" },
		    { "set_class", "Set the class" }, { "see_inside", "See inside the building" }, { "fly_around", "Fly-around video" },
		    { "floor_plan", "Floor plan" }, { "split_levels", "Split into levels" }, { "building_2d_drawings", "2D drawings" }, { "compare", "Compare two scans" },
		    { "sections", "Sections" }, { "split_tiles", "Split into tiles" }, { "batch", "Batch" }, { "save", "Save" },
		    { "convert", "Convert files" }, { "display", "The view" }, { "make_model", "3D model" }, { "edit_dtm", "Touch up the DTM" },
		    { "open_raster", "Open a raster" }, { "footprint_lines", "Footprint lines" }, { "footprint_polygons", "Footprint polygons" },
		    { "footprint_3d", "3D buildings" }, { "polylines_to_polygons", "Polylines to polygons" }, { "color_by_height", "Colour by height" },
		    { "generate_picture", "Picture" }, { "building_from_photo", "3D building from a photo" }, { "open_file", "Open a file" }, { "picture_views", "4 views" },
#if LCM_WITH_TRIPO
		    { "tripo_switch", "Tripo on / off" },
#endif
		};
		const QString op = action.value( "operation" ).toString();
		QString title = names.value( op );
		if ( op == "see_inside" && action.contains( "level" ) ) title = QStringLiteral( "See inside level %1" ).arg( action.value( "level" ).toInt() );
		if ( op == "generate_picture" && !action.value( "subject" ).toString().trimmed().isEmpty() )
			title = QStringLiteral( "Picture: %1" ).arg( action.value( "subject" ).toString().trimmed().left( 50 ) );
		if ( op == "subsample" && action.contains( "count" ) )
			title = QStringLiteral( "Subsample to %1" ).arg( points( static_cast<qint64>( action.value( "count" ).toDouble() ) ) );
		if ( !title.isEmpty() ) return title;
		QString t = asked.trimmed();
		if ( t.isEmpty() ) t = op;
		t.replace( '_', ' ' );
		if ( !t.isEmpty() ) t[0] = t[0].toUpper();
		return t.left( 60 );
	}

	// ---------------------------------------------------------------- the widget
	View::View( QWidget* parent )
	    : QWidget( parent )
	    , m_day( QDate::currentDate() )
	{
		setObjectName( "StepReportView" );
		setAttribute( Qt::WA_StyledBackground, true ); // its own background, whatever the window's
		setContentsMargins( 8, 8, 8, 8 );
		QVBoxLayout* layout = new QVBoxLayout( this );
		layout->setContentsMargins( 0, 0, 0, 0 );
		layout->setSpacing( 6 );

		QHBoxLayout* head = new QHBoxLayout;
		QVBoxLayout* titles = new QVBoxLayout;
		QLabel* title = new QLabel( QStringLiteral( "Today's steps" ), this );
		title->setStyleSheet( "font-size: 12pt; font-weight: bold;" );
		titles->addWidget( title );
		m_sub = new QLabel( this );
		titles->addWidget( m_sub );
		head->addLayout( titles, 1 );
		QPushButton* report = new QPushButton( QStringLiteral( "Report (PDF)" ), this );
		report->setObjectName( "stepPrimary" );
		report->setToolTip( QStringLiteral( "Today's steps as a one-page PDF, with the day's prompt count (Documents\\Leica Cloud Mapper\\Reports)" ) );
		head->addWidget( report );
		layout->addLayout( head );
		connect( report, &QPushButton::clicked, this, [this]()
		{
			QTimer::singleShot( 0, this, [this]()
			{
				QString error;
				const QString path = exportPdf( error );
				if ( !path.isEmpty() ) emit reportMade( path );
			} );
		} );

		m_summary = new QLabel( this );
		m_summary->setTextFormat( Qt::RichText );
		layout->addWidget( m_summary );

		m_scroll = new QScrollArea( this );
		m_scroll->setWidgetResizable( true );
		m_scroll->setFrameShape( QFrame::NoFrame );
		m_scroll->setHorizontalScrollBarPolicy( Qt::ScrollBarAlwaysOff );
		m_cards = new QWidget( m_scroll );
		m_cards->setObjectName( "StepReportCards" );
		m_cards->setAttribute( Qt::WA_StyledBackground, true );
		m_scroll->viewport()->setObjectName( "StepReportViewport" ); // (by name: a plain rule would reach every label inside)
		m_list = new QVBoxLayout( m_cards );
		m_list->setContentsMargins( 0, 0, 4, 0 );
		m_list->setSpacing( 8 );
		m_scroll->setWidget( m_cards );
		layout->addWidget( m_scroll, 1 );

		load();
		applyTheme(); // (the colours, then the cards)
	}

	void View::applyTheme()
	{
		const AiTheme::Theme& t = T();
		const int r = t.radius, small = std::max( 2, t.radius - 2 );
		setStyleSheet( QStringLiteral( "#StepReportView { background: %5; }"
		                               "QLabel { color: %1; }"
		                               "QPushButton#stepButton { background: %6; color: %1; border: 1px solid %2; border-radius: %9px; padding: 4px 10px; }"
		                               "QPushButton#stepButton:hover { border-color: %3; }"
		                               "QPushButton#stepPrimary { background: %3; color: %7; border: 1px solid %3; border-radius: %9px; padding: 4px 12px; font-weight: bold; }"
		                               "QPushButton#stepPrimary:hover { background: %8; border-color: %8; }"
		                               "QPushButton#stepTitle { background: transparent; color: %1; border: none; font-weight: bold; text-align: left; padding: 0; }"
		                               "QToolButton#stepChevron { background: transparent; border: none; color: %4; }" )
		                   .arg( kText, kLine, kRed, kDim, t.panel, t.cardAlt, t.onAccent, t.accentHover ).arg( small ) );
		m_sub->setStyleSheet( QStringLiteral( "color: %1; font-size: 8pt;" ).arg( kDim ) );
		m_summary->setStyleSheet( QStringLiteral( "background: %1; border: 1px solid %2; border-radius: %3px; padding: 6px 10px;" ).arg( kCard, kLine ).arg( r ) );
		m_cards->setStyleSheet( QStringLiteral( "#StepReportCards { background: %1; }" ).arg( t.panel ) );
		m_scroll->setStyleSheet( QStringLiteral( "QScrollArea { background: %1; border: none; }" ).arg( t.panel ) );
		m_scroll->viewport()->setStyleSheet( QStringLiteral( "#StepReportViewport { background: %1; }" ).arg( t.panel ) );
		rebuild();
	}

	QString View::dayFile() const
	{
		return documents() + QStringLiteral( "/AI runs/steps %1%2.json" ).arg( m_day.toString( "yyyy-MM-dd" ), inHarness() ? QStringLiteral( " (test)" ) : QString() );
	}

	Step* View::current()
	{
		return m_steps.empty() ? nullptr : &m_steps.back();
	}

	void View::asked( const QString& text, const QString& scan, qint64 pts )
	{
		if ( QDate::currentDate() != m_day ) // a new day: a new list (yesterday's stays in its file)
		{
			m_day = QDate::currentDate();
			m_steps.clear();
		}
		++m_request;
		m_lastPictures.clear();
		m_lastAsked  = text;
		m_lastScan   = scan;
		m_lastPoints = pts;
	}

	void View::started( const QJsonObject& action, const QString& title, const QString& scan, qint64 pts )
	{
		if ( QDate::currentDate() != m_day ) { m_day = QDate::currentDate(); m_steps.clear(); }
		// a step waiting for Run is the one that runs now; the AI's words just before it (Gemini answers in words, then
		// with the job) go with it
		QString earlier;
		if ( !m_steps.empty() && m_steps.back().state == Step::Waiting ) { earlier = m_steps.back().note; m_steps.pop_back(); }
		if ( !m_steps.empty() && m_steps.back().state == Step::Answer && m_steps.back().request == m_request ) { earlier = m_steps.back().note; m_steps.pop_back(); }
		for ( Step& s : m_steps ) s.expanded = false;
		Step s;
		s.note       = earlier;
		s.request    = m_request;
		s.asked      = m_lastAsked;
		s.scan       = scan.isEmpty() ? m_lastScan : scan;
		s.scanPoints = pts > 0 ? pts : m_lastPoints;
		s.title      = title;
		s.operation  = action.value( "operation" ).toString();
		s.action     = action;
		s.started    = QDateTime::currentDateTime();
		s.state      = Step::Running;
		s.expanded   = true;
		m_steps.push_back( s );
		rebuild();
	}

	void View::stage( const QString& text )
	{
		Step* s = current();
		if ( !s || s->state != Step::Running ) return;
		const QString t = text.trimmed();
		// each stage once: with two progress windows open (a job's and the ground filter's inside it) the text read every
		// 300 ms went back and forth between them, the list grew by thousands and every redraw of the panel took longer -
		// up to a second each, on a job held up by them (separate ground and trees on a steep scan: over 25 minutes)
		if ( t.isEmpty() || s->stages.contains( t ) ) return;
		// at most 60 lines: then the last one says what the job is doing now (it stopped there, and a long tiled model showed
		// an early tile as current for the rest of the job)
		if ( s->stages.size() >= 60 ) s->stages.last() = t;
		else                          s->stages << t;
		// only the running card changes: rebuilding every card of the day for each stage took 0.3 s a stage after 240 steps
		// (kch_cbd_1's 175 levels, divided by floor: 96 s, of which 55 s redrawing the panel)
		if ( !m_lastCard )
		{
			rebuild();
			return;
		}
		QWidget* c = card( static_cast<int>( m_steps.size() ) - 1 );
		c->setParent( m_cards );
		QLayoutItem* old = m_list->replaceWidget( m_lastCard, c );
		if ( !old )
		{
			delete c;
			rebuild();
			return;
		}
		delete old;
		m_lastCard->hide();
		m_lastCard->deleteLater();
		m_lastCard = c;
		QTimer::singleShot( 0, this, [this, c]() { m_scroll->ensureWidgetVisible( c, 0, 40 ); } );
	}

	void View::finished( const QString& report, const QList<unsigned>& results, const QString& undoLabel )
	{
		Step* s = current();
		if ( !s || s->state != Step::Running ) return;
		s->state     = Step::Done;
		s->ms        = s->started.msecsTo( QDateTime::currentDateTime() );
		s->report    = report;
		s->files     = filesIn( report );
		s->results   = results;
		s->undoLabel = undoLabel;
		rebuild();
		save();
	}

	void View::failed( const QString& error, bool cancelled )
	{
		Step* s = current();
		if ( !s || s->state != Step::Running ) return;
		s->state = cancelled ? Step::Cancelled : Step::Failed;
		s->ms    = s->started.msecsTo( QDateTime::currentDateTime() );
		s->error = error;
		rebuild();
		save();
	}

	void View::waiting( const QJsonObject& action, const QString& title, const QString& description, const QString& scan, qint64 pts )
	{
		QString earlier;
		if ( !m_steps.empty() && m_steps.back().state == Step::Answer && m_steps.back().request == m_request ) { earlier = m_steps.back().note; m_steps.pop_back(); }
		for ( Step& s : m_steps ) s.expanded = false;
		Step s;
		s.note       = earlier;
		s.request    = m_request;
		s.asked      = m_lastAsked;
		s.scan       = scan.isEmpty() ? m_lastScan : scan;
		s.scanPoints = pts > 0 ? pts : m_lastPoints;
		s.title      = title;
		s.operation  = action.value( "operation" ).toString();
		s.action     = action;
		s.started    = QDateTime::currentDateTime();
		s.state      = Step::Waiting;
		s.report     = description;
		s.expanded   = true;
		m_steps.push_back( s );
		rebuild();
	}

	//! The AI's words without their markdown marks (**bold**, *italic*, `code`): the cards and the report show plain text,
	//! and showed the stars
	static QString withoutMarks( QString text )
	{
		text.replace( QStringLiteral( "**" ), QString() ).replace( QStringLiteral( "__" ), QString() ).replace( QChar( '`' ), QString() );
		static const QRegularExpression italic( "(^|[\\s(])\\*([^*\\n]+)\\*(?=[\\s).,;:!?]|$)" );
		text.replace( italic, QStringLiteral( "\\1\\2" ) );
		return text.trimmed();
	}

	void View::assistant( const QString& rawText )
	{
		const QString text = withoutMarks( rawText );
		// the AI's words go with the step this request made; a request with no step is an answer of its own
		for ( auto it = m_steps.rbegin(); it != m_steps.rend(); ++it )
		{
			if ( it->request != m_request ) break;
			if ( it->state == Step::Running ) return;
			it->note = it->note.isEmpty() ? text.trimmed() : it->note + QStringLiteral( "\n\n" ) + text.trimmed();
			rebuild();
			save();
			return;
		}
		for ( Step& s : m_steps ) s.expanded = false;
		Step s;
		s.request    = m_request;
		s.asked      = m_lastAsked;
		s.scan       = m_lastScan;
		s.scanPoints = m_lastPoints;
		s.title      = m_lastAsked.isEmpty() ? QStringLiteral( "Answer" ) : QStringLiteral( "Answer" );
		s.started    = QDateTime::currentDateTime();
		s.state      = Step::Answer;
		s.files      = m_lastPictures; // (the pictures it is about)
		s.note       = text.trimmed();
		s.expanded   = true;
		m_steps.push_back( s );
		rebuild();
		save();
	}

	void View::undone( const QString& label )
	{
		for ( auto it = m_steps.rbegin(); it != m_steps.rend(); ++it )
		{
			if ( it->state == Step::Done && it->undoLabel == label ) { it->state = Step::Undone; break; }
		}
		rebuild();
		save();
	}

	void View::redone( const QString& label )
	{
		for ( auto it = m_steps.rbegin(); it != m_steps.rend(); ++it )
		{
			if ( it->state == Step::Undone && it->undoLabel == label ) { it->state = Step::Done; break; }
		}
		rebuild();
		save();
	}

	void View::setUndoTop( const QString& label )
	{
		if ( label == m_undoTop ) return;
		m_undoTop = label;
		rebuild();
	}

	//! A picture made small to fit 'size'. A drawing - black lines and points on white, as the see-inside picture - would
	//! fade to white when shrunk (one black pixel in a 10 x 10 patch is 99 % white): there, each pixel is the darkest of
	//! its patch, so the walls stay.
	static QImage smallPicture( const QString& path, const QSize& size )
	{
		// a look at a small copy first: mostly white and grey only is a drawing
		QImageReader probe( path );
		const QSize full = probe.size();
		if ( full.isValid() ) probe.setScaledSize( full.scaled( QSize( 200, 200 ), Qt::KeepAspectRatio ).boundedTo( full ) );
		const QImage preview = probe.read();
		if ( preview.isNull() ) return preview;
		const QImage look = preview.convertToFormat( QImage::Format_Grayscale8 );
		double sum = 0.0;
		int    n   = 0;
		for ( int y = 0; y < look.height(); ++y )
			for ( int x = 0; x < look.width(); ++x ) { sum += look.constScanLine( y )[x]; ++n; }
		const bool drawing = n > 0 && sum / n > 200.0 && preview.allGray();
		if ( !drawing )
		{
			QImageReader reader( path );
			if ( full.isValid() ) reader.setScaledSize( full.scaled( size, Qt::KeepAspectRatio ).boundedTo( full ) );
			return reader.read();
		}
		// a drawing: read whole (a shrunk read already averages the points away), each pixel the darkest of its patch
		const QImage grey = QImageReader( path ).read().convertToFormat( QImage::Format_Grayscale8 );
		if ( grey.isNull() ) return grey;
		const QSize fit = grey.size().scaled( size, Qt::KeepAspectRatio );
		const int   k   = std::max( 1, ( grey.width() + fit.width() - 1 ) / std::max( 1, fit.width() ) );
		const int ow = std::max( 1, grey.width() / k ), oh = std::max( 1, grey.height() / k );
		QImage out( ow, oh, QImage::Format_Grayscale8 );
		for ( int y = 0; y < oh; ++y )
		{
			uchar* o = out.scanLine( y );
			for ( int x = 0; x < ow; ++x )
			{
				uchar darkest = 255;
				for ( int dy = 0; dy < k && y * k + dy < grey.height(); ++dy )
				{
					const uchar* in = grey.constScanLine( y * k + dy );
					for ( int dx = 0; dx < k && x * k + dx < grey.width(); ++dx ) darkest = std::min( darkest, in[x * k + dx] );
				}
				o[x] = darkest < 250 ? static_cast<uchar>( darkest * 0.6 ) : 255; // (darker, its shade kept)
			}
		}
		return out;
	}

	QPixmap View::thumbnail( const QString& path, int w, int h )
	{
		const QString key = QStringLiteral( "%1|%2x%3" ).arg( path ).arg( w ).arg( h );
		if ( m_thumbs.contains( key ) ) return m_thumbs.value( key );
		const QImage image = smallPicture( path, QSize( w * 2, h * 2 ) ); // (twice: sharp on a high-resolution screen)
		QPixmap pm;
		if ( !image.isNull() )
		{
			pm = QPixmap::fromImage( image );
			pm.setDevicePixelRatio( 2.0 );
		}
		m_thumbs.insert( key, pm );
		return pm;
	}

	// ---- the cards ----
	static QLabel* label( const QString& text, QWidget* parent, const QString& colour = QString(), bool wrap = true, int pt = 0, bool bold = false )
	{
		QLabel* l = new QLabel( text, parent );
		l->setWordWrap( wrap );
		l->setTextInteractionFlags( Qt::TextSelectableByMouse );
		QString css;
		if ( !colour.isEmpty() ) css += QStringLiteral( "color: %1;" ).arg( colour );
		if ( pt ) css += QStringLiteral( "font-size: %1pt;" ).arg( pt );
		if ( bold ) css += QStringLiteral( "font-weight: bold;" );
		if ( !css.isEmpty() ) l->setStyleSheet( css );
		return l;
	}

	static QPushButton* button( const QString& text, QWidget* parent, bool primary = false )
	{
		QPushButton* b = new QPushButton( text, parent );
		b->setObjectName( primary ? "stepPrimary" : "stepButton" );
		b->setCursor( Qt::PointingHandCursor );
		return b;
	}

	//! A row of the opened card: a grey heading on the left, what goes with it on the right
	static void row( QGridLayout* grid, int& r, const QString& heading, QWidget* what )
	{
		QLabel* h = label( heading, what->parentWidget(), kDim, false, 8, true );
		h->setAlignment( Qt::AlignTop | Qt::AlignLeft );
		h->setMinimumWidth( 74 );
		grid->addWidget( h, r, 0 );
		grid->addWidget( what, r, 1 );
		++r;
	}

	//! A number as people write it: 10, 0.5, 12.25 (no trailing zeros)
	static QString number( double v )
	{
		return QLocale( QLocale::English ).toString( v, 'g', 10 );
	}

	//! A length in metres: "10 cm" under a metre, "1.5 m" above
	static QString metres( double v )
	{
		return ( v > 0.0 && v < 1.0 ) ? QStringLiteral( "%1 cm" ).arg( number( v * 100.0 ) ) : QStringLiteral( "%1 m" ).arg( number( v ) );
	}

	//! The settings of a step in plain words - the ones a surveyor would recognise, with their units ("Smallest building
	//! 10 m2", "Coordinate system EPSG 3375"); the program's own names never show (the others are kept quietly: "and
	//! other settings")
	static QString settingsText( const QJsonObject& action )
	{
		const QString op = action.value( "operation" ).toString();
		const QChar   sq( 0x00B2 );
		QStringList lines;
		bool others = false;
		auto add = [&]( const QString& name, const QString& value )
		{
			if ( !value.isEmpty() ) lines << QStringLiteral( "<span style='color:%1'>%2</span>&nbsp;&nbsp;%3" ).arg( kDim, name.toHtmlEscaped(), value.toHtmlEscaped() );
		};
		auto yesNo = []( const QJsonValue& v ) { return v.toBool() ? QStringLiteral( "yes" ) : QStringLiteral( "no" ); };
		auto list = []( const QJsonValue& v )
		{
			QStringList parts;
			if ( v.isArray() )
				for ( const QJsonValue& e : v.toArray() ) parts << ( e.isDouble() ? number( e.toDouble() ) : e.toString().toUpper() );
			else
				parts << ( v.isDouble() ? number( v.toDouble() ) : v.toString().toUpper() );
			return parts.join( ", " );
		};
		for ( auto it = action.begin(); it != action.end(); ++it )
		{
			const QString    key = it.key();
			const QJsonValue v   = it.value();
			const QString    s   = v.toString().toLower();
			if ( key == "operation" || key.startsWith( '_' ) || key == "of_points" || key == "no_amount" || key == "relative" ) continue;
			if      ( key == "save_as" || key == "format" ) add( QStringLiteral( "Save as" ), s == "auto" ? QStringLiteral( "the format that suits it" ) : list( v ) );
			else if ( key == "epsg" )                    add( QStringLiteral( "Coordinate system" ), QStringLiteral( "EPSG %1" ).arg( v.toInt() ) );
			else if ( key == "target" && s == "all" )    add( QStringLiteral( "What" ), QStringLiteral( "everything that is open" ) );
			else if ( key == "percent" )                 add( QStringLiteral( "Keep" ), QStringLiteral( "%1% of the points" ).arg( number( v.toDouble() ) ) );
			else if ( key == "count" && op == "subsample" ) add( QStringLiteral( "Keep" ), QStringLiteral( "%1 points" ).arg( QLocale( QLocale::English ).toString( v.toDouble(), 'f', 0 ) ) );
			else if ( key == "spacing" )                 add( QStringLiteral( "One point every" ), metres( v.toDouble() ) );
			else if ( key == "min_area" )                add( op == "building_outlines" || op == "footprints" ? QStringLiteral( "Smallest building" ) : QStringLiteral( "Smallest area" ),
			                                                  QStringLiteral( "%1 m%2" ).arg( number( v.toDouble() ) ).arg( sq ) );
			else if ( key == "min_height" )              add( QStringLiteral( "Lowest height" ), metres( v.toDouble() ) );
			else if ( key == "max_roughness" )           add( QStringLiteral( "Uneven roofs" ), v.toDouble() > 0.35 ? QStringLiteral( "allowed" ) : QStringLiteral( "as usual" ) );
			else if ( key == "mode" && ( op == "building_outlines" || op == "footprints" ) )
				add( QStringLiteral( "What" ), s == "buildings" ? QStringLiteral( "buildings only (trees and cars left out)" ) : QStringLiteral( "everything that stands above the ground" ) );
			else if ( key == "mode" && op == "filter_trees" ) add( QStringLiteral( "Trees" ), s == "keep" ? QStringLiteral( "keep only the trees" ) : QStringLiteral( "take them out" ) );
			else if ( key == "mode" && op == "clean_noise" )  add( QStringLiteral( "Noise" ), s == "classify" ? QStringLiteral( "marked as class 7 (kept)" ) : QStringLiteral( "removed" ) );
			else if ( key == "mode" && op == "filter_by_value" ) add( QStringLiteral( "Those points" ), s == "remove" ? QStringLiteral( "removed" ) : QStringLiteral( "kept, the rest removed" ) );
			else if ( key == "all_sides" )               add( QStringLiteral( "All sides" ), yesNo( v ) );
			else if ( key == "windows" )                 add( QStringLiteral( "Windows and doors" ), yesNo( v ) );
			else if ( key == "floors" )                  add( QStringLiteral( "Floors" ), yesNo( v ) );
			else if ( key == "columns" )                 add( QStringLiteral( "Columns and poles" ), yesNo( v ) );
			else if ( key == "edges" )                   add( QStringLiteral( "Lines" ), s == "grid" ? QStringLiteral( "grid steps" ) : s );
			else if ( key == "levels" )                  add( QStringLiteral( "Levels" ), v.isDouble() ? QStringLiteral( "level %1" ).arg( v.toInt() ) : ( s == "top" ? QStringLiteral( "the top one" ) : QStringLiteral( "all" ) ) );
			else if ( key == "cut_height" )              add( QStringLiteral( "Walls cut at" ), metres( v.toDouble() ) + QStringLiteral( " above the floor" ) );
			else if ( key == "floor_z" )                 add( QStringLiteral( "Floor at" ), metres( v.toDouble() ) );
			else if ( key == "storey" )                  add( QStringLiteral( "Storey height" ), metres( v.toDouble() ) );
			else if ( key == "per_building" && !v.toBool() ) add( QStringLiteral( "Split" ), QStringLiteral( "the whole scan as one building" ) );
			else if ( key == "buildings" || key == "building" ) add( QStringLiteral( "Building" ), list( v ) );
			else if ( key == "show_points" )             add( QStringLiteral( "Points in colour" ), yesNo( v ) );
			else if ( key == "cell_size" )               add( QStringLiteral( "Cell size" ), metres( v.toDouble() ) );
			else if ( key == "cell_sizes" )              add( QStringLiteral( "Cell sizes" ), list( v ) + QStringLiteral( " m" ) );
			else if ( key == "contour_interval" )        add( QStringLiteral( "Contours every" ), metres( v.toDouble() ) );
			else if ( key == "source" )                  add( QStringLiteral( "Ground found by" ), s == "csf" ? QStringLiteral( "its shape (CSF)" ) : s == "class" ? QStringLiteral( "the file's ground class" ) : QStringLiteral( "the best way for the scan" ) );
			else if ( key == "rigidness" )               add( QStringLiteral( "Ground type" ), v.toInt() == 1 ? QStringLiteral( "steep or hilly" ) : v.toInt() == 3 ? QStringLiteral( "flat" ) : QStringLiteral( "some relief" ) );
			else if ( key == "cloth_resolution" )        add( QStringLiteral( "Ground detail" ), metres( v.toDouble() ) );
			else if ( key == "scene" || key == "terrain" ) add( QStringLiteral( "Terrain" ), QString( s ).replace( '_', ' ' ) );
			else if ( key == "axis" )                    add( QStringLiteral( "Colours along" ), s == "z" ? QStringLiteral( "the height" ) : s.toUpper() );
			else if ( key == "view" )                    add( QStringLiteral( "View" ), s.startsWith( "iso" ) ? QStringLiteral( "3D" ) : s );
			else if ( key == "zoom" )                    add( QStringLiteral( "Zoom" ), s == "fit" ? QStringLiteral( "everything in view" ) : s );
			else if ( key == "point_size" )              add( QStringLiteral( "Point size" ), number( v.toDouble() ) );
			else if ( key == "background" )              add( QStringLiteral( "Background" ), s );
			else if ( key == "height" && op == "slice" ) add( QStringLiteral( "Slice at" ), metres( v.toDouble() ) );
			else if ( key == "thickness" )               add( QStringLiteral( "Thickness" ), metres( v.toDouble() ) );
			else if ( key == "values" && action.value( "field" ).toString( "Classification" ).compare( "Classification", Qt::CaseInsensitive ) == 0 )
				add( QStringLiteral( "Classes" ), list( v ) );
			else if ( key == "field" && s == "classification" ) continue;
			else if ( key == "min" )                     add( QStringLiteral( "From" ), number( v.toDouble() ) );
			else if ( key == "max" )                     add( QStringLiteral( "To" ), number( v.toDouble() ) );
			else if ( key == "from" && op == "set_class" ) add( QStringLiteral( "Classes changed" ), list( v ) );
			else if ( key == "to" && op == "set_class" )   add( QStringLiteral( "To class" ), list( v ) );
			else if ( key == "duration" || key == "seconds" ) add( QStringLiteral( "Length" ), QStringLiteral( "%1 s" ).arg( number( v.toDouble() ) ) );
			else others = true;
		}
		if ( lines.isEmpty() ) return QStringLiteral( "<span style='color:%1'>the usual settings</span>" ).arg( kDim );
		if ( others ) lines << QStringLiteral( "<span style='color:%1'>and other settings</span>" ).arg( kDim );
		return lines.join( "<br>" );
	}

	QWidget* View::runningBody( const Step& s )
	{
		QWidget* body = new QWidget;
		QVBoxLayout* v = new QVBoxLayout( body );
		v->setContentsMargins( 34, 2, 4, 2 );
		v->setSpacing( 4 );
		if ( s.stages.isEmpty() ) v->addWidget( label( QStringLiteral( "Starting..." ), body, kDim ) );
		for ( int i = 0; i < s.stages.size(); ++i )
		{
			const bool now = i == s.stages.size() - 1;
			QHBoxLayout* h = new QHBoxLayout;
			QLabel* icon = new QLabel( body );
			icon->setPixmap( mark( now ? Step::Running : Step::Done, 14 ) );
			icon->setFixedWidth( 18 );
			h->addWidget( icon );
			h->addWidget( label( s.stages[i], body, now ? kText : kDim, true, 0, now ), 1 );
			v->addLayout( h );
		}
		v->addWidget( label( QStringLiteral( "Working for %1 - the progress window has Cancel." ).arg( duration( s.started.msecsTo( QDateTime::currentDateTime() ) ) ),
		                     body, kDim, true, 8 ) );
		return body;
	}

	QWidget* View::failedBody( const Step& s )
	{
		QWidget* body = new QWidget;
		QVBoxLayout* v = new QVBoxLayout( body );
		v->setContentsMargins( 34, 2, 4, 2 );
		v->setSpacing( 6 );
		v->addWidget( label( s.state == Step::Cancelled ? QStringLiteral( "Cancelled" ) : QStringLiteral( "Not done" ), body, s.state == Step::Cancelled ? kDim : kAmber, false, 0, true ) );
		v->addWidget( label( s.error, body, kText ) );
		v->addWidget( label( QStringLiteral( "Nothing was changed - no undo needed." ), body, kDim, true, 8 ) );
		if ( !s.note.isEmpty() )
		{
			QLabel* note = label( s.note, body, kText );
			note->setTextFormat( Qt::MarkdownText );
			v->addWidget( note );
		}
		// what to try instead
		struct Idea { const char* title; const char* why; const char* request; };
		QList<Idea> ideas;
		const QString op = s.operation;
		if ( op.startsWith( "floor" ) || op == "split_levels" )
			ideas = { { "See inside the building", "the walls from above, as a picture - works from the air too", "see inside the building" },
			          { "Building outlines", "the outline of each building, with its floors estimated", "get the building outlines" } };
		else if ( op == "dsm_to_dtm" )
			ideas = { { "DTM with 2 m cells", "a coarser grid fits more of a big area", "make a dtm 2 m" },
			          { "Subsample first", "a lighter cloud, then the DTM", "subsample to 10 million points" } };
		else if ( op == "see_inside" )
			ideas = { { "Subsample first", "a lighter cloud, then see inside", "subsample to 10 million points" } };
		if ( !ideas.isEmpty() ) v->addWidget( label( QStringLiteral( "Instead, the AI suggests:" ), body, kDim, false, 8, true ) );
		for ( const Idea& idea : ideas )
		{
			QFrame* f = new QFrame( body );
			f->setStyleSheet( QStringLiteral( "QFrame { background: %2; border: 1px solid %1; border-radius: %3px; }" ).arg( kLine, T().cardAlt ).arg( std::max( 2, T().radius - 1 ) ) );
			QHBoxLayout* h = new QHBoxLayout( f );
			h->setContentsMargins( 10, 4, 6, 4 );
			QVBoxLayout* t = new QVBoxLayout;
			QLabel* a = label( QString::fromLatin1( idea.title ), f, kText, false, 0, true );
			QLabel* b = label( QString::fromLatin1( idea.why ), f, kDim, true, 8 );
			a->setStyleSheet( a->styleSheet() + "border: none; background: transparent;" );
			b->setStyleSheet( b->styleSheet() + "border: none; background: transparent;" );
			t->addWidget( a );
			t->addWidget( b );
			h->addLayout( t, 1 );
			QPushButton* run = button( QStringLiteral( "Run" ), f, true );
			const QString request = QString::fromLatin1( idea.request );
			connect( run, &QPushButton::clicked, this, [this, request]() { QTimer::singleShot( 0, this, [this, request]() { emit runRequested( request ); } ); } );
			h->addWidget( run );
			v->addWidget( f );
		}
		if ( !s.asked.isEmpty() )
		{
			QPushButton* again = button( QStringLiteral( "Try again" ), body );
			const QString request = s.asked;
			connect( again, &QPushButton::clicked, this, [this, request]() { QTimer::singleShot( 0, this, [this, request]() { emit runRequested( request ); } ); } );
			QHBoxLayout* h = new QHBoxLayout;
			h->addWidget( again );
			h->addStretch( 1 );
			v->addLayout( h );
		}
		return body;
	}

	QWidget* View::doneBody( const Step& s, bool full )
	{
		QWidget* body = new QWidget;
		QVBoxLayout* outer = new QVBoxLayout( body );
		outer->setContentsMargins( 34, 2, 4, 2 );
		outer->setSpacing( 6 );
		const QString picture = pictureOf( s );
		if ( !full )
		{
			QHBoxLayout* h = new QHBoxLayout;
			if ( !picture.isEmpty() )
			{
				QLabel* pic = new QLabel( body );
				pic->setPixmap( thumbnail( picture, 72, 44 ) );
				pic->setStyleSheet( QStringLiteral( "border: 1px solid %1;" ).arg( kLine ) );
				h->addWidget( pic );
			}
			h->addWidget( label( s.state == Step::Answer ? s.note.section( '\n', 0, 0 ).left( 150 ) : summaryOf( s ), body, kDim ), 1 );
			outer->addLayout( h );
			return body;
		}
		QGridLayout* grid = new QGridLayout;
		grid->setHorizontalSpacing( 10 );
		grid->setVerticalSpacing( 7 );
		grid->setColumnStretch( 1, 1 );
		int r = 0;
		if ( !s.asked.isEmpty() ) row( grid, r, QStringLiteral( "You asked" ), label( QStringLiteral( "\"%1\"" ).arg( s.asked ), body, kText ) );
		if ( s.state == Step::Answer && !picture.isEmpty() )
		{
			// the picture the user sent with the question
			QLabel* pic = new QLabel( body );
			pic->setPixmap( thumbnail( picture, 200, 130 ) );
			pic->setStyleSheet( QStringLiteral( "border: 1px solid %1;" ).arg( kLine ) );
			pic->setToolTip( QFileInfo( picture ).fileName() );
			row( grid, r, QStringLiteral( "Picture" ), pic );
		}
		if ( s.state != Step::Answer )
		{
			QLabel* settings = label( settingsText( s.action ), body );
			settings->setTextFormat( Qt::RichText );
			row( grid, r, QStringLiteral( "Settings" ), settings );
		}
		if ( s.state == Step::Waiting )
		{
			row( grid, r, QStringLiteral( "About to" ), label( s.report, body, kText ) );
		}
		else if ( s.state != Step::Answer )
		{
			// the result: the picture, the numbers
			QWidget* result = new QWidget( body );
			// (a picture the AI made is the result itself: larger, above its line - beside it the card would be wider than the panel)
			const bool made = s.operation == "generate_picture" || s.operation == "picture_views";
			QBoxLayout* h = made ? static_cast<QBoxLayout*>( new QVBoxLayout( result ) ) : static_cast<QBoxLayout*>( new QHBoxLayout( result ) );
			h->setContentsMargins( 0, 0, 0, 0 );
			h->setSpacing( 10 );
			if ( !picture.isEmpty() )
			{
				QLabel* pic = new QLabel( result );
				pic->setPixmap( made ? thumbnail( picture, 260, 200 ) : thumbnail( picture, 150, 100 ) );
				pic->setStyleSheet( QStringLiteral( "border: 1px solid %1; background: white;" ).arg( kLine ) );
				pic->setAlignment( Qt::AlignTop );
				h->addWidget( pic, 0, made ? Qt::AlignLeft : Qt::AlignTop );
			}
			const QList<QPair<QString, QString>> rows = tableOf( s.report );
			if ( !rows.isEmpty() )
			{
				QString html = QStringLiteral( "<table cellspacing='0' cellpadding='3'>" );
				for ( int i = 0; i < rows.size(); ++i )
					html += QStringLiteral( "<tr style='background:%1'><td style='color:%2'>%3</td><td style='font-family:Consolas'>%4</td></tr>" )
					            .arg( i % 2 ? QStringLiteral( "transparent" ) : T().cardAlt, kDim, rows[i].first.toHtmlEscaped(), rows[i].second.toHtmlEscaped() );
				QLabel* table = label( html + "</table>", result );
				table->setTextFormat( Qt::RichText );
				h->addWidget( table, 1 );
			}
			else
			{
				h->addWidget( label( summaryOf( s ), result, kText ), 1 );
			}
			row( grid, r, s.state == Step::Undone ? QStringLiteral( "Result (undone)" ) : QStringLiteral( "Result" ), result );
			if ( !s.files.isEmpty() )
			{
				QStringList links;
				for ( const QString& f : s.files )
				{
					const QFileInfo fi( f );
					qint64 bytes = fi.size();
					if ( fi.isDir() ) // a file geodatabase: the files inside it
					{
						bytes = 0;
						for ( const QFileInfo& inside : QDir( f ).entryInfoList( QDir::Files ) ) bytes += inside.size();
					}
					const double mb = bytes / 1048576.0;
					links << QStringLiteral( "<a style='color:" ) + T().link + QStringLiteral( "' href='%1'>%2</a> <span style='color:%3'>%4</span>" )
					             .arg( QUrl::fromLocalFile( f ).toString(), fi.fileName().toHtmlEscaped(), kDim,
					                   mb >= 0.1 ? QStringLiteral( "%1 MB" ).arg( mb, 0, 'f', 1 ) : QStringLiteral( "%1 KB" ).arg( std::max<qint64>( 1, bytes / 1024 ) ) );
				}
				QLabel* files = label( links.join( "<br>" ), body );
				files->setTextFormat( Qt::RichText );
				files->setTextInteractionFlags( Qt::TextBrowserInteraction );
				files->setOpenExternalLinks( true );
				row( grid, r, QStringLiteral( "Files" ), files );
			}
		}
		if ( !s.note.isEmpty() )
		{
			QLabel* note = label( s.note, body, kText );
			note->setTextFormat( Qt::MarkdownText );
			row( grid, r, s.state == Step::Answer ? QStringLiteral( "AI" ) : QStringLiteral( "AI note" ), note );
		}
		outer->addLayout( grid );

		// the buttons
		QHBoxLayout* buttons = new QHBoxLayout;
		buttons->setSpacing( 6 );
		const int index = static_cast<int>( &s - m_steps.data() );
		if ( s.state == Step::Waiting )
		{
			QPushButton* run = button( QStringLiteral( "Run" ), body, true );
			connect( run, &QPushButton::clicked, this, [this]() { QTimer::singleShot( 0, this, [this]() { emit runWaitingRequested(); } ); } );
			buttons->addWidget( run );
		}
		if ( s.state == Step::Done && !s.results.isEmpty() )
		{
			QPushButton* show = button( QStringLiteral( "Show in 3D" ), body );
			const QList<unsigned> ids = s.results;
			connect( show, &QPushButton::clicked, this, [this, ids]() { QTimer::singleShot( 0, this, [this, ids]() { emit showRequested( ids ); } ); } );
			buttons->addWidget( show );
		}
		if ( s.state == Step::Done && !s.undoLabel.isEmpty() && s.undoLabel == m_undoTop && index == static_cast<int>( m_steps.size() ) - 1 )
		{
			QPushButton* undo = button( QStringLiteral( "Undo" ), body );
			connect( undo, &QPushButton::clicked, this, [this]() { QTimer::singleShot( 0, this, [this]() { emit undoRequested(); } ); } );
			buttons->addWidget( undo );
		}
		if ( !s.report.isEmpty() || !s.note.isEmpty() )
		{
			QPushButton* copy = button( QStringLiteral( "Copy text" ), body );
			const QString text = QStringLiteral( "%1\n%2%3" ).arg( s.title, s.report, s.note.isEmpty() ? QString() : QStringLiteral( "\n\n" ) + s.note );
			connect( copy, &QPushButton::clicked, this, [text]() { QApplication::clipboard()->setText( text ); } );
			buttons->addWidget( copy );
		}
		buttons->addStretch( 1 );
		outer->addLayout( buttons );
		// the full report, as written (the table above has its numbers)
		if ( s.state != Step::Answer && s.state != Step::Waiting && s.report.count( '\n' ) >= 1 )
		{
			QLabel* fullText = label( s.report, body, kDim, true, 8 );
			fullText->setStyleSheet( fullText->styleSheet() + QStringLiteral( "border-top: 1px solid %1; padding-top: 4px;" ).arg( kLine ) );
			outer->addWidget( fullText );
		}
		return body;
	}

	QWidget* View::card( int index )
	{
		const Step& s = m_steps[static_cast<size_t>( index )];
		QFrame* f = new QFrame;
		f->setObjectName( "stepCard" );
		const QString border = s.state == Step::Running || s.state == Step::Waiting ? kBlue
		                   : s.state == Step::Failed                              ? kAmber
		                   : s.expanded                                           ? kRed
		                                                                          : kLine;
		f->setStyleSheet( QStringLiteral( "QFrame#stepCard { background: %1; border: %2px solid %3; border-radius: 7px; }" )
		                      .arg( kCard ).arg( s.expanded || s.state == Step::Running || s.state == Step::Failed ? 2 : 1 ).arg( border ) );
		QVBoxLayout* v = new QVBoxLayout( f );
		v->setContentsMargins( 10, 8, 10, 10 );
		v->setSpacing( 6 );

		QHBoxLayout* head = new QHBoxLayout;
		QLabel* number = new QLabel( QString::number( index + 1 ), f );
		number->setAlignment( Qt::AlignCenter );
		number->setFixedSize( 24, 24 );
		number->setStyleSheet( QStringLiteral( "background: %1; color: %2; border-radius: 12px; font-weight: bold;" )
		                           .arg( s.state == Step::Undone ? T().dim : kRed, s.state == Step::Undone ? T().panel : T().onAccent ) );
		head->addWidget( number );
		QPushButton* title = new QPushButton( s.title + ( s.state == Step::Undone ? QStringLiteral( "  (undone)" ) : QString() ), f );
		title->setObjectName( "stepTitle" );
		title->setCursor( Qt::PointingHandCursor );
		head->addWidget( title, 1 );
		QLabel* icon = new QLabel( f );
		icon->setPixmap( mark( s.state ) );
		head->addWidget( icon );
		QString when = s.started.toString( "HH:mm" );
		if ( s.state != Step::Running && s.state != Step::Waiting && s.state != Step::Answer && s.ms > 0 ) when += QStringLiteral( "  -  " ) + duration( s.ms );
		head->addWidget( label( when, f, kDim, false, 8 ) );
		QToolButton* chevron = new QToolButton( f );
		chevron->setObjectName( "stepChevron" );
		chevron->setArrowType( s.expanded ? Qt::DownArrow : Qt::RightArrow );
		chevron->setAutoRaise( true );
		head->addWidget( chevron );
		v->addLayout( head );
		auto toggle = [this, index]()
		{
			QTimer::singleShot( 0, this, [this, index]()
			{
				if ( index < static_cast<int>( m_steps.size() ) ) m_steps[static_cast<size_t>( index )].expanded = !m_steps[static_cast<size_t>( index )].expanded;
				rebuild();
			} );
		};
		connect( title, &QPushButton::clicked, this, toggle );
		connect( chevron, &QToolButton::clicked, this, toggle );

		if ( s.state == Step::Running ) v->addWidget( runningBody( s ) );
		else if ( s.state == Step::Failed || s.state == Step::Cancelled ) v->addWidget( failedBody( s ) );
		else v->addWidget( doneBody( s, s.expanded ) );
		return f;
	}

	void View::rebuild()
	{
		// the old cards go (later: a button of one may be what started this)
		while ( QLayoutItem* item = m_list->takeAt( 0 ) )
		{
			if ( QWidget* w = item->widget() )
			{
				w->hide();
				w->deleteLater();
			}
			delete item;
		}
		// the summary
		int done = 0, failedCount = 0, scans = 0, files = 0;
		qint64 working = 0;
		QStringList scanNames;
		for ( const Step& s : m_steps )
		{
			if ( s.state == Step::Done || s.state == Step::Undone ) ++done;
			if ( s.state == Step::Failed ) ++failedCount;
			if ( s.state == Step::Done ) files += s.files.size();
			working += s.ms;
			if ( !s.scan.isEmpty() && !scanNames.contains( s.scan ) ) scanNames << s.scan;
		}
		scans = scanNames.size();
		const PromptCount prompts = promptsOn( m_day );
		m_sub->setText( QStringLiteral( "%1  -  %2 scan%3  -  %4 step%5  -  %6 file%7" )
		                    .arg( QLocale( QLocale::English ).toString( m_day, "dddd d MMM yyyy" ) )
		                    .arg( scans ).arg( scans == 1 ? "" : "s" ).arg( m_steps.size() ).arg( m_steps.size() == 1 ? "" : "s" )
		                    .arg( files ).arg( files == 1 ? "" : "s" ) );
		auto cell = [&]( const QString& big, const QString& small, const QString& colour )
		{
			return QStringLiteral( "<td style='padding-right:18px'><span style='font-size:13pt; font-weight:bold; color:%1'>%2</span><br>"
			                       "<span style='color:%3; font-size:8pt'>%4</span></td>" ).arg( colour, big, kDim, small );
		};
		m_summary->setText( QStringLiteral( "<table><tr>%1%2%3%4</tr></table>" )
		                        .arg( cell( QString::number( done ), QStringLiteral( "steps done" ), T().good ) )
		                        .arg( cell( QString::number( failedCount ), QStringLiteral( "not done" ), failedCount ? kAmber : kText ) )
		                        .arg( cell( working > 0 ? duration( working ) : QStringLiteral( "-" ), QStringLiteral( "working time" ), kText ) )
		                        .arg( cell( QString::number( prompts.app ), QStringLiteral( "AI prompts typed" ), kText ) ) );

		if ( m_steps.empty() )
		{
			QLabel* hint = label( QStringLiteral( "No steps yet today. Type what you want below - \"make a dtm\", \"get the building outlines\", "
			                                      "\"see inside the building\" - and each job shows here as a step, with its result, its files "
			                                      "and Undo. Report (PDF) makes the day's report." ),
			                      m_cards, kDim );
			m_list->addWidget( hint );
		}
		// grouped by scan, in the order they were first worked on; in each, the steps in time order
		QStringList order;
		for ( const Step& s : m_steps )
			if ( !order.contains( s.scan ) ) order << s.scan;
		QWidget* last = nullptr;
		for ( const QString& scan : order )
		{
			qint64 pts = 0;
			for ( const Step& s : m_steps ) if ( s.scan == scan && s.scanPoints > 0 ) pts = s.scanPoints;
			QLabel* group = label( QStringLiteral( "<b>%1</b>&nbsp;&nbsp;<span style='color:%2; font-size:8pt'>%3</span>" )
			                           .arg( scan.isEmpty() ? QStringLiteral( "No scan selected" ) : scan.toHtmlEscaped(), kDim, points( pts ) ),
			                       m_cards );
			group->setTextFormat( Qt::RichText );
			m_list->addWidget( group );
			for ( int i = 0; i < static_cast<int>( m_steps.size() ); ++i )
			{
				if ( m_steps[static_cast<size_t>( i )].scan != scan ) continue;
				QWidget* c = card( i );
				c->setParent( m_cards );
				m_list->addWidget( c );
				if ( i == static_cast<int>( m_steps.size() ) - 1 ) last = c;
			}
		}
		m_list->addStretch( 1 );
		m_lastCard = last;
		if ( last )
		{
			QWidget* target = last;
			QTimer::singleShot( 0, this, [this, target]() { m_scroll->ensureWidgetVisible( target, 0, 40 ); } );
		}
	}

	// ---- the day's file ----
	void View::save() const
	{
		QJsonArray list;
		for ( const Step& s : m_steps )
		{
			if ( s.state == Step::Running || s.state == Step::Waiting ) continue;
			QJsonObject o;
			o["request"] = s.request; o["scan"] = s.scan; o["scanPoints"] = static_cast<double>( s.scanPoints ); o["asked"] = s.asked;
			o["title"] = s.title; o["operation"] = s.operation; o["action"] = s.action; o["started"] = s.started.toString( Qt::ISODate );
			o["ms"] = static_cast<double>( s.ms ); o["state"] = static_cast<int>( s.state ); o["stages"] = QJsonArray::fromStringList( s.stages );
			o["report"] = s.report; o["error"] = s.error; o["note"] = s.note; o["files"] = QJsonArray::fromStringList( s.files );
			list.append( o );
		}
		QDir().mkpath( documents() + QStringLiteral( "/AI runs" ) );
		QFile file( dayFile() );
		if ( file.open( QIODevice::WriteOnly | QIODevice::Truncate ) ) file.write( QJsonDocument( list ).toJson( QJsonDocument::Indented ) );
	}

	void View::load()
	{
		QFile file( dayFile() );
		if ( !file.open( QIODevice::ReadOnly ) ) return;
		const QJsonArray list = QJsonDocument::fromJson( file.readAll() ).array();
		for ( const QJsonValue& v : list )
		{
			const QJsonObject o = v.toObject();
			Step s;
			s.request = o["request"].toInt(); s.scan = o["scan"].toString(); s.scanPoints = static_cast<qint64>( o["scanPoints"].toDouble() );
			s.asked = o["asked"].toString(); s.title = o["title"].toString(); s.operation = o["operation"].toString();
			s.action = o["action"].toObject(); s.started = QDateTime::fromString( o["started"].toString(), Qt::ISODate );
			s.ms = static_cast<qint64>( o["ms"].toDouble() ); s.state = static_cast<Step::State>( o["state"].toInt() );
			for ( const QJsonValue& t : o["stages"].toArray() ) s.stages << t.toString();
			s.report = o["report"].toString(); s.error = o["error"].toString(); s.note = o["note"].toString();
			for ( const QJsonValue& t : o["files"].toArray() ) s.files << t.toString();
			// (the Undo list and the entities of an earlier session are gone: no Undo, no Show in 3D)
			m_steps.push_back( s );
			m_request = std::max( m_request, s.request );
		}
	}

	// ---------------------------------------------------------------- the PDF report
	QString View::exportPdf( QString& error )
	{
		const QString folder = documents() + QStringLiteral( "/Reports" );
		if ( !QDir().mkpath( folder ) )
		{
			error = QStringLiteral( "Could not make the folder %1." ).arg( QDir::toNativeSeparators( folder ) );
			return QString();
		}
		const QString path = QStringLiteral( "%1/AI report %2%3.pdf" ).arg( folder, m_day.toString( "yyyy-MM-dd" ), inHarness() ? QStringLiteral( " (test)" ) : QString() );
		QPdfWriter writer( path );
		writer.setPageSize( QPageSize( QPageSize::A4 ) );
		writer.setPageMargins( QMarginsF( 0, 0, 0, 0 ) );
		writer.setResolution( 110 );
		writer.setTitle( QStringLiteral( "AI processing report %1" ).arg( m_day.toString( "yyyy-MM-dd" ) ) );
		writer.setCreator( QStringLiteral( "Leica Cloud Mapper AI" ) );
		QPainter p;
		if ( !p.begin( &writer ) )
		{
			error = QStringLiteral( "Could not write %1 (is it open in a PDF viewer?)." ).arg( QDir::toNativeSeparators( path ) );
			return QString();
		}
		paintReport( p, writer.width(), writer.height(), &writer );
		p.end();
		return path;
	}

	QString View::exportPng( const QString& path )
	{
		// the PDF's first page as a picture, the same size (A4 at 110 dpi): to look at it where no PDF viewer is
		QImage page( 909, 1286, QImage::Format_RGB32 );
		page.fill( Qt::white );
		QPainter p( &page );
		paintReport( p, page.width(), page.height(), nullptr );
		p.end();
		return page.save( path ) ? path : QString();
	}

	void View::paintReport( QPainter& p, int W, int H, QPdfWriter* writer )
	{
		p.setRenderHint( QPainter::Antialiasing );
		p.setRenderHint( QPainter::SmoothPixmapTransform );
		const int L = 66, R = W - 66;
		const QColor ink( 30, 30, 34 ), grey( 110, 110, 118 ), pale( 244, 244, 247 ), red( 200, 16, 46 ), rule( 225, 225, 230 );
		auto font = []( int px, bool bold = false ) { QFont f( QStringLiteral( "Segoe UI" ) ); f.setPixelSize( px ); f.setBold( bold ); return f; };
		const QLocale en( QLocale::English );

		int page = 1;
		auto footer = [&]()
		{
			p.setPen( rule ); p.drawLine( L, H - 60, R, H - 60 );
			p.setPen( grey ); p.setFont( font( 12 ) );
			p.drawText( QRect( L, H - 52, R - L, 20 ), Qt::AlignLeft, QStringLiteral( "Made by the Leica Cloud Mapper AI from the day's steps  -  page %1" ).arg( page ) );
		};
		auto newPage = [&]()
		{
			footer();
			if ( writer ) writer->newPage(); // (a picture: one page, the rest cut off)
			++page;
			return writer ? 60 : H + 100;
		};

		// the heading
		p.fillRect( 0, 0, W, 10, red );
		const QPixmap logo( QStringLiteral( ":/CC/plugin/qAniqAI/images/aniq_ai.png" ) );
		if ( !logo.isNull() ) p.drawPixmap( QRect( L, 40, 46, 46 ), logo );
		p.setPen( ink ); p.setFont( font( 25, true ) );
		p.drawText( QRect( L + 60, 36, R - L - 60, 34 ), Qt::AlignLeft | Qt::AlignVCenter, QStringLiteral( "Leica Cloud Mapper  -  AI processing report" ) );
		p.setPen( grey ); p.setFont( font( 16 ) );
		p.drawText( QRect( L + 61, 70, R - L - 60, 24 ), Qt::AlignLeft | Qt::AlignVCenter,
		            en.toString( m_day, "dddd d MMMM yyyy" ) + ( m_reportName.isEmpty() ? QString() : QStringLiteral( "  -  " ) + m_reportName ) );

		// the totals
		int done = 0, failedCount = 0, files = 0;
		QStringList scans;
		for ( const Step& s : m_steps )
		{
			if ( s.state == Step::Done ) { ++done; files += s.files.size(); }
			if ( s.state == Step::Failed ) ++failedCount;
			if ( !s.scan.isEmpty() && !scans.contains( s.scan ) ) scans << s.scan;
		}
		const PromptCount prompts = promptsOn( m_day );
		int y = 118;
		p.setPen( Qt::NoPen ); p.setBrush( pale ); p.drawRoundedRect( QRect( L, y, R - L, 88 ), 8, 8 );
		const QList<QPair<QString, QString>> totals = { { QString::number( done ), QStringLiteral( "steps done" ) }, { QString::number( scans.size() ), QStringLiteral( "scans" ) },
		                                                { QString::number( files ), QStringLiteral( "files made" ) }, { QString::number( prompts.app ), QStringLiteral( "AI prompts typed" ) } };
		for ( int k = 0; k < totals.size(); ++k )
		{
			const int x = L + 22 + k * ( R - L ) / 4;
			p.setPen( k == 3 ? red : ink ); p.setFont( font( 28, true ) ); p.drawText( QRect( x, y + 8, 200, 38 ), Qt::AlignLeft | Qt::AlignVCenter, totals[k].first );
			p.setPen( grey ); p.setFont( font( 14 ) ); p.drawText( QRect( x, y + 50, 220, 24 ), Qt::AlignLeft | Qt::AlignVCenter, totals[k].second );
		}
		y += 104;
		p.setPen( grey ); p.setFont( font( 14 ) );
		p.drawText( QRect( L, y, R - L, 22 ), Qt::AlignLeft | Qt::AlignVCenter,
		            QStringLiteral( "Prompts to the Leica AI on this day: %1 typed in Leica%5, %2 single tests, %3 in automatic test runs%4." )
		                .arg( prompts.app ).arg( prompts.test ).arg( en.toString( prompts.autoTest ) )
		                .arg( failedCount ? QStringLiteral( "; %1 step%2 not done" ).arg( failedCount ).arg( failedCount == 1 ? "" : "s" ) : QString() )
		                .arg( prompts.buttons ? QStringLiteral( " (and %1 button click%2)" ).arg( prompts.buttons ).arg( prompts.buttons == 1 ? "" : "s" ) : QString() ) );
		y += 40;

		// the steps
		const int cols[] = { L, L + 30, L + 92, L + 250, L + 470, R - 70 };
		const char* heads[] = { "#", "Time", "Scan", "Asked", "Result", "Took" };
		auto tableHead = [&]( int yy )
		{
			p.setPen( Qt::NoPen ); p.setBrush( QColor( 232, 232, 238 ) ); p.drawRect( QRect( L, yy, R - L, 30 ) );
			p.setPen( ink ); p.setFont( font( 14, true ) );
			for ( int k = 0; k < 6; ++k ) p.drawText( QRect( cols[k] + 6, yy, ( k < 5 ? cols[k + 1] - cols[k] : R - cols[k] ) - 8, 30 ), Qt::AlignLeft | Qt::AlignVCenter, QString::fromLatin1( heads[k] ) );
			return yy + 30;
		};
		y = tableHead( y );
		p.setFont( font( 13 ) );
		for ( int i = 0; i < static_cast<int>( m_steps.size() ); ++i )
		{
			const Step& s = m_steps[static_cast<size_t>( i )];
			if ( s.state == Step::Running || s.state == Step::Waiting ) continue;
			if ( y + 34 > H - 80 ) { y = tableHead( newPage() ); p.setFont( font( 13 ) ); }
			if ( i % 2 ) { p.setPen( Qt::NoPen ); p.setBrush( QColor( 250, 250, 252 ) ); p.drawRect( QRect( L, y, R - L, 34 ) ); }
			QString result = s.state == Step::Done      ? summaryOf( s )
			               : s.state == Step::Undone    ? QStringLiteral( "undone" )
			               : s.state == Step::Answer    ? s.note.section( '\n', 0, 0 )
			               : s.state == Step::Cancelled ? QStringLiteral( "cancelled" )
			                                            : QStringLiteral( "not done: " ) + s.error.section( QStringLiteral( ". " ), 0, 0 );
			const QStringList cells = { QString::number( i + 1 ), s.started.toString( "HH:mm" ), s.scan, s.asked.isEmpty() ? s.title : s.asked, result,
			                            s.ms > 0 ? duration( s.ms ) : QString() };
			p.setPen( s.state == Step::Failed ? QColor( 190, 110, 0 ) : ink );
			for ( int k = 0; k < 6; ++k )
			{
				const int w = ( k < 5 ? cols[k + 1] - cols[k] : R - cols[k] ) - 10;
				p.drawText( QRect( cols[k] + 6, y, w, 34 ), Qt::AlignLeft | Qt::AlignVCenter, p.fontMetrics().elidedText( cells[k], Qt::ElideRight, w ) );
			}
			p.setPen( rule ); p.drawLine( L, y + 34, R, y + 34 );
			y += 34;
		}
		y += 30;

		// up to two pictures of the results
		QList<int> withPicture;
		for ( int i = 0; i < static_cast<int>( m_steps.size() ) && withPicture.size() < 2; ++i )
			if ( m_steps[static_cast<size_t>( i )].state == Step::Done && !pictureOf( m_steps[static_cast<size_t>( i )] ).isEmpty() ) withPicture << i;
		if ( !withPicture.isEmpty() )
		{
			if ( y + 330 > H - 80 ) y = newPage();
			p.setPen( ink ); p.setFont( font( 19, true ) ); p.drawText( QRect( L, y, R - L, 28 ), Qt::AlignLeft | Qt::AlignVCenter, QStringLiteral( "Results" ) );
			y += 38;
			const int bw = ( R - L - 30 ) / 2, bh = 240;
			for ( int k = 0; k < withPicture.size(); ++k )
			{
				const Step& s = m_steps[static_cast<size_t>( withPicture[k] )];
				const QRect box( L + k * ( bw + 30 ), y, bw, bh );
				const QImage img = smallPicture( pictureOf( s ), QSize( bw * 2, bh * 2 ) );
				if ( !img.isNull() )
				{
					const QSize fit = img.size().scaled( box.size(), Qt::KeepAspectRatio );
					p.drawImage( QRect( box.x() + ( bw - fit.width() ) / 2, box.y() + ( bh - fit.height() ) / 2, fit.width(), fit.height() ), img );
				}
				p.setPen( QColor( 200, 200, 205 ) ); p.setBrush( Qt::NoBrush ); p.drawRect( box );
				p.setPen( grey ); p.setFont( font( 13 ) );
				p.drawText( QRect( box.x(), y + bh + 6, bw, 22 ), Qt::AlignLeft | Qt::AlignVCenter,
				            p.fontMetrics().elidedText( QStringLiteral( "Step %1  -  %2, %3" ).arg( withPicture[k] + 1 ).arg( s.title, s.scan ), Qt::ElideRight, bw ) );
			}
			y += bh + 46;
		}

		// the files
		QStringList all;
		for ( const Step& s : m_steps )
			if ( s.state == Step::Done ) for ( const QString& f : s.files ) if ( !all.contains( f ) ) all << f;
		if ( !all.isEmpty() )
		{
			if ( y + 60 > H - 80 ) y = newPage();
			p.setPen( ink ); p.setFont( font( 19, true ) ); p.drawText( QRect( L, y, R - L, 28 ), Qt::AlignLeft | Qt::AlignVCenter, QStringLiteral( "Files" ) );
			y += 36;
			p.setFont( font( 13 ) );
			for ( const QString& f : all )
			{
				if ( y + 24 > H - 80 ) { y = newPage(); p.setFont( font( 13 ) ); }
				p.setPen( ink ); p.setBrush( ink ); p.drawEllipse( QPointF( L + 6, y + 11 ), 2.5, 2.5 );
				p.drawText( QRect( L + 18, y, R - L - 18, 22 ), Qt::AlignLeft | Qt::AlignVCenter, p.fontMetrics().elidedText( f, Qt::ElideMiddle, R - L - 18 ) );
				y += 24;
			}
		}
		if ( !writer && page > 1 ) return; // (a picture: its one page has its footer)
		footer();
	}
}
