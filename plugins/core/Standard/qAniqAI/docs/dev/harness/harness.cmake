# The assistant's test harness (harness.cpp): a console program that loads the plugin DLL built next to it,
# opens a scan and runs operations or typed requests on it without the application's window, printing the
# reports and the DB tree. Included by the plugin's CMakeLists only with -DQANIQAI_HARNESS=ON.
add_executable( QANIQAI_HARNESS ${CMAKE_CURRENT_LIST_DIR}/harness.cpp )
target_link_libraries( QANIQAI_HARNESS
	CCCoreLib
	CCPluginAPI
	CCPluginStub
	QCC_DB_LIB
	QCC_IO_LIB
)
find_package( Qt6 COMPONENTS Widgets REQUIRED )
target_link_libraries( QANIQAI_HARNESS Qt6::Widgets )
add_dependencies( QANIQAI_HARNESS QANIQAI_PLUGIN )
