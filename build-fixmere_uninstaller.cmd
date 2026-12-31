@echo off
rem Builds Fixmere Uninstaller for one architecture into build\Fixmere Uninstaller\<arch>: FixmereUninstaller.exe (administrator) and
rem FixmereUninstaller-preview.exe (asInvoker, read-only), after the core tests.
rem Usage: build-fixmere_uninstaller.cmd X64^|X86
setlocal
cd /d "%~dp0"
set "ARCH=%~1"
if /i "%ARCH%"=="X64" (set "VCARCH=amd64") else if /i "%ARCH%"=="X86" (set "VCARCH=x86") else (exit /b 2)
call "%~dp0tools\vcvars.cmd" %VCARCH% >nul
if not "%errorlevel%"=="0" exit /b 1
set "OUT=build\Fixmere Uninstaller\%ARCH%"
if not exist "%OUT%" mkdir "%OUT%"
call "%~dp0tools\release\build-identity.cmd" || exit /b 1
rc /nologo %FIXMERE_IDENTITY_RC% /I resources /D FIXMERE_APP_ICON=\"icons/shadow.ico\" /D "FIXMERE_APP_NAME=\"Fixmere Uninstaller\"" /fo "%OUT%\fixmere_uninstaller.res" resources\app-icons.rc
if errorlevel 1 exit /b 1
cl /nologo /std:c++17 /utf-8 /EHsc /MT /W4 /WX /I"Apps\startup-process" /Fo"%OUT%\fixmere_uninstaller_core-tests.obj" /Fe"%OUT%\fixmere_uninstaller_core-tests.exe" tests\fixmere_uninstaller_core_tests.cpp /link advapi32.lib
if errorlevel 1 exit /b 1
"%OUT%\fixmere_uninstaller_core-tests.exe"
if not "%errorlevel%"=="0" exit /b 1
set "STARTUP=Apps\startup-process"
cl /nologo /std:c++17 /utf-8 /O1 /MT /EHsc /W4 /WX /c /Fo"%OUT%\\" ^
 "%STARTUP%\registry\startup_registry.cpp" "%STARTUP%\folders\startup_folders.cpp" "%STARTUP%\services\startup_services.cpp"
if errorlevel 1 exit /b 1
cl /nologo /std:c++17 /utf-8 /O1 /MT /EHsc /W4 /WX /I"%STARTUP%" /Fo"%OUT%\fixmere_uninstaller.obj" src\fixmere_uninstaller.cpp "%OUT%\fixmere_uninstaller.res" "%OUT%\startup_registry.obj" "%OUT%\startup_folders.obj" "%OUT%\startup_services.obj" /link /dependentloadflag:0x800 uuid.lib /subsystem:windows /dynamicbase /nxcompat /manifest:embed /manifestuac:"level='requireAdministrator' uiAccess='false'" /out:"%OUT%\FixmereUninstaller.exe"
if errorlevel 1 exit /b 1
cl /nologo /std:c++17 /utf-8 /O1 /MT /EHsc /W4 /WX /DFIXMERE_UNINSTALLER_PREVIEW /I"%STARTUP%" /Fo"%OUT%\fixmere_uninstaller-preview.obj" src\fixmere_uninstaller.cpp "%OUT%\fixmere_uninstaller.res" "%OUT%\startup_registry.obj" "%OUT%\startup_folders.obj" "%OUT%\startup_services.obj" /link uuid.lib /subsystem:windows /dynamicbase /nxcompat /manifest:embed /manifestuac:"level='asInvoker' uiAccess='false'" /out:"%OUT%\FixmereUninstaller-preview.exe"
exit /b %errorlevel%
