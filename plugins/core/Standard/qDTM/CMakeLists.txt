option( PLUGIN_STANDARD_QDTM "Install qDTM plugin" OFF )

if( PLUGIN_STANDARD_QDTM )
	project( QDTM_PLUGIN )

	AddPlugin( NAME ${PROJECT_NAME} )

	target_sources( ${PROJECT_NAME}
		PRIVATE
			${CMAKE_CURRENT_LIST_DIR}/include/qDTM.h
			${CMAKE_CURRENT_LIST_DIR}/include/ccDTMDlg.h
			${CMAKE_CURRENT_LIST_DIR}/src/qDTM.cpp
			${CMAKE_CURRENT_LIST_DIR}/src/ccDTMDlg.cpp
	)

	target_include_directories( ${PROJECT_NAME}
		PRIVATE
			${CMAKE_CURRENT_LIST_DIR}/include
	)
endif()
