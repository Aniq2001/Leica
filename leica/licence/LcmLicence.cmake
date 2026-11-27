# The two editions of Leica Cloud Mapper (4 Nov 2026):
#   dev  - the developer's own: no dongle, everything in it (Tripo too). Never given to anyone
#   user - for the users: nothing starts without the ROCKEY4ND licence dongle, unplugging it locks the program (Retry
#          with it back unlocks, Cancel closes), and the AI has no Tripo and no Credits and tokens (not compiled in)
# One build folder per edition: build (dev) and build_user (cmake -S . -B build_user -DLCM_EDITION=user ...).
# Included by qCC (the application) and LcmAiSources.cmake (the AI plugins).
# (before the guard: each folder that includes this file needs it)
set( LCM_LICENCE_DIR ${CMAKE_CURRENT_LIST_DIR} )
# The version each edition shows (the owners: 2.15 on 17 Nov 2026, 2.16 on 19 Nov 2026, 2.17 preview on 21 Nov 2026 -
# Aniq: "its still using 2.16 beta instead of 2.17 preview"): the developer edition 2.17; the user edition 2.17 too since
# 27 Nov 2026 (it stayed 2.14 until then - Aniq: "change the name on the top of the application", a new version number).
# The one place it is written: qCC's project() line, the window title and the "Created by" line of the files the
# program writes (qCC/ccApplication.cpp), and the IFC files' header (the AI plugins' ccIfcWriter.cpp) take it from here
# (the About box shows no version and the exe has no version resource; each setup's version is in its .iss). Before the
# guard too; an edition not set yet (a new build folder's first configure without -C or -D) is the developer's, as below.
if( LCM_EDITION STREQUAL "user" )
	set( LCM_VERSION "2.17" )
else()
	set( LCM_VERSION "2.17" )
endif()
include_guard( GLOBAL )

set( LCM_EDITION "dev" CACHE STRING "Leica Cloud Mapper edition: dev (no dongle, with Tripo) or user (licence dongle, no Tripo)" )
set_property( CACHE LCM_EDITION PROPERTY STRINGS dev user )
if( NOT LCM_EDITION STREQUAL "dev" AND NOT LCM_EDITION STREQUAL "user" )
	message( FATAL_ERROR "LCM_EDITION must be dev or user (is ${LCM_EDITION})" )
endif()

# The dongle check (user edition only): DongleGuard (from the developer kit) and LcmLicence (the start check, the watch)
function( lcm_add_licence target )
	if( NOT LCM_EDITION STREQUAL "user" )
		return()
	endif()
	target_sources( ${target}
		PRIVATE
			${LCM_LICENCE_DIR}/DongleGuard.h
			${LCM_LICENCE_DIR}/DongleGuard.cpp
			${LCM_LICENCE_DIR}/DongleGuardConfig.h
			${LCM_LICENCE_DIR}/LcmLicence.h
			${LCM_LICENCE_DIR}/LcmLicence.cpp
	)
	target_include_directories( ${target} PRIVATE ${LCM_LICENCE_DIR} )
	target_compile_definitions( ${target} PRIVATE LCM_DONGLE=1 )
	# (bcrypt, setupapi and cfgmgr32 come in by #pragma comment in the sources: the application and the plugins call
	# target_link_libraries in different ways, which CMake does not let a function mix)
endfunction()
