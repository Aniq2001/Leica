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

	# The DSM to DTM routine lives in the Gemini AI Assistant plugin (qAniqAI). Its sources are compiled into this
	# plugin too, so both run exactly the same code - from the assistant's own list (LcmAiSources.cmake), so a file
	# added to the assistant comes here as well (this plugin's copy of the list fell behind and stopped linking)
	include( ${CMAKE_CURRENT_LIST_DIR}/../qAniqAI/LcmAiSources.cmake )
	lcm_add_ai_sources( ${PROJECT_NAME} )
endif()
