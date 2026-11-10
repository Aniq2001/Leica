LEPCC - Esri's Limited Error Point Cloud Compression - as used by the qAniqAI plugin's SLPK writer and reader
(src/ccSlpkIO.cpp): the points, colours and intensity of an I3S point cloud scene layer are LEPCC blobs, and this is
the code ArcGIS itself decodes them with.

Source: https://github.com/Esri/lepcc, commit 63a30e2a07cabadbad09e205e7189fb034e3431a (13 Aug 2022), copied 9 Nov 2026
unchanged: src/*.cpp, src/*.h and src/include/*.h, without Test_C_Api.cpp, the build files, the test data and the PDF.
Licence: Apache License 2.0 (LICENSE.TXT), with the patent grant for the LERC patent it builds on (NOTICE.TXT) - keep
both files with the code and in any copy of the program that is given out.

Built into the plugin by LcmAiSources.cmake (LEPCC_STATIC, warnings at /W1).
