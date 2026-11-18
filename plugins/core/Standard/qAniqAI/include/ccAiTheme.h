//##########################################################################
//#                                                                        #
//#                 LEICA CLOUD MAPPER PLUGIN: qAniqAI                     #
//#                                                                        #
//##########################################################################

#ifndef CC_AI_THEME_HEADER
#define CC_AI_THEME_HEADER

#include <QList>
#include <QString>

#include <functional>

class QObject;

//! The look of the AI panel (Settings > Style): its colours, font, corners and header. The step report and the panel
//! itself take every colour from the current theme.
namespace AiTheme
{
	struct Theme
	{
		QString key;         //!< stored in the settings
		QString name;        //!< shown in Settings
		QString panel;       //!< the panel's background
		QString card;        //!< a step's card, the day's summary
		QString cardAlt;     //!< buttons, alternate rows
		QString line;        //!< borders
		QString text;
		QString dim;         //!< secondary text
		QString accent;      //!< the main colour: the Send and Report buttons, the step numbers, an open card's border
		QString accentHover;
		QString onAccent;    //!< text on the main colour
		QString good, warn, info, link;
		QString input;       //!< the box to type in
		QString font;        //!< font family
		int     fontPt  = 9;
		int     radius  = 7; //!< corners, px
		bool    headerBar = false; //!< the title on a band of the main colour
		bool    dark      = true;
	};

	//! Every theme, the default (Leica Dark) first
	const QList<Theme>& All();
	//! The theme in use: LCM_THEME (for previews), else the settings, else Leica Dark
	const Theme& Current();
	//! Makes 'key' the theme in use (and remembers it in the settings when 'store'); everything that asked WhenChanged is
	//! told when the theme in use changes
	void SetCurrent( const QString& key, bool store = true );
	//! 'call' runs each time another theme is put in use, for as long as 'receiver' lives: what is styled once (the menu
	//! bar's search box and Simple / Expert switch) takes the new colours at once, not at the next start (18 Nov, Aniq:
	//! the switch stayed green after the theme went back to Leica Dark)
	void WhenChanged( QObject* receiver, std::function<void()> call );
	//! The style sheet of the panel round the step report: header, buttons, the box to type in, scroll bars
	QString PanelStyleSheet();

	//! The quick-job buttons' look (the user, 2 Nov: "change this style"), in Style > Button style: 1 Chips, 2 Outline,
	//! 3 Filled, 4 Soft, 5 Tiles, 6 Icons only, 7 Links, 8 Large, 9 Square, 10 Glossy
	int     QuickStyleCount();
	QString QuickStyleName( int style );   //!< 0-based
	int     QuickStyle();                  //!< LCM_QUICK_STYLE (1 to 10, for previews), else the settings; 0-based
	void    SetQuickStyle( int style );
	int     QuickLayout( int style );      //!< 0 the picture beside the words, 1 over them (tiles), 2 the picture only
	int     QuickIconSize( int style );
	//! the picture's colour on the button and under the mouse (white where the button is filled with the main colour)
	QString QuickIconColour( int style, bool hovered );
}

#endif
