option( PLUGIN_STANDARD_QANIQAI "Install qAniqAI plugin" OFF )

if( PLUGIN_STANDARD_QANIQAI )
	project( QANIQAI_PLUGIN )

	AddPlugin( NAME ${PROJECT_NAME} )

	target_sources( ${PROJECT_NAME}
		PRIVATE
			${CMAKE_CURRENT_LIST_DIR}/include/qAniqAI.h
			${CMAKE_CURRENT_LIST_DIR}/include/ccAniqAIDlg.h
			${CMAKE_CURRENT_LIST_DIR}/include/ccBuildingOutlines.h
			${CMAKE_CURRENT_LIST_DIR}/include/ccTerrainTools.h
			${CMAKE_CURRENT_LIST_DIR}/include/ccModelTools.h
			${CMAKE_CURRENT_LIST_DIR}/include/ccSurveyTools.h
			${CMAKE_CURRENT_LIST_DIR}/include/ccRasterIO.h
			${CMAKE_CURRENT_LIST_DIR}/include/ccMediaTools.h
			${CMAKE_CURRENT_LIST_DIR}/include/ccStepReport.h
			${CMAKE_CURRENT_LIST_DIR}/include/ccGdbWriter.h
			${CMAKE_CURRENT_LIST_DIR}/include/ccAiTheme.h
			${CMAKE_CURRENT_LIST_DIR}/include/ccSpellCheck.h
			${CMAKE_CURRENT_LIST_DIR}/include/ccGltfIO.h
			${CMAKE_CURRENT_LIST_DIR}/include/ccPictureAI.h
			${CMAKE_CURRENT_LIST_DIR}/include/ccGisIO.h
			${CMAKE_CURRENT_LIST_DIR}/include/ccRasterFilter.h
			${CMAKE_CURRENT_LIST_DIR}/src/qAniqAI.cpp
			${CMAKE_CURRENT_LIST_DIR}/src/ccAniqAIDlg.cpp
			${CMAKE_CURRENT_LIST_DIR}/src/ccBuildingOutlines.cpp
			${CMAKE_CURRENT_LIST_DIR}/src/ccTerrainTools.cpp
			${CMAKE_CURRENT_LIST_DIR}/src/ccModelTools.cpp
			${CMAKE_CURRENT_LIST_DIR}/src/ccSurveyTools.cpp
			${CMAKE_CURRENT_LIST_DIR}/src/ccRasterIO.cpp
			${CMAKE_CURRENT_LIST_DIR}/src/ccMediaTools.cpp
			${CMAKE_CURRENT_LIST_DIR}/src/ccStepReport.cpp
			${CMAKE_CURRENT_LIST_DIR}/src/ccGdbWriter.cpp
			${CMAKE_CURRENT_LIST_DIR}/src/ccAiTheme.cpp
			${CMAKE_CURRENT_LIST_DIR}/src/ccSpellCheck.cpp
			${CMAKE_CURRENT_LIST_DIR}/src/ccGltfIO.cpp
			${CMAKE_CURRENT_LIST_DIR}/src/ccPictureAI.cpp
			${CMAKE_CURRENT_LIST_DIR}/src/ccBuildingModel.cpp
			${CMAKE_CURRENT_LIST_DIR}/src/ccGisIO.cpp
			${CMAKE_CURRENT_LIST_DIR}/src/ccRasterFilter.cpp
	)

	target_include_directories( ${PROJECT_NAME}
		PRIVATE
			${CMAKE_CURRENT_LIST_DIR}/include
	)
	# ccAniqAIDlg.cpp has outgrown the default object file format (MSVC error C1128: number of sections exceeded)
	if( MSVC )
		target_compile_options( ${PROJECT_NAME} PRIVATE /bigobj )
	endif()

	# DSM to DTM uses the CSF ground filter. Its sources live in the qCSF plugin
	# folder and are compiled straight into this plugin (qCSF itself can be on or off).
	set( CSF_DIR ${CMAKE_CURRENT_LIST_DIR}/../qCSF )
	target_sources( ${PROJECT_NAME}
		PRIVATE
			${CSF_DIR}/src/CSF.cpp
			${CSF_DIR}/src/Cloth.cpp
			${CSF_DIR}/src/Cloud2CloudDist.cpp
			${CSF_DIR}/src/Particle.cpp
			${CSF_DIR}/src/Rasterization.cpp
	)
	target_include_directories( ${PROJECT_NAME}
		PRIVATE
			${CSF_DIR}/include
	)

	# "Make a 3D model" uses the Poisson reconstruction library that the qPoissonRecon plugin
	# builds (PLUGIN_STANDARD_QPOISSON_RECON on). Without it the operation says what to turn on.
	if( PLUGIN_STANDARD_QPOISSON_RECON )
		target_link_libraries( ${PROJECT_NAME} QPOISSON_RECON_LIB )
		target_compile_definitions( ${PROJECT_NAME} PRIVATE LCM_WITH_POISSON )
	endif()

	# The assistant talks to an HTTP API, so it needs Qt's network module.
	find_package( Qt6 COMPONENTS Network REQUIRED )
	target_link_libraries( ${PROJECT_NAME} Qt6::Network )

	# Esri File Geodatabase (.gdb) saving of the building outlines, through GDAL (a conda-forge "gdal" environment:
	# LCM_GDAL_ROOT is its folder, with Library\include, Library\lib, Library\bin). GDAL is loaded only when a GDB is
	# saved (delay-loaded from the "gdal" folder beside the application, where the install puts its DLLs and proj.db),
	# so the plugin loads without it. Unset: no GDB saving (the request says so).
	set( LCM_GDAL_ROOT "" CACHE PATH "GDAL for GDB saving: a conda-forge gdal environment (empty: none)" )
	if( LCM_GDAL_ROOT AND EXISTS "${LCM_GDAL_ROOT}/Library/lib/gdal.lib" )
		target_include_directories( ${PROJECT_NAME} PRIVATE "${LCM_GDAL_ROOT}/Library/include" )
		target_link_libraries( ${PROJECT_NAME} "${LCM_GDAL_ROOT}/Library/lib/gdal.lib" delayimp )
		target_link_options( ${PROJECT_NAME} PRIVATE "/DELAYLOAD:gdal.dll" )
		target_compile_definitions( ${PROJECT_NAME} PRIVATE LCM_WITH_GDAL )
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
	option( QANIQAI_HARNESS "Build the qAniqAI test harness (docs/dev/harness)" OFF )
	if( QANIQAI_HARNESS )
		include( ${CMAKE_CURRENT_LIST_DIR}/docs/dev/harness/harness.cmake )
	endif()
endif()

# pictures and videos of a scan (ccMediaTools): MP4 through Windows' Media Foundation
if( WIN32 AND TARGET QANIQAI_PLUGIN )
	target_link_libraries( QANIQAI_PLUGIN mfplat mfreadwrite mfuuid )
endif()
