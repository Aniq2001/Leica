option( PLUGIN_STANDARD_QLAYOUT "Install qLayout plugin" OFF )

if( PLUGIN_STANDARD_QLAYOUT )
	project( QLAYOUT_PLUGIN )

	AddPlugin( NAME ${PROJECT_NAME} )

	target_sources( ${PROJECT_NAME}
		PRIVATE
			${CMAKE_CURRENT_LIST_DIR}/include/qLayout.h
			${CMAKE_CURRENT_LIST_DIR}/include/ccLayoutDlg.h
			${CMAKE_CURRENT_LIST_DIR}/src/qLayout.cpp
			${CMAKE_CURRENT_LIST_DIR}/src/ccLayoutDlg.cpp
	)

	target_include_directories( ${PROJECT_NAME}
		PRIVATE
			${CMAKE_CURRENT_LIST_DIR}/include
	)
endif()
