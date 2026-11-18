//##########################################################################
//#                                                                        #
//#                 LEICA CLOUD MAPPER PLUGIN: qAniqAI                     #
//#                                                                        #
//##########################################################################

#include "ccAiTheme.h"

#include <QColor>
#include <QPointer>
#include <QSettings>

#include <algorithm>

namespace AiTheme
{
	static Theme make( const char* key, const char* name, bool dark, const char* panel, const char* card, const char* cardAlt, const char* line,
	                   const char* text, const char* dim, const char* accent, const char* accentHover, const char* onAccent, const char* good,
	                   const char* warn, const char* info, const char* link, const char* input, const char* font, int fontPt, int radius,
	                   bool headerBar )
	{
		Theme t;
		t.key = key; t.name = name; t.dark = dark;
		t.panel = panel; t.card = card; t.cardAlt = cardAlt; t.line = line; t.text = text; t.dim = dim;
		t.accent = accent; t.accentHover = accentHover; t.onAccent = onAccent;
		t.good = good; t.warn = warn; t.info = info; t.link = link; t.input = input;
		t.font = font; t.fontPt = fontPt; t.radius = radius; t.headerBar = headerBar;
		return t;
	}

	const QList<Theme>& All()
	{
		static const QList<Theme> themes = {
			//    key          name               dark   panel      card       cardAlt    line       text       dim        accent     hover      on accent  good       warn       info       link       input      font                 pt  r   header bar
			make( "leica_dark", "Leica Dark",      true,  "#1e1e21", "#28282d", "#2e2e34", "#3e3e46", "#e8e8ec", "#9696a0", "#c8102e", "#e3263f", "#ffffff", "#5ac878", "#f0aa3c", "#6eaaff", "#ff8090", "#26262b", "Segoe UI",          9,  7,  false ),
			make( "leica_light", "Leica Light",    false, "#f4f4f6", "#ffffff", "#ebebef", "#d6d6dd", "#1d1d22", "#6b6b76", "#c8102e", "#a50d26", "#ffffff", "#1f9d55", "#c27c0e", "#1f6fd1", "#c8102e", "#ffffff", "Segoe UI",          9,  8,  true  ),
			make( "midnight",   "Midnight Blue",   true,  "#0f172a", "#1e293b", "#273449", "#334155", "#e2e8f0", "#94a3b8", "#38bdf8", "#7dd3fc", "#0f172a", "#4ade80", "#fbbf24", "#a5b4fc", "#7dd3fc", "#111c33", "Segoe UI",          9,  10, true  ),
			make( "graphite",   "Graphite Orange", true,  "#202020", "#2b2b2b", "#333333", "#474747", "#ececec", "#a0a0a0", "#ff8c1a", "#ffa64d", "#1a1a1a", "#7bd389", "#ffcc4d", "#6cb4ff", "#ffb066", "#262626", "Bahnschrift",       9,  4,  false ),
			make( "arcgis",     "ArcGIS Blue",     false, "#f3f4f6", "#ffffff", "#e8ecf1", "#c9d1dc", "#2b2b2b", "#6a7380", "#0079c1", "#005e95", "#ffffff", "#35ac46", "#d48a00", "#0079c1", "#0079c1", "#ffffff", "Segoe UI",          9,  3,  true  ),
			make( "forest",     "Forest",          true,  "#121a16", "#1b2620", "#23312a", "#2f4237", "#e3efe7", "#8fa898", "#2fbf71", "#45d685", "#0d1511", "#8fe3a8", "#f2c14e", "#7cc4fa", "#7fe0a6", "#16201b", "Segoe UI",          9,  9,  false ),
			make( "contrast",   "High Contrast",   true,  "#000000", "#0a0a0a", "#1a1a1a", "#ffffff", "#ffffff", "#d8d8d8", "#ffd400", "#ffe45c", "#000000", "#00e676", "#ff9f1a", "#4dc3ff", "#ffd400", "#000000", "Segoe UI Semibold", 10, 0,  false ),
			make( "sand",       "Soft Sand",       false, "#faf6ef", "#fffdf8", "#f1ebdf", "#e2d6c3", "#3b3226", "#8a7d6b", "#0f766e", "#0b5d57", "#ffffff", "#2f855a", "#b7791f", "#2b6cb0", "#0f766e", "#fffdf8", "Segoe UI",          9,  14, false ),
			make( "violet",     "Purple Night",    true,  "#16121f", "#211b2e", "#2a2239", "#3a3050", "#ece6f7", "#a499b8", "#9b6dff", "#b28cff", "#ffffff", "#6ee7b7", "#fcd34d", "#93c5fd", "#c4b5fd", "#1b1626", "Segoe UI",          9,  12, true  ),
			make( "compact",    "Compact",         false, "#e9e9eb", "#f8f8f9", "#dedee2", "#c2c2c9", "#111111", "#5c5c66", "#2d2d33", "#4a4a52", "#ffffff", "#2e7d32", "#b26a00", "#1565c0", "#2d2d33", "#ffffff", "Segoe UI",          8,  2,  false ),
		};
		return themes;
	}

