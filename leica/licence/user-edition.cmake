# Initial cache for the user edition's build folder (the dongle one, no Tripo) - the same options as build\:
#   cmake -S . -B build_user -G "Visual Studio 17 2022" -A x64 -C leica/licence/user-edition.cmake
# Then make_setups.ps1 (next to this file) builds it and makes both installers.
set( LCM_EDITION "user" CACHE STRING "" )
set( CMAKE_INSTALL_PREFIX "C:/CloudCompare/UserEdition" CACHE PATH "" )
set( CMAKE_PREFIX_PATH "C:/Qt/6.11.2/msvc2022_64" CACHE STRING "" )
set( Qt6_DIR "C:/Qt/6.11.2/msvc2022_64/lib/cmake/Qt6" CACHE PATH "" )
set( EIGEN_ROOT_DIR "C:/vcpkg/installed/x64-windows/include/eigen3" CACHE PATH "" )
set( LASZIP_DLL "C:/vcpkg/installed/x64-windows/bin/laszip3.dll" CACHE FILEPATH "" )
set( LASZIP_INCLUDE_DIR "C:/vcpkg/installed/x64-windows/include" CACHE PATH "" )
set( LASZIP_LIBRARY "C:/vcpkg/installed/x64-windows/lib/laszip3.lib" CACHE FILEPATH "" )
set( LCM_GDAL_ROOT "C:/cc-git/deps/gdal-env" CACHE PATH "" )
# (E57: Xerces-C)
set( XercesC_DIR "C:/cc-git/deps/xerces/cmake" CACHE PATH "" )
set( XercesC_INCLUDE_DIR "C:/cc-git/deps/xerces/include" CACHE PATH "" )
set( XercesC_LIBRARY "C:/cc-git/deps/xerces/lib/xerces-c_3.lib" CACHE FILEPATH "" )

set( BUILD_TESTING OFF CACHE BOOL "" )
set( CCCORELIB_SHARED ON CACHE BOOL "" )
set( CCCORELIB_USE_CGAL OFF CACHE BOOL "" )
set( CCCORELIB_USE_QT_CONCURRENT ON CACHE BOOL "" )
set( CCCORELIB_USE_TBB OFF CACHE BOOL "" )
set( CC_USE_EIGEN OFF CACHE BOOL "" )
set( OPTION_BUILD_CCVIEWER OFF CACHE BOOL "" ) # (no second program in the user edition)
set( OPTION_MP_BUILD ON CACHE BOOL "" )
set( OPTION_USE_DXF_LIB ON CACHE BOOL "" )
set( OPTION_USE_GDAL OFF CACHE BOOL "" )
set( OPTION_USE_SHAPE_LIB ON CACHE BOOL "" )
set( QANIQAI_HARNESS OFF CACHE BOOL "" )
set( COMPILE_QMPLANE_PLUGIN_TESTS OFF CACHE BOOL "" )

foreach( p GL_QEDL GL_QSSAO IO_QADDITIONAL IO_QCORE IO_QCSV_MATRIX IO_QE57 IO_QLAS STANDARD_QANIQAI STANDARD_QBATCH STANDARD_QCANUPO
           STANDARD_QCLOUDLAYERS STANDARD_QCOLORIMETRIC_SEGMENTER STANDARD_QCSF STANDARD_QDSMTODTM STANDARD_QLAYOUT
           STANDARD_QMPLANE STANDARD_QPOISSON_RECON STANDARD_QTREEISO STANDARD_QVOXFALL )
	set( PLUGIN_${p} ON CACHE BOOL "" )
endforeach()
# (switched off at the boss's request, as in build\ - except STANDARD_QM3C2, which build\ (the developer edition, never given to
# anyone) has ON since 27 Nov 2026 on Aniq's choice; the user edition keeps it off as the boss asked)
foreach( p EXAMPLE_GL EXAMPLE_IO EXAMPLE_STANDARD IO_QDRACO IO_QFBX IO_QLAS_FWF IO_QPDAL IO_QPHOTOSCAN IO_QRDB IO_QSTEP
           STANDARD_QANIMATION STANDARD_QBROOM STANDARD_QCOMPASS STANDARD_QCORK STANDARD_QDTM STANDARD_QFACETS
           STANDARD_QHOUGH_NORMALS STANDARD_QHPR STANDARD_QJSONRPC STANDARD_QMESH_BOOLEAN STANDARD_QPCL STANDARD_QPCV
           STANDARD_QRANSAC_SD STANDARD_QSRA G3POINT STANDARD_3DFIN STANDARD_3DMASC STANDARD_QM3C2 )
	set( PLUGIN_${p} OFF CACHE BOOL "" )
endforeach()
