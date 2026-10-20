//##########################################################################
//#                                                                        #
//#                 LEICA CLOUD MAPPER PLUGIN: qAniqAI                     #
//#                                                                        #
//##########################################################################

#include "ccSpellCheck.h"

#include <QHash>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <spellcheck.h>

#include <string>
#include <vector>
#endif

namespace SpellCheck
{
	bool IsEnglishWord( const QString& word )
	{
#ifdef _WIN32
		static QHash<QString, bool> known; // (asked once per word)
		const auto found = known.constFind( word );
		if ( found != known.constEnd() ) return found.value();
		// the checkers for British and American English, made once (the panel asks from the application's own thread)
		static const std::vector<ISpellChecker*> checkers = []()
		{
			std::vector<ISpellChecker*> list;
			CoInitializeEx( nullptr, COINIT_APARTMENTTHREADED ); // (Qt has usually done it already: then this does nothing)
			ISpellCheckerFactory* factory = nullptr;
			if ( FAILED( CoCreateInstance( __uuidof( SpellCheckerFactory ), nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS( &factory ) ) ) || !factory )
				return list;
			for ( const wchar_t* language : { L"en-GB", L"en-US" } )
			{
				BOOL           supported = FALSE;
				ISpellChecker* checker   = nullptr;
				if ( SUCCEEDED( factory->IsSupported( language, &supported ) ) && supported
				     && SUCCEEDED( factory->CreateSpellChecker( language, &checker ) ) && checker )
					list.push_back( checker );
			}
			factory->Release();
			return list;
		}();
		bool               english = false;
		const std::wstring text    = word.toStdWString();
		for ( ISpellChecker* checker : checkers )
		{
			IEnumSpellingError* errors = nullptr;
			if ( FAILED( checker->Check( text.c_str(), &errors ) ) || !errors ) continue;
			ISpellingError* error      = nullptr;
			const bool      misspelled = ( errors->Next( &error ) == S_OK );
			if ( error ) error->Release();
			errors->Release();
			if ( !misspelled )
			{
				english = true;
				break;
			}
		}
		known.insert( word, english );
		return english;
#else
		Q_UNUSED( word );
		return false;
#endif
	}
}