	static int s_current = -1;

	static int indexOf( const QString& key )
	{
		const QList<Theme>& themes = All();
		for ( int i = 0; i < themes.size(); ++i )
			if ( themes[i].key.compare( key.trimmed(), Qt::CaseInsensitive ) == 0 || themes[i].name.compare( key.trimmed(), Qt::CaseInsensitive ) == 0 ) return i;
		return -1;
	}

	const Theme& Current()
	{
		if ( s_current < 0 )
		{
			// a preview asks with LCM_THEME (the theme's key, name or number 1 to 10); otherwise the one chosen in Settings
			const QString asked = qEnvironmentVariable( "LCM_THEME" );
			bool isNumber = false;
			const int number = asked.toInt( &isNumber );
			if ( isNumber && number >= 1 && number <= All().size() ) s_current = number - 1;
			else if ( !asked.isEmpty() ) s_current = indexOf( asked );
			if ( s_current < 0 )
			{
				QSettings settings;
				settings.beginGroup( "qAniqAI" );
				s_current = indexOf( settings.value( "theme", "leica_dark" ).toString() );
				settings.endGroup();
			}
			if ( s_current < 0 ) s_current = 0;
		}
		return All()[s_current];
	}

	//! Who wants to know when the theme changes (see WhenChanged)
	static QList<QPair<QPointer<QObject>, std::function<void()>>>& listeners()
	{
		static QList<QPair<QPointer<QObject>, std::function<void()>>> list;
		return list;
	}

	void SetCurrent( const QString& key, bool store )
	{
		const int i = indexOf( key );
		if ( i < 0 ) return;
		const bool changed = ( i != s_current );
		s_current = i;
		if ( store )
		{
			QSettings settings;
			settings.beginGroup( "qAniqAI" );
			settings.setValue( "theme", All()[i].key );
			settings.endGroup();
		}
		if ( !changed ) return;
		QList<QPair<QPointer<QObject>, std::function<void()>>>& list = listeners();
		list.erase( std::remove_if( list.begin(), list.end(), []( const QPair<QPointer<QObject>, std::function<void()>>& l ) { return l.first.isNull(); } ), list.end() );
		const QList<QPair<QPointer<QObject>, std::function<void()>>> now = list; // (a call may add another)
		for ( const auto& l : now )
			if ( l.first && l.second ) l.second();
	}

	void WhenChanged( QObject* receiver, std::function<void()> call )
	{
		if ( receiver && call ) listeners().append( qMakePair( QPointer<QObject>( receiver ), std::move( call ) ) );
	}

	int QuickStyleCount()
	{
		return 10;
	}

