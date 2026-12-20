@echo off
setlocal
cd /d "%~dp0"
set "OUT=%~f1"
if not defined OUT exit /b 2
call tools\init-arm64-build.cmd
if errorlevel 1 exit /b 1
if not exist "%OUT%\Apps\Support\ARM64" mkdir "%OUT%\Apps\Support\ARM64"
if not exist "%OUT%\BuildObjects" mkdir "%OUT%\BuildObjects"
call :build pe_hub winpe "%OUT%\FixmerePE.exe" asInvoker "Fixmere PE Hub"
if errorlevel 1 exit /b 1
call :build network_rescue network "%OUT%\Apps\Support\ARM64\FixmereNetwork.exe" requireAdministrator "Fixmere Network"
if errorlevel 1 exit /b 1
call :build disk_image_clone image "%OUT%\Apps\Support\ARM64\FixmereDisk.exe" requireAdministrator "Fixmere Disk"
if errorlevel 1 exit /b 1
call :build windows_recovery windows "%OUT%\Apps\Support\ARM64\FixmereWindowsRecovery.exe" requireAdministrator "Fixmere Windows Recovery"
if errorlevel 1 exit /b 1
call "%~dp0tools\release\build-identity.cmd" || exit /b 1
rc /nologo %FIXMERE_IDENTITY_RC% /I resources /fo "%OUT%\BuildObjects\root.res" resources\root.rc
if errorlevel 1 exit /b 1
cl /nologo /std:c++17 /O1 /Os /Oi- /GS- /GR- /Zl /W4 /wd4191 /DROOT_ENTRY /DAUTO_ARCH_ENTRY /Fo"%OUT%\BuildObjects\root.obj" src\launch_payload.cpp /link /nodefaultlib /entry:SuiteEntry /machine:arm64 /subsystem:windows /dynamicbase /nxcompat /manifest:no /out:"%OUT%\Fixmere.exe" "%OUT%\BuildObjects\root.res" kernel32.lib
exit /b %errorlevel%

:build
rc /nologo %FIXMERE_IDENTITY_RC% /I resources /D FIXMERE_APP_ICON=\"icons/%~2.ico\" /D FIXMERE_ICON_GALLERY /D "FIXMERE_APP_NAME=\"%~5\"" /fo "%OUT%\BuildObjects\%~1.res" resources\app-icons.rc
if errorlevel 1 exit /b 1
cl /nologo /utf-8 /std:c++17 /EHsc /MT /O1 /W4 /wd4191 /Fo"%OUT%\BuildObjects\%~1.obj" src\%~1.cpp "%OUT%\BuildObjects\%~1.res" /link /subsystem:windows /machine:arm64 /dynamicbase /nxcompat /manifest:embed /manifestuac:"level='%~4' uiAccess='false'" /out:"%~3"
exit /b %errorlevel%
