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
			${CMAKE_CURRENT_LIST_DIR}/src/qAniqAI.cpp
			${CMAKE_CURRENT_LIST_DIR}/src/ccAniqAIDlg.cpp
			${CMAKE_CURRENT_LIST_DIR}/src/ccBuildingOutlines.cpp
			${CMAKE_CURRENT_LIST_DIR}/src/ccTerrainTools.cpp
			${CMAKE_CURRENT_LIST_DIR}/src/ccModelTools.cpp
			${CMAKE_CURRENT_LIST_DIR}/src/ccSurveyTools.cpp
			${CMAKE_CURRENT_LIST_DIR}/src/ccRasterIO.cpp
			${CMAKE_CURRENT_LIST_DIR}/src/ccMediaTools.cpp
			${CMAKE_CURRENT_LIST_DIR}/src/ccStepReport.cpp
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