	QString QuickStyleName( int style )
	{
		static const char* names[] = { "Chips", "Outline", "Filled", "Soft", "Tiles", "Icons only", "Links", "Large", "Square", "Glossy" };
		return QString::fromLatin1( names[std::max( 0, std::min( 9, style ) )] );
	}

	int QuickStyle()
	{
		bool isNumber = false;
		const int asked = qEnvironmentVariable( "LCM_QUICK_STYLE" ).toInt( &isNumber );
		if ( isNumber && asked >= 1 && asked <= QuickStyleCount() ) return asked - 1;
		return std::max( 0, std::min( QuickStyleCount() - 1, QSettings().value( "qAniqAI/quickStyle", 0 ).toInt() ) );
	}

	void SetQuickStyle( int style )
	{
		QSettings().setValue( "qAniqAI/quickStyle", std::max( 0, std::min( QuickStyleCount() - 1, style ) ) );
	}

	int QuickLayout( int style )
	{
		return style == 4 ? 1 : style == 5 ? 2 : 0;
	}

	int QuickIconSize( int style )
	{
		return style == 4 ? 22 : style == 7 ? 20 : style == 5 ? 18 : 16;
	}

	QString QuickIconColour( int style, bool hovered )
	{
		const Theme& t = Current();
		if ( style == 2 ) return t.onAccent;                                              // (filled)
		if ( hovered && ( style == 0 || style == 1 || style == 5 || style == 7 || style == 9 ) ) return t.onAccent; // (filled under the mouse)
		return t.accent;
	}

