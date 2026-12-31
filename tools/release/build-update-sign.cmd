@echo off
setlocal
cd /d "%~dp0..\.."
if "%~1"=="" exit /b 2
call tools\vcvars.cmd amd64 >nul
if errorlevel 1 exit /b 1
cl /nologo /std:c++17 /utf-8 /EHsc /MT /W4 /WX /Fo"%~1\update_sign.obj" /Fe"%~1\update_sign.exe" tools\release\update_sign.cpp
if errorlevel 1 exit /b 1
rem The updater integration test (tests\test_update_release.py) drives this with throwaway keys.
cl /nologo /std:c++17 /utf-8 /EHsc /MT /O1 /Fo"%~1\update_install_tests.obj" /Fe"%~1\update_install-tests.exe" tests\update_install_tests.cpp advapi32.lib
exit /b %errorlevel%
