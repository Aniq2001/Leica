# The assistant's code and what it needs, for every plugin that compiles it: the qAniqAI plugin itself and the DSM to DTM
# plugin (qDsmToDtm compiles the same sources, so both run exactly the same code). One list for both: qDsmToDtm kept its
# own copy, which fell behind when ccPictureAI, ccGltfIO, ccGisIO, ccRasterFilter and ccBuildingModel came in - building
# the whole solution in Visual Studio then stopped at QDSMTODTM_PLUGIN with 6 unresolved externals (27 Oct 2026).
# A new source file of the assistant goes in this list only.
set( LCM_AI_DIR ${CMAKE_CURRENT_LIST_DIR} )
# GDAL for GDB saving (see the qAniqAI CMakeLists)
set( LCM_GDAL_ROOT "" CACHE PATH "GDAL for GDB saving: a conda-forge gdal environment (empty: none)" )
# the edition (LCM_EDITION dev / user) and the dongle check
include( ${CMAKE_SOURCE_DIR}/leica/licence/LcmLicence.cmake )
# the shared AI folder (Leica's and PostTerra's one AI script) built in, for PCs without one
include( ${CMAKE_CURRENT_LIST_DIR}/LcmSharedAi.cmake )

function( lcm_add_ai_sources target )
	# Tripo (3D models from photos by Tripo's AI) and Credits and tokens (the window, the token count): the developer
	# edition only - the user edition has none of either (the user, 4 Nov)
	# LCM_USER_KEYS: the user edition keeps its AI keys apart from the developer edition's (ccAiProvider.cpp, KeySetting) - on a
	# PC with both, the user edition never takes the developer's key (Aniq, 27 Nov 2026)
	if( LCM_EDITION STREQUAL "user" )
		target_compile_definitions( ${target} PRIVATE LCM_WITH_TRIPO=0 LCM_WITH_USAGE=0 LCM_WITH_VISION=0 LCM_USER_KEYS=1 )
	else()
		# (and the vision openings TRIAL - SAM 2 by the shared cmvision step, run on this PC: "vision_openings", off by default;
		# 25 Nov 2026)
		target_compile_definitions( ${target} PRIVATE LCM_WITH_TRIPO=1 LCM_WITH_USAGE=1 LCM_WITH_VISION=1 )
		target_sources( ${target}
			PRIVATE
				${LCM_AI_DIR}/include/ccTripo.h ${LCM_AI_DIR}/src/ccTripo.cpp
				${LCM_AI_DIR}/include/ccAiUsage.h ${LCM_AI_DIR}/src/ccAiUsage.cpp
				${LCM_AI_DIR}/include/ccVisionOpenings.h ${LCM_AI_DIR}/src/ccVisionOpenings.cpp
		)
	endif()
	# the licence dongle (user edition): the plugin checks it too, for when it is copied into another program
	lcm_add_licence( ${target} )

	target_sources( ${target}
		PRIVATE
			${LCM_AI_DIR}/include/ccAniqAIDlg.h
			${LCM_AI_DIR}/include/ccBuildingOutlines.h
			${LCM_AI_DIR}/include/ccWallPlanes.h
			${LCM_AI_DIR}/include/ccWallsFirst.h
			${LCM_AI_DIR}/include/ccTowerFit.h
			${LCM_AI_DIR}/include/ccLineSeen.h
			${LCM_AI_DIR}/include/ccRoofCheck.h
			${LCM_AI_DIR}/include/ccStraightSides.h
			${LCM_AI_DIR}/include/ccRoofFaces.h
			${LCM_AI_DIR}/include/ccOverlay.h
			${LCM_AI_DIR}/include/ccTerrainTools.h
			${LCM_AI_DIR}/include/ccModelTools.h
			${LCM_AI_DIR}/include/ccSurveyTools.h
			${LCM_AI_DIR}/include/ccFloorPlanSheet.h
			${LCM_AI_DIR}/include/ccChatStyles.h
			${LCM_AI_DIR}/include/ccAiLauncher.h
			${LCM_AI_DIR}/include/ccRasterIO.h
			${LCM_AI_DIR}/include/ccMediaTools.h
			${LCM_AI_DIR}/include/ccStepReport.h
			${LCM_AI_DIR}/include/ccGdbWriter.h
			${LCM_AI_DIR}/include/ccIfcWriter.h
			${LCM_AI_DIR}/include/ccAiTheme.h
			${LCM_AI_DIR}/include/ccSpellCheck.h
			${LCM_AI_DIR}/include/ccGltfIO.h
			${LCM_AI_DIR}/include/ccPictureAI.h
			${LCM_AI_DIR}/include/ccGisIO.h
			${LCM_AI_DIR}/include/ccRasterFilter.h
			${LCM_AI_DIR}/include/ccModelPreview.h
			${LCM_AI_DIR}/include/ccMapCheck.h
			${LCM_AI_DIR}/include/ccAiProvider.h
			${LCM_AI_DIR}/include/ccMeasure.h
			${LCM_AI_DIR}/include/ccLineReview.h
			${LCM_AI_DIR}/src/ccLineReview.cpp
			${LCM_AI_DIR}/include/ccCadEngine.h
			${LCM_AI_DIR}/src/ccCadEngine.cpp
			${LCM_AI_DIR}/include/ccCadEdit.h
			${LCM_AI_DIR}/src/ccCadEdit.cpp
			# how a request's words are read without the AI: the word lists the recognisers share (AI plan step 2)
			${LCM_AI_DIR}/include/ccUnderstand.h
			${LCM_AI_DIR}/src/ccUnderstand.cpp
			# what is done to an AI reply and to what is sent: leaked reasoning, "no money left", no file paths, the mock AI
			# (AI plan step 3)
			${LCM_AI_DIR}/include/ccAiReply.h
			${LCM_AI_DIR}/src/ccAiReply.cpp
			# the shared AI folder read, checked and translated (Leica's operations and their keys: data/leica_jobs.tsv)
			${LCM_AI_DIR}/include/ccSharedAI.h
			${LCM_AI_DIR}/src/ccSharedAI.cpp
			${LCM_AI_DIR}/data/lcm_ai_data.qrc
			${LCM_AI_DIR}/src/ccAniqAIDlg.cpp
			${LCM_AI_DIR}/src/ccBuildingOutlines.cpp
			${LCM_AI_DIR}/src/ccWallPlanes.cpp
			${LCM_AI_DIR}/src/ccWallsFirst.cpp
			${LCM_AI_DIR}/src/ccTowerFit.cpp
			${LCM_AI_DIR}/src/ccLineSeen.cpp
			${LCM_AI_DIR}/src/ccRoofCheck.cpp
			${LCM_AI_DIR}/src/ccStraightSides.cpp
			${LCM_AI_DIR}/src/ccRoofFaces.cpp
			${LCM_AI_DIR}/src/ccOverlay.cpp
			${LCM_AI_DIR}/src/ccTerrainTools.cpp
			${LCM_AI_DIR}/src/ccModelTools.cpp
			${LCM_AI_DIR}/src/ccSurveyTools.cpp
			${LCM_AI_DIR}/src/ccFloorPlanSheet.cpp
			${LCM_AI_DIR}/src/ccChatStyles.cpp
			${LCM_AI_DIR}/src/ccAiLauncher.cpp
			${LCM_AI_DIR}/src/ccRasterIO.cpp
			${LCM_AI_DIR}/src/ccMediaTools.cpp
			${LCM_AI_DIR}/src/ccStepReport.cpp
			${LCM_AI_DIR}/src/ccGdbWriter.cpp
			${LCM_AI_DIR}/src/ccIfcWriter.cpp
			${LCM_AI_DIR}/src/ccAiTheme.cpp
			${LCM_AI_DIR}/src/ccSpellCheck.cpp
			${LCM_AI_DIR}/src/ccGltfIO.cpp
			${LCM_AI_DIR}/src/ccPictureAI.cpp
			${LCM_AI_DIR}/src/ccBuildingModel.cpp
			${LCM_AI_DIR}/src/ccGisIO.cpp
			${LCM_AI_DIR}/src/ccRasterFilter.cpp
			${LCM_AI_DIR}/src/ccModelPreview.cpp
			${LCM_AI_DIR}/src/ccMapCheck.cpp
			${LCM_AI_DIR}/src/ccAiProvider.cpp
			${LCM_AI_DIR}/src/ccMeasure.cpp
			${LCM_AI_DIR}/include/ccSlpkIO.h
			${LCM_AI_DIR}/src/ccSlpkIO.cpp
			${LCM_AI_DIR}/include/ccTilesIO.h
			${LCM_AI_DIR}/src/ccTilesIO.cpp
			# (the EGM96 geoid for 3D Tiles' heights, compiled in: data/EGM96_README.txt)
			${LCM_AI_DIR}/data/lcm_geodata.qrc
	)
	target_include_directories( ${target} PRIVATE ${LCM_AI_DIR}/include )
	# Leica's own built-in AI rules (the instructions sent to the AI and the built-in examples) are kept in Python since
	# 21 Nov 2026: ai/leica_ai_script.py writes the C++ header leica_ai_script.h that ccAniqAIDlg.cpp includes. Made at
	# configure time, and again - a plain build re-runs the configure - whenever the .py changes; the header is only
	# rewritten when its text changes, so an unchanged rule set does not recompile the plugin.
	set( lcm_ai_script "${LCM_AI_DIR}/ai/leica_ai_script.py" )
	set_property( DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${lcm_ai_script}" )
	find_package( Python3 COMPONENTS Interpreter QUIET )
	if( NOT Python3_Interpreter_FOUND )
		message( FATAL_ERROR "Python 3 is needed to build Leica's AI rules (${lcm_ai_script}): install Python 3 and configure again" )
	endif()
	set( lcm_ai_script_dir "${CMAKE_CURRENT_BINARY_DIR}/lcm_ai_script" )
	execute_process( COMMAND "${Python3_EXECUTABLE}" -I "${lcm_ai_script}" header "${lcm_ai_script_dir}/leica_ai_script.h"
	                 RESULT_VARIABLE made OUTPUT_VARIABLE said ERROR_VARIABLE said )
	if( NOT made EQUAL 0 )
		message( FATAL_ERROR "Leica's AI rules: ${lcm_ai_script} failed: ${said}" )
	endif()
	string( STRIP "${said}" said )
	message( STATUS "Leica's AI rules: ${said} (from ai/leica_ai_script.py)" )
	target_include_directories( ${target} PRIVATE "${lcm_ai_script_dir}" )
	lcm_embed_shared_ai( ${target} )
	# the edition's version (LCM_VERSION, LcmLicence.cmake: the developer edition 2.16, the user edition 2.14), written in
	# the header of the IFC files
	set_source_files_properties( ${LCM_AI_DIR}/src/ccIfcWriter.cpp PROPERTIES COMPILE_DEFINITIONS "LCM_VERSION=\"${LCM_VERSION}\"" )

	# Esri scene layer packages (ccSlpkIO): the points are compressed with Esri's own LEPCC (extern/lepcc, Apache 2.0 -
	# github.com/Esri/lepcc; its LICENSE.TXT and NOTICE.TXT are beside it), the code ArcGIS decodes them with
	set( LEPCC_DIR ${LCM_AI_DIR}/extern/lepcc/src )
	set( LEPCC_SOURCES
		${LEPCC_DIR}/BitMask.cpp ${LEPCC_DIR}/BitStuffer2.cpp ${LEPCC_DIR}/ClusterRGB.cpp ${LEPCC_DIR}/Common.cpp
		${LEPCC_DIR}/FlagBytes.cpp ${LEPCC_DIR}/Huffman.cpp ${LEPCC_DIR}/Intensity.cpp ${LEPCC_DIR}/LEPCC.cpp
		${LEPCC_DIR}/lepcc_c_api_impl.cpp
	)
	target_sources( ${target} PRIVATE ${LEPCC_SOURCES} )
	target_include_directories( ${target} PRIVATE ${LEPCC_DIR} )
	target_compile_definitions( ${target} PRIVATE LEPCC_STATIC )
	if( MSVC )
		set_source_files_properties( ${LEPCC_SOURCES} PROPERTIES COMPILE_OPTIONS "/W1" )
	endif()
	# ccAniqAIDlg.cpp has outgrown the default object file format (MSVC error C1128: number of sections exceeded)
	if( MSVC )
		target_compile_options( ${target} PRIVATE /bigobj )
	endif()

	# DSM to DTM uses the CSF ground filter. Its sources live in the qCSF plugin folder and are compiled straight in
	# (qCSF itself can be on or off)
	set( CSF_DIR ${LCM_AI_DIR}/../qCSF )
	target_sources( ${target}
		PRIVATE
			${CSF_DIR}/src/CSF.cpp
			${CSF_DIR}/src/Cloth.cpp
			${CSF_DIR}/src/Cloud2CloudDist.cpp
			${CSF_DIR}/src/Particle.cpp
			${CSF_DIR}/src/Rasterization.cpp
	)
	target_include_directories( ${target} PRIVATE ${CSF_DIR}/include )

	# "Make a 3D model" uses the Poisson reconstruction library that the qPoissonRecon plugin builds
	# (PLUGIN_STANDARD_QPOISSON_RECON on). Without it the operation says what to turn on.
	if( PLUGIN_STANDARD_QPOISSON_RECON )
		target_link_libraries( ${target} QPOISSON_RECON_LIB )
		target_compile_definitions( ${target} PRIVATE LCM_WITH_POISSON )
	endif()

	# The assistant talks to an HTTP API, so it needs Qt's network module.
	find_package( Qt6 COMPONENTS Network REQUIRED )
	target_link_libraries( ${target} Qt6::Network )

	# Esri File Geodatabase (.gdb) saving, through GDAL (LCM_GDAL_ROOT: see the qAniqAI CMakeLists), delay-loaded
	if( LCM_GDAL_ROOT AND EXISTS "${LCM_GDAL_ROOT}/Library/lib/gdal.lib" )
		target_include_directories( ${target} PRIVATE "${LCM_GDAL_ROOT}/Library/include" )
		target_link_libraries( ${target} "${LCM_GDAL_ROOT}/Library/lib/gdal.lib" delayimp )
		target_link_options( ${target} PRIVATE "/DELAYLOAD:gdal.dll" )
		target_compile_definitions( ${target} PRIVATE LCM_WITH_GDAL )
	endif()

	# pictures and videos of a scan (ccMediaTools): MP4 through Windows' Media Foundation
	if( WIN32 )
		target_link_libraries( ${target} mfplat mfreadwrite mfuuid )
	endif()
endfunction()
