@echo off
rem Builds Fixmere Sensors for one architecture into build\Fixmere Sensors\<arch>: FixmereSensors.exe (administrator: drive health logs
rem and PawnIO need it) and FixmereSensors-preview.exe (asInvoker: what this user can read), after the core tests.
rem Usage: build-fixmere_sensors.cmd X64^|X86 [output-directory]
setlocal
cd /d "%~dp0"
set "ARCH=%~1"
if /i "%ARCH%"=="X64" (set "VCARCH=amd64") else if /i "%ARCH%"=="X86" (set "VCARCH=x86") else (exit /b 2)
call "%~dp0tools\vcvars.cmd" %VCARCH% >nul
if not "%errorlevel%"=="0" exit /b 1
set "OUT=build\Fixmere Sensors\%ARCH%"
if not "%~2"=="" set "OUT=%~2"
if not exist "%OUT%" mkdir "%OUT%"
call "%~dp0tools\release\build-identity.cmd" || exit /b 1
rc /nologo %FIXMERE_IDENTITY_RC% /I resources /D FIXMERE_APP_ICON=\"icons/sensors.ico\" /D "FIXMERE_APP_NAME=\"Fixmere Sensors\"" /fo "%OUT%\fixmere_sensors.res" resources\app-icons.rc
if errorlevel 1 exit /b 1
cl /nologo /std:c++17 /utf-8 /EHsc /MT /W4 /WX /Fo"%OUT%\fixmere_sensors_core-tests.obj" /Fe"%OUT%\fixmere_sensors_core-tests.exe" tests\fixmere_sensors_core_tests.cpp
if errorlevel 1 exit /b 1
"%OUT%\fixmere_sensors_core-tests.exe"
if not "%errorlevel%"=="0" exit /b 1
cl /nologo /std:c++17 /utf-8 /EHsc /MT /W4 /WX /Fo"%OUT%\fixmere_sensors_board-tests.obj" /Fe"%OUT%\fixmere_sensors_board-tests.exe" tests\fixmere_sensors_board_tests.cpp
if errorlevel 1 exit /b 1
"%OUT%\fixmere_sensors_board-tests.exe"
if not "%errorlevel%"=="0" exit /b 1
cl /nologo /std:c++17 /utf-8 /EHsc /MT /W4 /WX /Fo"%OUT%\astra-nice-board-tests.obj" /Fe"%OUT%\astra-nice-board-tests.exe" tests\astra_nice_board_tests.cpp
if errorlevel 1 exit /b 1
"%OUT%\astra-nice-board-tests.exe" || exit /b 1
cl /nologo /std:c++17 /utf-8 /EHsc /MT /W4 /WX /Fo"%OUT%\fixmere_sensors_memory_retry-tests.obj" /Fe"%OUT%\fixmere_sensors_memory_retry-tests.exe" tests\fixmere_sensors_memory_retry_tests.cpp
if errorlevel 1 exit /b 1
"%OUT%\fixmere_sensors_memory_retry-tests.exe"
if not "%errorlevel%"=="0" exit /b 1
cl /nologo /std:c++17 /utf-8 /O1 /MT /EHsc /W4 /WX /Fo"%OUT%\fixmere_sensors.obj" src\fixmere_sensors.cpp "%OUT%\fixmere_sensors.res" /link /dependentloadflag:0x800 /delayload:pdh.dll /delayload:dxgi.dll delayimp.lib /subsystem:windows /dynamicbase /nxcompat /manifest:embed /manifestuac:"level='requireAdministrator' uiAccess='false'" /out:"%OUT%\FixmereSensors.exe"
if errorlevel 1 exit /b 1
cl /nologo /std:c++17 /utf-8 /O1 /MT /EHsc /W4 /WX /DFIXMERE_SENSORS_PREVIEW /Fo"%OUT%\fixmere_sensors-preview.obj" src\fixmere_sensors.cpp "%OUT%\fixmere_sensors.res" /link /delayload:pdh.dll /delayload:dxgi.dll delayimp.lib /subsystem:windows /dynamicbase /nxcompat /manifest:embed /manifestuac:"level='asInvoker' uiAccess='false'" /out:"%OUT%\FixmereSensors-preview.exe"
exit /b %errorlevel%
