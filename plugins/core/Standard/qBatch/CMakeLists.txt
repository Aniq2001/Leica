option( PLUGIN_STANDARD_QBATCH "Install qBatch plugin" OFF )

if( PLUGIN_STANDARD_QBATCH )
	project( QBATCH_PLUGIN )

	AddPlugin( NAME ${PROJECT_NAME} )

	target_sources( ${PROJECT_NAME}
		PRIVATE
			${CMAKE_CURRENT_LIST_DIR}/include/qBatch.h
			${CMAKE_CURRENT_LIST_DIR}/include/ccBatchDlg.h
			${CMAKE_CURRENT_LIST_DIR}/src/qBatch.cpp
			${CMAKE_CURRENT_LIST_DIR}/src/ccBatchDlg.cpp
	)

	target_include_directories( ${PROJECT_NAME}
		PRIVATE
			${CMAKE_CURRENT_LIST_DIR}/include
	)
endif()
