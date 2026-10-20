//##########################################################################
//#                                                                        #
//#                 LEICA CLOUD MAPPER PLUGIN: qAniqAI                     #
//#                                                                        #
//##########################################################################

#ifndef CC_SPELL_CHECK_HEADER
#define CC_SPELL_CHECK_HEADER

#include <QString>

namespace SpellCheck
{
	//! Whether a word is spelled right in English, British or American (Windows' own spell checker). The typing-slip
	//! fixer leaves such words alone: "original" was taken for "origin" (and moved the scan to 0,0,0), "isolate",
	//! "build" and "selection" were changed into other request words. False when there is no spell checker (another
	//! system, or no English installed) - the fixer then works from its own word list as before.
	bool IsEnglishWord( const QString& word );
}

#endif
