option( PLUGIN_STANDARD_QDSMTODTM "Install DSM to DTM plugin" OFF )

if( PLUGIN_STANDARD_QDSMTODTM )
	project( QDSMTODTM_PLUGIN )

	AddPlugin( NAME ${PROJECT_NAME} )

	target_sources( ${PROJECT_NAME}
		PRIVATE
			${CMAKE_CURRENT_LIST_DIR}/include/qDsmToDtm.h
			${CMAKE_CURRENT_LIST_DIR}/src/qDsmToDtm.cpp
	)

	target_include_directories( ${PROJECT_NAME}
		PRIVATE
			${CMAKE_CURRENT_LIST_DIR}/include
	)

	# The DSM to DTM routine lives in the Gemini AI Assistant plugin (qAniqAI). Its
	# sources are compiled into this plugin too, so both run exactly the same code.
	set( AI_DIR ${CMAKE_CURRENT_LIST_DIR}/../qAniqAI )
	target_sources( ${PROJECT_NAME}
		PRIVATE
			${AI_DIR}/include/ccAniqAIDlg.h
			${AI_DIR}/include/ccBuildingOutlines.h
			${AI_DIR}/include/ccTerrainTools.h
			${AI_DIR}/include/ccModelTools.h
			${AI_DIR}/include/ccSurveyTools.h
			${AI_DIR}/include/ccRasterIO.h
			${AI_DIR}/include/ccMediaTools.h
			${AI_DIR}/include/ccStepReport.h
			${AI_DIR}/include/ccGdbWriter.h
			${AI_DIR}/include/ccAiTheme.h
			${AI_DIR}/include/ccSpellCheck.h
			${AI_DIR}/src/ccAniqAIDlg.cpp
			${AI_DIR}/src/ccBuildingOutlines.cpp
			${AI_DIR}/src/ccTerrainTools.cpp
			${AI_DIR}/src/ccModelTools.cpp
			${AI_DIR}/src/ccSurveyTools.cpp
			${AI_DIR}/src/ccRasterIO.cpp
			${AI_DIR}/src/ccMediaTools.cpp
			${AI_DIR}/src/ccStepReport.cpp
			${AI_DIR}/src/ccGdbWriter.cpp
			${AI_DIR}/src/ccAiTheme.cpp
			${AI_DIR}/src/ccSpellCheck.cpp
	)
	target_include_directories( ${PROJECT_NAME}
		PRIVATE
			${AI_DIR}/include
	)

	# ...and the CSF ground filter the routine uses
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

	find_package( Qt6 COMPONENTS Network REQUIRED )
	target_link_libraries( ${PROJECT_NAME} Qt6::Network )
endif()

# it compiles the assistant's ccAniqAIDlg.cpp too, which needs /bigobj with MSVC (error C1128)
if( MSVC AND TARGET QDSMTODTM_PLUGIN )
	target_compile_options( QDSMTODTM_PLUGIN PRIVATE /bigobj )
endif()

# pictures and videos of a scan (ccMediaTools): MP4 through Windows' Media Foundation
if( WIN32 AND TARGET QDSMTODTM_PLUGIN )
	target_link_libraries( QDSMTODTM_PLUGIN mfplat mfreadwrite mfuuid )
endif()
