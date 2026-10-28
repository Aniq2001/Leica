//##########################################################################
//#                                                                        #
//#                 LEICA CLOUD MAPPER PLUGIN: qAniqAI                     #
//#                                                                        #
//##########################################################################

#include "ccAiTheme.h"

#include <QSettings>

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

	void SetCurrent( const QString& key, bool store )
	{
		const int i = indexOf( key );
		if ( i < 0 ) return;
		s_current = i;
		if ( !store ) return;
		QSettings settings;
		settings.beginGroup( "qAniqAI" );
		settings.setValue( "theme", All()[i].key );
		settings.endGroup();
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
		    // the quick-job buttons: small rounded chips; the + one in the main colour's outline
		    "QPushButton#aiQuick, QPushButton#aiQuickAdd { padding: 2px 9px; border-radius: 9px; font-size: %6pt; }"
		    "QPushButton#aiQuick:hover { background: %11; color: %12; border-color: %11; }"
		    "QPushButton#aiQuickAdd { color: %11; border-color: %11; font-weight: bold; }"
		    "QPushButton#aiQuickAdd:hover { background: %11; color: %12; }"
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
