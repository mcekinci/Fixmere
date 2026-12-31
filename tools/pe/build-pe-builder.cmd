@echo off
setlocal
rem Builds the x64 native Fixmere PE Builder (FixmerePEBuilder.exe). Usage: build-pe-builder.cmd work-folder output-exe
if "%~1"=="" exit /b 1
if not exist "%~f1\" exit /b 1
if "%~2"=="" exit /b 1
set "FIXMERE_PEB_WORK=%~f1"
set "FIXMERE_PEB_OUTPUT=%~f2"
call "%~dp0..\vcvars.cmd" amd64 >nul
if errorlevel 1 exit /b 1
cd /d "%~dp0..\.."
call tools\release\build-identity.cmd
rc /nologo /I resources %FIXMERE_IDENTITY_RC% /D FIXMERE_APP_ICON=\"icons/winpe.ico\" /D "FIXMERE_APP_NAME=\"Fixmere PE Builder\"" /fo "%FIXMERE_PEB_WORK%\pe-builder.res" resources\app-icons.rc
if errorlevel 1 exit /b 2
rem asInvoker: Fixmere (already administrator) starts it; started alone it explains and stops. dependentloadflag 0x800: DLLs load from System32 only.
cl /nologo /utf-8 /std:c++17 /MT /EHsc /O1 /W4 /WX %FIXMERE_IDENTITY_CL% /Fo"%FIXMERE_PEB_WORK%\pe-builder.obj" src\pe_builder.cpp "%FIXMERE_PEB_WORK%\pe-builder.res" /link /subsystem:windows /dynamicbase /nxcompat /manifest:embed /dependentloadflag:0x800 /manifestuac:"level='asInvoker' uiAccess='false'" /out:"%FIXMERE_PEB_OUTPUT%"
exit /b %errorlevel%