	//! the quick-job buttons' rules for one of the ten looks; the + one (add a button) dashed in the main colour
	static QString quickSheet( const Theme& t, int style )
	{
		const QColor a( t.accent );
		auto tint = [&]( int alpha ) { return QStringLiteral( "rgba(%1,%2,%3,%4)" ).arg( a.red() ).arg( a.green() ).arg( a.blue() ).arg( alpha ); };
		const QString small = QString::number( std::max( 7, t.fontPt - 1 ) );
		QString q, radius = QStringLiteral( "10px" ), pad = QStringLiteral( "3px 9px" );
		switch ( style )
		{
			case 1: // outline
				q = QStringLiteral( "#aiQuick { background: transparent; color: %1; border: 1px solid %1; } #aiQuick:hover { background: %1; color: %2; }" ).arg( t.accent, t.onAccent );
				break;
			case 2: // filled
				q = QStringLiteral( "#aiQuick { background: %1; color: %2; border: 1px solid %1; font-weight: bold; } #aiQuick:hover { background: %3; border-color: %3; }" )
				        .arg( t.accent, t.onAccent, t.accentHover );
				break;
			case 3: // soft
				q = QStringLiteral( "#aiQuick { background: %1; color: %2; border: 1px solid transparent; } #aiQuick:hover { background: %3; border-color: %4; }" )
				        .arg( tint( 45 ), t.text, tint( 95 ), t.accent );
				radius = QStringLiteral( "8px" );
				break;
			case 4: // tiles
				q = QStringLiteral( "#aiQuick { background: %1; color: %2; border: 1px solid %3; min-width: 74px; } #aiQuick:hover { background: %4; border-color: %5; }" )
				        .arg( t.card, t.text, t.line, t.cardAlt, t.accent );
				pad = QStringLiteral( "6px 4px" );
				break;
			case 5: // icons only
				q = QStringLiteral( "#aiQuick { background: %1; border: 1px solid %2; } #aiQuick:hover { background: %3; border-color: %3; }" ).arg( t.cardAlt, t.line, t.accent );
				radius = QStringLiteral( "17px" );
				pad    = QStringLiteral( "7px" );
				break;
			case 6: // links
				q = QStringLiteral( "#aiQuick { background: transparent; color: %1; border: none; } #aiQuick:hover { color: %2; text-decoration: underline; }" ).arg( t.text, t.accent );
				pad = QStringLiteral( "2px 5px" );
				break;
			case 7: // large
				q = QStringLiteral( "#aiQuick { background: %1; color: %2; border: 1px solid %3; font-size: %4pt; } #aiQuick:hover { background: %5; color: %6; border-color: %5; }" )
				        .arg( t.cardAlt, t.text, t.line ).arg( t.fontPt + 1 ).arg( t.accent, t.onAccent );
				radius = QStringLiteral( "14px" );
				pad    = QStringLiteral( "7px 14px" );
				break;
			case 8: // square
				q = QStringLiteral( "#aiQuick { background: %1; color: %2; border: none; border-left: 3px solid %3; } #aiQuick:hover { background: %4; color: %3; }" )
				        .arg( t.cardAlt, t.text, t.accent, t.card );
				radius = QStringLiteral( "0px" );
				pad    = QStringLiteral( "4px 10px" );
				break;
			case 9: // glossy
				q = QStringLiteral( "#aiQuick { background: qlineargradient(x1:0, y1:0, x2:0, y2:1, stop:0 %1, stop:1 %2); color: %3; border: 1px solid %4; }"
				                    "#aiQuick:hover { background: qlineargradient(x1:0, y1:0, x2:0, y2:1, stop:0 %5, stop:1 %6); color: %7; border-color: %6; }" )
				        .arg( QColor( t.cardAlt ).lighter( t.dark ? 150 : 104 ).name(), QColor( t.cardAlt ).darker( t.dark ? 110 : 106 ).name(), t.text, t.line,
				              a.lighter( 125 ).name(), t.accent, t.onAccent );
				break;
			default: // chips
				q = QStringLiteral( "#aiQuick { background: %1; color: %2; border: 1px solid %3; } #aiQuick:hover { background: %4; color: %5; border-color: %4; }" )
				        .arg( t.cardAlt, t.text, t.line, t.accent, t.onAccent );
				break;
		}
		q.replace( QStringLiteral( "#aiQuick" ), QStringLiteral( "QToolButton#aiQuick" ) );
		return q + QStringLiteral( "QToolButton#aiQuick, QToolButton#aiQuickAdd { border-radius: %1; padding: %2; font-size: %3pt; }"
		                           "QToolButton#aiQuickAdd { background: transparent; color: %4; border: 1px dashed %4; font-weight: bold; }"
		                           "QToolButton#aiQuickAdd:hover { background: %4; color: %5; border-style: solid; }" )
		               .arg( radius, pad, style == 7 ? QString::number( t.fontPt + 1 ) : small, t.accent, t.onAccent );
	}

