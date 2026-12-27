@echo off
setlocal
cd /d "%~dp0"
set "ARCH=%~1"
if /i "%ARCH%"=="X64" (set "VCARCH=amd64") else if /i "%ARCH%"=="X86" (set "VCARCH=x86") else (exit /b 2)
call "%~dp0tools\vcvars.cmd" %VCARCH% >nul
if errorlevel 1 exit /b 1
set "OUT=build\ReviewFixes\Tests\%ARCH%"
if not "%~2"=="" set "OUT=%~2"
if not exist "%OUT%" mkdir "%OUT%"
rem No test may reach the settings, logs or reports of the person who builds.
rem Short path: Windows names its registry log files so long that a deep build folder passes 260 characters.
set "LOCALAPPDATA=%TEMP%\fxu-%ARCH%"
if exist "%LOCALAPPDATA%" rmdir /s /q "%LOCALAPPDATA%"
mkdir "%LOCALAPPDATA%"
if errorlevel 1 exit /b 1
cl /nologo /std:c++17 /utf-8 /EHsc /MT /O1 /Fo"%OUT%\astra-fixmere_repair.obj" tests\astra_fixmere_repair_tests.cpp /link /out:"%OUT%\astra-fixmere_repair-tests.exe"
if errorlevel 1 exit /b 1
"%OUT%\astra-fixmere_repair-tests.exe"
if errorlevel 1 exit /b 1
cl /nologo /std:c++17 /utf-8 /EHsc /MT /O1 /DWINDOWS_FIXES_TEST /DWINDOWS_FIXES_INERT /Fo"%OUT%\astra-fixmere_repair-ui.obj" src\windows_fixes.cpp /link /out:"%OUT%\astra-fixmere_repair-ui-tests.exe"
if errorlevel 1 exit /b 1
"%OUT%\astra-fixmere_repair-ui-tests.exe"
if errorlevel 1 exit /b 1
cl /nologo /std:c++17 /utf-8 /EHsc /MT /O1 /Fo"%OUT%\image-startup.obj" tests\image_worker_startup_tests.cpp /link /out:"%OUT%\image-startup-tests.exe"
if errorlevel 1 exit /b 1
"%OUT%\image-startup-tests.exe"
if errorlevel 1 exit /b 1
cl /nologo /std:c++17 /utf-8 /EHsc /MT /O1 /Fo"%OUT%\report-io.obj" tests\report_io_tests.cpp /link /out:"%OUT%\report-io-tests.exe"
if errorlevel 1 exit /b 1
"%OUT%\report-io-tests.exe"
if errorlevel 1 exit /b 1
cl /nologo /std:c++17 /utf-8 /EHsc /MT /O1 /Fo"%OUT%\recovery-dpi.obj" tests\recovery_dpi_tests.cpp /link /out:"%OUT%\recovery-dpi-tests.exe"
if errorlevel 1 exit /b 1
"%OUT%\recovery-dpi-tests.exe"
if errorlevel 1 exit /b 1
for %%T in (feedback_fixmere_network feedback_sense) do (
 cl /nologo /std:c++17 /utf-8 /EHsc /MT /O1 /Fo"%OUT%\%%T.obj" tests\%%T_tests.cpp /link /subsystem:console /out:"%OUT%\%%T-tests.exe"
 if errorlevel 1 exit /b 1
 "%OUT%\%%T-tests.exe"
 if errorlevel 1 exit /b 1
)
for %%T in (pe_builder_reconnect windows_fixes_control_set network_catalog_destination network_catalog_space) do (
 cl /nologo /std:c++17 /utf-8 /EHsc /MT /O1 /Fo"%OUT%\%%T.obj" tests\%%T_tests.cpp /link /out:"%OUT%\%%T-tests.exe"
 if errorlevel 1 exit /b 1
 "%OUT%\%%T-tests.exe"
 if errorlevel 1 exit /b 1
)
for %%T in (home memory fixmere_network pe_builder fixmere_latency) do (
 cl /nologo /std:c++17 /utf-8 /EHsc /MT /O1 /Fo"%OUT%\astra-other-%%T.obj" tests\astra_other_%%T_tests.cpp /link /subsystem:console /out:"%OUT%\astra-other-%%T-tests.exe"
 if errorlevel 1 exit /b 1
 "%OUT%\astra-other-%%T-tests.exe"
 if errorlevel 1 exit /b 1
)
for %%T in (fixmere_network home) do (
 cl /nologo /std:c++17 /utf-8 /EHsc /MT /O1 /I tests\fixtures /Fo"%OUT%\astra-nice-%%T.obj" tests\astra_nice_%%T_tests.cpp /link /subsystem:console /out:"%OUT%\astra-nice-%%T-tests.exe"
 if errorlevel 1 exit /b 1
 "%OUT%\astra-nice-%%T-tests.exe"
 if errorlevel 1 exit /b 1
)
rem Setup copies its own executable without a sidecar. Embed its Common Controls manifest.
cl /nologo /std:c++17 /utf-8 /EHsc /MT /O1 /I tests\fixtures /Fo"%OUT%\astra-nice-setup.obj" tests\astra_nice_setup_tests.cpp /link /MANIFEST:EMBED /subsystem:console /out:"%OUT%\astra-nice-setup-tests.exe"
if errorlevel 1 exit /b 1
"%OUT%\astra-nice-setup-tests.exe"
if errorlevel 1 exit /b 1
rem Fixtures that no other runner built (found 17 Dec 2026); offline_windows also covers hive copies and boot backups.
for %%T in (offline_windows account_recovery drive_health_history feedback_bsod home_job_report_privacy phase8_navigation bench_log glyph_sheet grouped_list wdiag_estimate) do (
 cl /nologo /std:c++17 /utf-8 /EHsc /MT /O1 /I tests\fixtures /Fo"%OUT%\%%T.obj" tests\%%T_tests.cpp /link /subsystem:console /out:"%OUT%\%%T-tests.exe" advapi32.lib user32.lib shell32.lib ole32.lib
 if errorlevel 1 exit /b 1
 "%OUT%\%%T-tests.exe"
 if errorlevel 1 exit /b 1
)
cl /nologo /std:c++17 /utf-8 /EHsc /MT /O1 /DFACE_DIAGNOSTICS_UI_TEST /Fo"%OUT%\\" src\face_original_diagnostics_ui.cpp src\face_original_diagnostics_xml.cpp tests\face_original_diagnostics_ui_fixture.cpp /link /subsystem:console /out:"%OUT%\face-ui-tests.exe"
if errorlevel 1 exit /b 1
"%OUT%\face-ui-tests.exe"
if errorlevel 1 exit /b 1
exit /b 0
