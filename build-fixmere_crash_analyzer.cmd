@echo off
rem Builds Fixmere Crash Analyzer for one architecture into build\Fixmere Crash Analyzer\<arch>: FixmereCrashAnalyzer.exe (administrator: crash dumps are
rem readable by administrators) and FixmereCrashAnalyzer-preview.exe (asInvoker, same reading with this user's rights), after the
rem core tests. Usage: build-fixmere_crash_analyzer.cmd X64^|X86 [local]   "local" also prints what it reads from this PC's own dumps.
setlocal
cd /d "%~dp0"
set "ARCH=%~1"
if /i "%ARCH%"=="X64" (set "VCARCH=amd64") else if /i "%ARCH%"=="X86" (set "VCARCH=x86") else (exit /b 2)
call "%~dp0tools\vcvars.cmd" %VCARCH% >nul
if not "%errorlevel%"=="0" exit /b 1
set "OUT=build\Fixmere Crash Analyzer\%ARCH%"
if not exist "%OUT%" mkdir "%OUT%"
call "%~dp0tools\release\build-identity.cmd" || exit /b 1
rc /nologo %FIXMERE_IDENTITY_RC% /I resources /D FIXMERE_APP_ICON=\"icons/crash.ico\" /D "FIXMERE_APP_NAME=\"Fixmere Crash Analyzer\"" /fo "%OUT%\fixmere_crash_analyzer.res" resources\app-icons.rc
if errorlevel 1 exit /b 1
cl /nologo /std:c++17 /utf-8 /EHsc /MT /W4 /WX /Fo"%OUT%\fixmere_crash_analyzer_core-tests.obj" /Fe"%OUT%\fixmere_crash_analyzer_core-tests.exe" tests\fixmere_crash_analyzer_core_tests.cpp
if errorlevel 1 exit /b 1
"%OUT%\fixmere_crash_analyzer_core-tests.exe"
if not "%errorlevel%"=="0" exit /b 1
cl /nologo /std:c++17 /utf-8 /O1 /MT /EHsc /W4 /WX /Fo"%OUT%\fixmere_crash_analyzer.obj" src\fixmere_crash_analyzer.cpp "%OUT%\fixmere_crash_analyzer.res" /link /dependentloadflag:0x800 /DELAYLOAD:wevtapi.dll delayimp.lib /subsystem:windows /dynamicbase /nxcompat /manifest:embed /manifestuac:"level='requireAdministrator' uiAccess='false'" /out:"%OUT%\FixmereCrashAnalyzer.exe"
if errorlevel 1 exit /b 1
cl /nologo /std:c++17 /utf-8 /O1 /MT /EHsc /W4 /WX /DFIXMERE_CRASH_ANALYZER_PREVIEW /Fo"%OUT%\fixmere_crash_analyzer-preview.obj" src\fixmere_crash_analyzer.cpp "%OUT%\fixmere_crash_analyzer.res" /link /DELAYLOAD:wevtapi.dll delayimp.lib /subsystem:windows /dynamicbase /nxcompat /manifest:embed /manifestuac:"level='asInvoker' uiAccess='false'" /out:"%OUT%\FixmereCrashAnalyzer-preview.exe"
if errorlevel 1 exit /b 1
if /i not "%~2"=="local" exit /b 0
cl /nologo /std:c++17 /utf-8 /EHsc /MT /W4 /WX /Fo"%OUT%\fixmere_crash_analyzer-local.obj" /Fe"%OUT%\fixmere_crash_analyzer-local-check.exe" tests\fixmere_crash_analyzer_local_check.cpp
if errorlevel 1 exit /b 1
"%OUT%\fixmere_crash_analyzer-local-check.exe"
exit /b %errorlevel%