	QString PanelStyleSheet()
	{
		const Theme& t = Current();
		const int r = t.radius, pad = t.fontPt <= 8 ? 3 : 5;
		// (the panel by its class: its object name changes once it is hooked to the application - "LeicaAIAssistant", how the
		// DSM to DTM entry finds it - and rules on the name stopped matching in Leica, though not in the test harness)
		QString css = QStringLiteral(
		    "ccAniqAIDlg { background: %1; }"
		    "ccAniqAIDlg, ccAniqAIDlg QWidget { font-family: '%2'; font-size: %3pt; }"
		    "ccAniqAIDlg QLabel { color: %4; }"
		    "QLabel#aiStatus, QLabel#aiBuild { color: %5; }"
		    "QLabel#aiBuild { font-size: %6pt; }"
		    "QCheckBox { color: %5; }"
		    "QCheckBox::indicator { width: 13px; height: 13px; border: 1px solid %8; border-radius: 3px; background: %14; }"
		    "QCheckBox::indicator:checked { background: %11; border-color: %11; image: none; }"
		    "QPushButton { background: %7; color: %4; border: 1px solid %8; border-radius: %9px; padding: %10px 12px; }"
		    "QPushButton:hover { border-color: %11; }"
		    "QPushButton:disabled { color: %5; }"
		    "QPushButton#aiSend { background: %11; color: %12; border: 1px solid %11; font-weight: bold; padding: %10px 18px; }"
		    "QPushButton#aiSend:hover { background: %13; border-color: %13; }"
		    "QPushButton#aiSend:disabled { background: %7; color: %5; border-color: %8; }"
		    "QPlainTextEdit, QTextBrowser { background: %14; color: %4; border: 1px solid %8; border-radius: %9px; padding: 6px;"
		    " selection-background-color: %11; selection-color: %12; }"
		    "QPlainTextEdit:focus { border: 1px solid %11; }"
		    "QScrollBar:vertical { background: transparent; width: 10px; margin: 0; }"
		    "QScrollBar::handle:vertical { background: %8; border-radius: 4px; min-height: 30px; }"
		    "QScrollBar::handle:vertical:hover { background: %5; }"
		    "QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { height: 0; }"
		    "QScrollBar::add-page:vertical, QScrollBar::sub-page:vertical { background: transparent; }"
		    "QToolTip { background: %15; color: %4; border: 1px solid %8; }" )
		    .arg( t.panel, t.font ).arg( t.fontPt ).arg( t.text, t.dim ).arg( std::max( 7, t.fontPt - 2 ) ).arg( t.cardAlt, t.line ).arg( r ).arg( pad )
		    .arg( t.accent, t.onAccent, t.accentHover, t.input, t.card );
		css += quickSheet( t, QuickStyle() );
		// Chat | Buttons only, and the start screen's two choices
		css += QStringLiteral( "QToolButton#aiMode { background: %1; color: %2; border: 1px solid %3; border-radius: %11px; padding: 5px 10px; font-weight: bold; }"
		                       "QToolButton#aiMode:checked { background: %4; color: %5; border-color: %4; }"
		                       "QToolButton#aiMode:hover:!checked { color: %6; border-color: %4; }"
		                       "QWidget#aiStart { background: %10; }"
		                       "QLabel#aiStartTitle { color: %6; font-size: %7pt; font-weight: bold; }"
		                       "QLabel#aiStartNote { color: %2; }"
		                       "QToolButton#aiStartChoice { background: %8; color: %6; border: 1px solid %3; border-radius: 14px; padding: 16px 10px;"
		                       " min-width: 150px; min-height: 118px; font-size: %9pt; }"
		                       "QToolButton#aiStartChoice:hover { border: 2px solid %4; background: %1; }"
		                       "QToolButton#aiStartClose { color: %2; border: none; font-size: 13pt; padding: 2px 6px; }"
		                       "QToolButton#aiStartClose:hover { color: %4; }" )
		           .arg( t.cardAlt, t.dim, t.line, t.accent, t.onAccent, t.text )
		           .arg( t.fontPt + 5 )
		           .arg( t.card )
		           .arg( t.fontPt + 1 )
		           .arg( t.panel )
		           .arg( t.radius );
		// the header: on a band of the main colour, or plain with the title in the main colour's place
		if ( t.headerBar )
		{
			css += QStringLiteral( "QWidget#aiHeader { background: %1; border-radius: %2px; }"
			                       "QWidget#aiHeader QLabel#aiTitle { color: %3; font-size: %4pt; font-weight: bold; }"
			                       "QWidget#aiHeader QPushButton { background: transparent; color: %3; border: 1px solid %3; }"
			                       "QWidget#aiHeader QPushButton:hover { background: %5; }"
			                       "QWidget#aiHeader QPushButton:disabled { color: %3; border-color: %3; }" )
			           .arg( t.accent ).arg( r ).arg( t.onAccent ).arg( t.fontPt + 4 ).arg( t.accentHover );
		}
		else
		{
			css += QStringLiteral( "QWidget#aiHeader { background: transparent; border-bottom: 2px solid %1; }"
			                       "QLabel#aiTitle { color: %2; font-size: %3pt; font-weight: bold; }" )
			           .arg( t.accent, t.text ).arg( t.fontPt + 4 );
		}
		return css;
	}
}
