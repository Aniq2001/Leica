//##########################################################################
//#                                                                        #
//#                 LEICA CLOUD MAPPER PLUGIN: qAniqAI                     #
//#                                                                        #
//##########################################################################

#ifndef CC_AI_THEME_HEADER
#define CC_AI_THEME_HEADER

#include <QList>
#include <QString>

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
	//! Makes 'key' the theme in use (and remembers it in the settings when 'store')
	void SetCurrent( const QString& key, bool store = true );
	//! The style sheet of the panel round the step report: header, buttons, the box to type in, scroll bars
	QString PanelStyleSheet();
}

#endif
