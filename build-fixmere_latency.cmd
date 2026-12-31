@echo off
rem Builds Fixmere Latency for one architecture into build\Fixmere Latency\<arch>: FixmereLatency.exe (administrator, measures this PC),
rem FixmereLatency-preview.exe (asInvoker, replayed data) and fixtures. Usage: build-fixmere_latency.cmd X64^|X86 [check]
rem "check" also runs the read-only live check of the wake-up probe and kernel trace (needs administrator for the kernel part).
setlocal
cd /d "%~dp0"
set "ARCH=%~1"
if /i "%ARCH%"=="X64" (set "VCARCH=amd64") else if /i "%ARCH%"=="X86" (set "VCARCH=x86") else (exit /b 2)
call "%~dp0tools\vcvars.cmd" %VCARCH% >nul
if errorlevel 1 exit /b 1
set "OUT=build\Fixmere Latency\%ARCH%"
if not exist "%OUT%" mkdir "%OUT%"
call "%~dp0tools\release\build-identity.cmd" || exit /b 1
rc /nologo %FIXMERE_IDENTITY_RC% /I resources /D FIXMERE_APP_ICON=\"icons/latency.ico\" /D "FIXMERE_APP_NAME=\"Fixmere Latency\"" /fo "%OUT%\fixmere_latency.res" resources\app-icons.rc
if errorlevel 1 exit /b 1
cl /nologo /std:c++17 /utf-8 /EHsc /MT /W4 /WX /Fo"%OUT%\fixmere_latency_core-tests.obj" /Fe"%OUT%\fixmere_latency_core-tests.exe" tests\fixmere_latency_core_tests.cpp
if errorlevel 1 exit /b 1
"%OUT%\fixmere_latency_core-tests.exe"
if not "%errorlevel%"=="0" exit /b 1
cl /nologo /std:c++17 /utf-8 /EHsc /MT /W4 /WX /Fo"%OUT%\fixmere_latency_analysis-tests.obj" /Fe"%OUT%\fixmere_latency_analysis-tests.exe" tests\fixmere_latency_analysis_tests.cpp
if errorlevel 1 exit /b 1
"%OUT%\fixmere_latency_analysis-tests.exe"
if not "%errorlevel%"=="0" exit /b 1
cl /nologo /std:c++17 /utf-8 /EHsc /MT /W4 /WX /Fo"%OUT%\fixmere_latency_ui-tests.obj" /Fe"%OUT%\fixmere_latency_ui-tests.exe" tests\fixmere_latency_ui_tests.cpp /link /subsystem:console
if errorlevel 1 exit /b 1
"%OUT%\fixmere_latency_ui-tests.exe"
if not "%errorlevel%"=="0" exit /b 1
cl /nologo /std:c++17 /utf-8 /O1 /MT /EHsc /W4 /WX /Fo"%OUT%\fixmere_latency.obj" src\fixmere_latency.cpp "%OUT%\fixmere_latency.res" /link /dependentloadflag:0x800 /DELAYLOAD:wlanapi.dll delayimp.lib /subsystem:windows /dynamicbase /nxcompat /manifest:embed /manifestuac:"level='requireAdministrator' uiAccess='false'" /out:"%OUT%\FixmereLatency.exe"
if errorlevel 1 exit /b 1
cl /nologo /std:c++17 /utf-8 /O1 /MT /EHsc /W4 /WX /DFIXMERE_LATENCY_FORCE_PREVIEW /Fo"%OUT%\fixmere_latency-preview.obj" src\fixmere_latency.cpp "%OUT%\fixmere_latency.res" /link /subsystem:windows /dynamicbase /nxcompat /manifest:embed /manifestuac:"level='asInvoker' uiAccess='false'" /out:"%OUT%\FixmereLatency-preview.exe"
if errorlevel 1 exit /b 1
if /i not "%~2"=="check" exit /b 0
cl /nologo /std:c++17 /utf-8 /EHsc /MT /W4 /WX /Fo"%OUT%\fixmere_latency-trace-check.obj" /Fe"%OUT%\fixmere_latency-trace-check.exe" tests\fixmere_latency_trace_check.cpp
if errorlevel 1 exit /b 1
"%OUT%\fixmere_latency-trace-check.exe"
exit /b %errorlevel%
