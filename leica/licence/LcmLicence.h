#pragma once

//##########################################################################
//#  Leica Cloud Mapper - the licence dongle (the user edition only:       #
//#  LCM_EDITION user, which defines LCM_DONGLE)                           #
//##########################################################################
//
// The licence is in the ROCKEY4ND dongle (written by the developer kit's DongleSetup) and is checked by DongleGuard:
// signed by the developer's key, made for this dongle's hardware id, for this product, not expired.
// The application checks it before anything else (the command line too) and then watches the dongle: unplugged, or
// the licence no longer good, the program ends at once - from a thread of its own, so a long job holding the window
// does not delay it. The AI plugins check too, for when they are copied into another program.

namespace LcmLicence
{
	//! The dongle and its licence, at the start; not there: a message with Try again / Exit (on the command line: a line
	//! on stderr). False: the caller quits
	bool CheckAtStartup( bool commandLine );

	//! From now on: the dongle unplugged (Windows' device message, or the look every second) or the licence no longer
	//! good (checked every minute) ends the process at once. Once per process (later calls do nothing)
	void Watch();

	//! For a plugin: true when the licence is good - checked by the application at its start, else now (with the
	//! message) - and the watch is on
	bool ForPlugin();
}
