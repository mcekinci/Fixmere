@echo off
rem Builds Fixmere Files for one architecture (its Toolkit page is FixmereFiles.exe --toolkit). Usage: build-files.cmd X64^|X86 output-folder
setlocal
if "%~2"=="" (echo Usage: build-files.cmd X64^|X86 output-folder & exit /b 1)
set "VCARCH=amd64" & set "HEVA=/HIGHENTROPYVA"
if /i "%~1"=="X86" (set "VCARCH=x86" & set "HEVA=")
cd /d "%~dp0..\..\FixmereFiles"
call "%~dp0build-identity.cmd"
rem System overview with the Production Report, in both editions.
set "OVERVIEW_DEFINITION=/DFIXMERE_SYSTEM_OVERVIEW"
set "OVERVIEW_SOURCE=src\system_overview.cpp"
call "%~dp0..\vcvars.cmd" %VCARCH% >nul
if errorlevel 1 exit /b 1
set "FILE_OUT=%~2"
where cl >nul 2>nul
if errorlevel 1 (
  echo Open an x64 Native Tools Command Prompt for Visual Studio first.
  exit /b 1
)
if not exist "%FILE_OUT%" mkdir "%FILE_OUT%"
set "FIXMERE_BUILD_RESULT=0"
call :build_product Files
exit /b %FIXMERE_BUILD_RESULT%

:build_product
if defined FIXMERE_BUILD_RESULT if not "%FIXMERE_BUILD_RESULT%"=="0" exit /b
set "FIXMERE_DEFINITION="
if "%~1"=="Toolkit" set "FIXMERE_DEFINITION=/DFIXMERE_TOOLKIT_BUILD"
rc /nologo %FIXMERE_IDENTITY_RC% %FIXMERE_DEFINITION% /I resources /fo "%FILE_OUT%/fixmere-%~1.res" resources\fixmere.rc
if errorlevel 1 (set "FIXMERE_BUILD_RESULT=1" & exit /b)
rem Use the CRT startup so static C++ state is initialized before FixmereEntry.
cl /nologo /utf-8 /std:c++17 /EHsc /O2 /W4 /MT /GS- /GR- /Oi- /DUNICODE /D_UNICODE /D_WIN32_WINNT=0x0601 %OVERVIEW_DEFINITION% %FIXMERE_DEFINITION% /Fo"%FILE_OUT%/" /Fe"%FILE_OUT%/Fixmere%~1.exe" src\core.cpp src\transfer.cpp src\folder_sizes.cpp src\settings.cpp src\shell_integration.cpp src\archive_engine.cpp src\file_commands.cpp src\tools.cpp src\toolkit.cpp src\app.cpp %OVERVIEW_SOURCE% src\icons.cpp src\selftest.cpp "%FILE_OUT%/fixmere-%~1.res" /link /MANIFEST:NO /SUBSYSTEM:WINDOWS,6.01 /DYNAMICBASE /NXCOMPAT %HEVA% /STACK:8388608 /SWAPRUN:CD /SWAPRUN:NET comctl32.lib gdi32.lib user32.lib kernel32.lib
if errorlevel 1 (set "FIXMERE_BUILD_RESULT=1" & exit /b)
set "FIXMERE_BUILD_RESULT=0"
echo Built "%FILE_OUT%/Fixmere%~1.exe"
exit /b
