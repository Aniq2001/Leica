option( PLUGIN_STANDARD_QANIQAI "Install qAniqAI plugin" OFF )

if( PLUGIN_STANDARD_QANIQAI )
	project( QANIQAI_PLUGIN )

	AddPlugin( NAME ${PROJECT_NAME} )

	target_sources( ${PROJECT_NAME}
		PRIVATE
			${CMAKE_CURRENT_LIST_DIR}/include/qAniqAI.h
			${CMAKE_CURRENT_LIST_DIR}/src/qAniqAI.cpp
			${CMAKE_CURRENT_LIST_DIR}/include/ccLeicaShell.h
			${CMAKE_CURRENT_LIST_DIR}/src/ccLeicaShell.cpp
	)

	# the assistant's sources, the CSF ground filter, Poisson, Qt Network, GDAL and Media Foundation: one list, shared with
	# the DSM to DTM plugin (qDsmToDtm), in LcmAiSources.cmake
	include( ${CMAKE_CURRENT_LIST_DIR}/LcmAiSources.cmake )
	lcm_add_ai_sources( ${PROJECT_NAME} )

	# Esri File Geodatabase (.gdb) saving of the building outlines, through GDAL (a conda-forge "gdal" environment:
	# LCM_GDAL_ROOT is its folder, with Library\include, Library\lib, Library\bin). GDAL is loaded only when a GDB is
	# saved (delay-loaded from the "gdal" folder beside the application, where the install puts its DLLs and proj.db),
	# so the plugin loads without it. Unset: no GDB saving (the request says so). Linked in LcmAiSources.cmake
	if( LCM_GDAL_ROOT AND EXISTS "${LCM_GDAL_ROOT}/Library/lib/gdal.lib" )
		# gdal.dll and what it needs (listed in gdal-dlls.txt, made from its dependencies), and PROJ's database
		set( LCM_GDAL_DLL_LIST "${LCM_GDAL_ROOT}/../gdal-dlls.txt" )
		if( EXISTS "${LCM_GDAL_DLL_LIST}" )
			file( STRINGS "${LCM_GDAL_DLL_LIST}" LCM_GDAL_DLLS )
			set( LCM_GDAL_FILES "" )
			foreach( dll ${LCM_GDAL_DLLS} )
				list( APPEND LCM_GDAL_FILES "${LCM_GDAL_ROOT}/Library/bin/${dll}" )
			endforeach()
			install( FILES ${LCM_GDAL_FILES} DESTINATION "${CLOUDCOMPARE_DEST_FOLDER}/gdal" )
			install( FILES "${LCM_GDAL_ROOT}/Library/share/proj/proj.db" DESTINATION "${CLOUDCOMPARE_DEST_FOLDER}/gdal/proj" )
		endif()
	endif()

	# A console test harness (docs/dev/harness): runs the assistant's operations on a scan without the
	# application's window. Off by default: cmake -DQANIQAI_HARNESS=ON build, target QANIQAI_HARNESS.
	# Esri's LEPCC (the SLPK point compression, extern/lepcc) is Apache 2.0: its licence and notice go with the program
	install( FILES ${CMAKE_CURRENT_LIST_DIR}/extern/lepcc/LICENSE.TXT ${CMAKE_CURRENT_LIST_DIR}/extern/lepcc/NOTICE.TXT
	         DESTINATION "${CLOUDCOMPARE_DEST_FOLDER}/licences/lepcc" )
	option( QANIQAI_HARNESS "Build the qAniqAI test harness (docs/dev/harness)" OFF )
	if( QANIQAI_HARNESS )
		include( ${CMAKE_CURRENT_LIST_DIR}/docs/dev/harness/harness.cmake )
	endif()
endif()
