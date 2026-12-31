@echo off
setlocal
rem Builds the x64 Fixmere PE Hub (FixmerePE.exe). Usage: build-hub.cmd work-folder output-exe
if "%~1"=="" exit /b 1
if not exist "%~f1\" exit /b 1
if "%~2"=="" exit /b 1
set "FIXMERE_HUB_WORK=%~f1"
set "FIXMERE_HUB_OUTPUT=%~f2"
call "%~dp0..\vcvars.cmd" amd64 >nul
if errorlevel 1 exit /b 1
cd /d "%~dp0..\.."
call tools\release\build-identity.cmd
rc /nologo /I resources %FIXMERE_IDENTITY_RC% /D FIXMERE_APP_ICON=\"icons/winpe.ico\" /D FIXMERE_PE_STARTER /D FIXMERE_ICON_GALLERY /D "FIXMERE_APP_NAME=\"Fixmere PE Hub\"" /fo "%FIXMERE_HUB_WORK%\pe-hub.res" resources\app-icons.rc
if errorlevel 1 exit /b 2
cl /nologo /utf-8 /std:c++17 /MT /EHsc /O2 /W4 %FIXMERE_IDENTITY_CL% /Fo"%FIXMERE_HUB_WORK%\pe-hub.obj" src\pe_hub.cpp "%FIXMERE_HUB_WORK%\pe-hub.res" /link /dependentloadflag:0x800 /subsystem:windows /manifest:embed /manifestuac:"level='asInvoker' uiAccess='false'" /out:"%FIXMERE_HUB_OUTPUT%"
exit /b %errorlevel%
