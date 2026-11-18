@echo off
rem Runs the qAniqAI test harness (see harness.cpp) on the plugin as built in this source tree (build\...\qAniqAI\Release),
rem with nothing of the installed program (18 Nov 2026: started with C:\CloudCompare\CloudCompare on the PATH, or from that
rem folder, the harness loaded its Qt and libraries and locked them during an install): CloudCompare's libraries and the
rem file plugins (LAS, E57...) of the same build folder, laszip3.dll from vcpkg, Qt from C:\Qt, then Windows. It starts in
rem the harness's own folder (the folder a program starts in is searched for DLLs before the PATH), so give full paths.
rem Example:
rem   run_harness.cmd --open "%USERPROFILE%\Downloads\Office_TSS.bin" --run "{\"operation\":\"building_outlines\",\"mode\":\"buildings\"}" --tree
setlocal
set "SRC=%~dp0..\..\..\..\..\..\.."
for %%I in ("%SRC%") do set "SRC=%%~fI"
set "B=%SRC%\build"
set "H=%B%\plugins\core\Standard\qAniqAI\Release"
set "QTDIR=C:\Qt\6.11.2\msvc2022_64"
if not exist "%H%\QANIQAI_HARNESS.exe" (echo No harness built in %H% ^(cmake -DQANIQAI_HARNESS=ON, target QANIQAI_HARNESS^) & exit /b 2)
if not exist "%QTDIR%\plugins\platforms\qoffscreen.dll" (echo Qt's platform plugins are not in %QTDIR%\plugins - refused ^(a message box would show^) & exit /b 3)
set "L=%B%\libs"
set "PATH=%H%;%L%\qCC_db\extern\CCCoreLib\Release;%L%\qCC_db\Release;%L%\qCC_io\Release;%L%\CCPluginAPI\Release;%L%\CCFbo\Release;%L%\qCC_glWindow\Release;%QTDIR%\bin;C:\vcpkg\installed\x64-windows\bin;%SystemRoot%\System32;%SystemRoot%;%SystemRoot%\System32\Wbem"
set "QT_PLUGIN_PATH=%QTDIR%\plugins"
set "QT_QPA_PLATFORM=offscreen"
set "QT_QPA_FONTDIR=%SystemRoot%\Fonts"
set "IO="
for %%P in (qCoreIO qLASIO qE57IO qAdditionalIO qCSVMatrixIO) do if exist "%B%\plugins\core\IO\%%P\Release" call set "IO=%%IO%% --io "%B%\plugins\core\IO\%%P\Release""
cd /d "%H%"
"%H%\QANIQAI_HARNESS.exe" %IO% %*
