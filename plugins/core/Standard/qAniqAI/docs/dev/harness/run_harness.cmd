@echo off
rem Runs the qAniqAI test harness (see harness.cpp) on the plugin as built (build\...\qAniqAI\Release):
rem Qt and CloudCompare's libraries and file plugins from the installed application, Qt's offscreen
rem platform from the Qt the build used. Example:
rem   run_harness.cmd --open "%USERPROFILE%\Downloads\Office_TSS.bin" --run "{\"operation\":\"building_outlines\",\"mode\":\"buildings\"}" --tree
setlocal
set "LCM=C:\CloudCompare\CloudCompare"
set "QTDIR=C:\Qt\6.11.2\msvc2022_64"
set "PATH=%LCM%;%QTDIR%\bin;%PATH%"
set "QT_PLUGIN_PATH=%QTDIR%\plugins"
"C:\cc-git\CloudCompare\build\plugins\core\Standard\qAniqAI\Release\QANIQAI_HARNESS.exe" --io "%LCM%\plugins" %*
