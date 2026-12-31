@echo off
rem Builds Fixmere Apps for one architecture into build\Fixmere Apps\<arch>, after its tests.
rem Usage: build-fixmere_apps.cmd X64^|X86
setlocal
cd /d "%~dp0"
set "ARCH=%~1"
if /i "%ARCH%"=="X64" (set "VCARCH=amd64") else if /i "%ARCH%"=="X86" (set "VCARCH=x86") else (exit /b 2)
call "%~dp0tools\vcvars.cmd" %VCARCH% >nul
if not "%errorlevel%"=="0" exit /b 1
set "OUT=build\Fixmere Apps\%ARCH%"
if not exist "%OUT%" mkdir "%OUT%"
call "%~dp0tools\release\build-identity.cmd" || exit /b 1
rc /nologo %FIXMERE_IDENTITY_RC% /I resources /D FIXMERE_APP_ICON=\"icons/apps.ico\" /D FIXMERE_ICON_LOGOS /D "FIXMERE_APP_NAME=\"Fixmere Apps\"" /fo "%OUT%\apps.res" resources\app-icons.rc
if errorlevel 1 exit /b 1
cl /nologo /std:c++17 /utf-8 /O1 /MT /EHsc /W4 /WX /Fo"%OUT%\fixmere_apps-tests.obj" tests\fixmere_apps_tests.cpp "%OUT%\apps.res" /link /subsystem:console /manifest:embed /manifestuac:"level='asInvoker' uiAccess='false'" /out:"%OUT%\fixmere_apps-tests.exe"
if errorlevel 1 exit /b 1
"%OUT%\fixmere_apps-tests.exe"
if not "%errorlevel%"=="0" exit /b 1
cl /nologo /std:c++17 /utf-8 /O1 /MT /EHsc /W4 /WX /I"Apps\startup-process" /Fo"%OUT%\fixmere_apps.obj" src\fixmere_apps.cpp "%OUT%\apps.res" /link /dependentloadflag:0x800 /subsystem:windows /dynamicbase /nxcompat /manifest:embed /manifestuac:"level='asInvoker' uiAccess='false'" /out:"%OUT%\FixmereApps.exe"
exit /b %errorlevel%
