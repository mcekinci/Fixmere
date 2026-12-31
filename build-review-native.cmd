@echo off
setlocal
cd /d "%~dp0"
set "ARCH=%~1"
set "REVIEWOUT=%~f2"
if not defined REVIEWOUT exit /b 2
if /i "%ARCH%"=="X64" (set "VCARCH=amd64") else if /i "%ARCH%"=="X86" (set "VCARCH=x86") else (exit /b 2)
call "%~dp0tools\vcvars.cmd" %VCARCH% >nul
if errorlevel 1 exit /b 1
call "%~dp0tools\release\build-identity.cmd" || exit /b 1
set "OUT=%REVIEWOUT%\Native\%ARCH%"
if not exist "%OUT%" mkdir "%OUT%"
rem Each program embeds its own icon plus only the gallery icons it draws; Home and the PE Hub carry the whole gallery.
call :res support "Fixmere Support" "" || exit /b 1
call :res windows "Fixmere Windows Recovery" "117 130" || exit /b 1
call :res fixes "Fixmere Repair" "" || exit /b 1
call :res image "Fixmere Disk" "102 107 109 124 131 133 134" || exit /b 1
call :res network "Fixmere Network" "" || exit /b 1
call :res hardware "Fixmere Hardware Diagnostics" "" || exit /b 1
call :res fixmere "Fixmere" "GALLERY" || exit /b 1
call :res events "Fixmere Logs" "101 112 123" || exit /b 1
call :res cleaner "Fixmere Cleaner" "" || exit /b 1
call :res privacy "Fixmere Privacy" "" || exit /b 1
call :res apps "Fixmere Apps" "LOGOS" || exit /b 1
call :res latency "Fixmere Latency" "" || exit /b 1
call :res crash "Fixmere Crash Analyzer" "" || exit /b 1
call :res sensors "Fixmere Sensors" "" || exit /b 1
call :res shadow "Fixmere Uninstaller" "" || exit /b 1
call :res winpe "Fixmere PE Hub" "GALLERY" || exit /b 1
cl /nologo /std:c++17 /utf-8 /O1 /MT /EHsc /W4 /WX /c src\desktop_info_core.cpp /Fo"%OUT%\desktop-provider.obj"
if errorlevel 1 exit /b 1
cl /nologo /std:c++17 /utf-8 /O1 /MT /EHsc /W4 /wd4191 /Fo"%OUT%\home.obj" src\fixmere_home.cpp "%OUT%\desktop-provider.obj" "%OUT%\fixmere.res" /link /dependentloadflag:0x800 /subsystem:windows /dynamicbase /nxcompat /manifest:embed /manifestuac:"level='requireAdministrator' uiAccess='false'" /out:"%OUT%\FixmereHome.exe"
if errorlevel 1 exit /b 1
link /nologo "%OUT%\home.obj" "%OUT%\desktop-provider.obj" "%OUT%\fixmere.res" /subsystem:windows /dynamicbase /nxcompat /manifest:embed /manifestuac:"level='asInvoker' uiAccess='false'" /out:"%OUT%\FixmereHome-preview.exe"
if errorlevel 1 exit /b 1
rc /nologo %FIXMERE_IDENTITY_RC% /I resources /fo "%OUT%\home-root.res" resources\root.rc
if errorlevel 1 exit /b 1
cl /nologo /std:c++17 /O1 /Os /Oi- /GS- /GR- /Zl /W4 /wd4191 /DROOT_ENTRY /DHOME_ENTRY /DNATIVE_HOME_ENTRY /Fo"%OUT%\files-home.obj" src\launch_payload.cpp /link /nodefaultlib /entry:SuiteEntry /subsystem:windows /dynamicbase /nxcompat /manifest:no /out:"%OUT%\files-home.exe" "%OUT%\home-root.res" kernel32.lib
if errorlevel 1 exit /b 1
cl /nologo /std:c++17 /utf-8 /O1 /MT /EHsc /W4 /Fo"%OUT%\hub.obj" src\pe_hub.cpp "%OUT%\winpe.res" /link /subsystem:windows /dynamicbase /nxcompat /manifest:embed /manifestuac:"level='requireAdministrator' uiAccess='false'" /out:"%OUT%\FixmerePEHub.exe"
if errorlevel 1 exit /b 1
cl /nologo /std:c++17 /utf-8 /O1 /MT /EHsc /W4 /wd4191 /Fo"%OUT%\support.obj" src\support_tools.cpp "%OUT%\support.res" /link /dependentloadflag:0x800 /subsystem:windows /dynamicbase /nxcompat /manifest:embed /manifestuac:"level='requireAdministrator' uiAccess='false'" /out:"%OUT%\FixmereSupport.exe"
if errorlevel 1 exit /b 1
link /nologo "%OUT%\support.obj" "%OUT%\support.res" /subsystem:windows /dynamicbase /nxcompat /manifest:embed /manifestuac:"level='asInvoker' uiAccess='false'" /out:"%OUT%\support-test.exe"
if errorlevel 1 exit /b 1
cl /nologo /std:c++17 /utf-8 /O1 /MT /EHsc /W4 /wd4191 /Fo"%OUT%\recovery.obj" src\windows_recovery.cpp "%OUT%\windows.res" /link /dependentloadflag:0x800 /subsystem:windows /dynamicbase /nxcompat /manifest:embed /manifestuac:"level='requireAdministrator' uiAccess='false'" /out:"%OUT%\FixmereWindowsRecovery.exe"
if errorlevel 1 exit /b 1
cl /nologo /std:c++17 /utf-8 /O1 /MT /EHsc /W4 /Fo"%OUT%\image.obj" src\disk_image_clone.cpp "%OUT%\image.res" /link /dependentloadflag:0x800 /subsystem:windows /dynamicbase /nxcompat /manifest:embed /manifestuac:"level='requireAdministrator' uiAccess='false'" /out:"%OUT%\FixmereDisk.exe"
if errorlevel 1 exit /b 1
link /nologo "%OUT%\image.obj" "%OUT%\image.res" /subsystem:windows /dynamicbase /nxcompat /manifest:embed /manifestuac:"level='asInvoker' uiAccess='false'" /out:"%OUT%\FixmereDisk-preview.exe"
if errorlevel 1 exit /b 1
cl /nologo /std:c++17 /utf-8 /O1 /MT /EHsc /W4 /Fo"%OUT%\network.obj" src\network_rescue.cpp "%OUT%\network.res" /link /dependentloadflag:0x800 /subsystem:windows /dynamicbase /nxcompat /manifest:embed /manifestuac:"level='requireAdministrator' uiAccess='false'" /out:"%OUT%\FixmereNetwork.exe"
if errorlevel 1 exit /b 1
link /nologo /dependentloadflag:0x800 "%OUT%\network.obj" "%OUT%\network.res" /subsystem:windows /dynamicbase /nxcompat /manifest:embed /manifestuac:"level='asInvoker' uiAccess='false'" /out:"%OUT%\FixmereNetworkCatalog.exe"
if errorlevel 1 exit /b 1
cl /nologo /std:c++17 /utf-8 /O1 /MT /EHsc /W4 /DNETWORK_RESCUE_PREVIEW /Fo"%OUT%\network-preview.obj" src\network_rescue.cpp "%OUT%\network.res" /link /subsystem:windows /dynamicbase /nxcompat /manifest:embed /manifestuac:"level='asInvoker' uiAccess='false'" /out:"%OUT%\FixmereNetwork-preview.exe"
if errorlevel 1 exit /b 1
cl /nologo /std:c++17 /utf-8 /O1 /MT /EHsc /W4 /Fo"%OUT%\fixes.obj" src\windows_fixes.cpp "%OUT%\fixes.res" /link /dependentloadflag:0x800 /subsystem:windows /dynamicbase /nxcompat /manifest:embed /manifestuac:"level='requireAdministrator' uiAccess='false'" /out:"%OUT%\FixmereRepair.exe"
if errorlevel 1 exit /b 1
cl /nologo /std:c++17 /utf-8 /O1 /MT /EHsc /W4 /DWINDOWS_FIXES_FORCE_PREVIEW /Fo"%OUT%\fixes-preview.obj" src\windows_fixes.cpp "%OUT%\fixes.res" /link /subsystem:windows /dynamicbase /nxcompat /manifest:embed /manifestuac:"level='asInvoker' uiAccess='false'" /out:"%OUT%\FixmereRepair-preview.exe"
if errorlevel 1 exit /b 1
cl /nologo /std:c++17 /utf-8 /O1 /MT /EHsc /W4 /Fo"%OUT%\cleaner.obj" src\temp_cleaner.cpp "%OUT%\cleaner.res" /link /dependentloadflag:0x800 /subsystem:windows /dynamicbase /nxcompat /manifest:embed /manifestuac:"level='requireAdministrator' uiAccess='false'" /out:"%OUT%\FixmereCleaner.exe"
if errorlevel 1 exit /b 1
cl /nologo /std:c++17 /utf-8 /O1 /MT /EHsc /W4 /Fo"%OUT%\privacy.obj" src\fixmere_privacy.cpp "%OUT%\privacy.res" /link /dependentloadflag:0x800 /subsystem:windows /dynamicbase /nxcompat /manifest:embed /manifestuac:"level='asInvoker' uiAccess='false'" /out:"%OUT%\FixmerePrivacy.exe"
if errorlevel 1 exit /b 1
cl /nologo /std:c++17 /utf-8 /O1 /MT /EHsc /W4 /WX /Fo"%OUT%\graph_line-tests.obj" tests\graph_line_tests.cpp /link /subsystem:console /out:"%OUT%\graph_line-tests.exe"
if errorlevel 1 exit /b 1
cl /nologo /std:c++17 /utf-8 /O1 /MT /EHsc /Fo"%OUT%\fixmere_privacy-tests.obj" tests\fixmere_privacy_tests.cpp /link /subsystem:console /out:"%OUT%\fixmere_privacy-tests.exe"
if errorlevel 1 exit /b 1
rem Fixmere Apps only writes the clipboard and a set file, so it needs no administrator rights.
cl /nologo /std:c++17 /utf-8 /O1 /MT /EHsc /W4 /WX /I"Apps\startup-process" /Fo"%OUT%\fixmere_apps.obj" src\fixmere_apps.cpp "%OUT%\apps.res" /link /dependentloadflag:0x800 /subsystem:windows /dynamicbase /nxcompat /manifest:embed /manifestuac:"level='asInvoker' uiAccess='false'" /out:"%OUT%\FixmereApps.exe"
if errorlevel 1 exit /b 1
cl /nologo /std:c++17 /utf-8 /O1 /MT /EHsc /W4 /WX /Fo"%OUT%\fixmere_apps-tests.obj" tests\fixmere_apps_tests.cpp "%OUT%\apps.res" /link /subsystem:console /manifest:embed /manifestuac:"level='asInvoker' uiAccess='false'" /out:"%OUT%\fixmere_apps-tests.exe"
if errorlevel 1 exit /b 1
rem Fixmere Sensors: drive health logs and PawnIO need administrator; the preview shows what this user can read (asInvoker).
cl /nologo /std:c++17 /utf-8 /O1 /MT /EHsc /W4 /WX /Fo"%OUT%\fixmere_sensors.obj" src\fixmere_sensors.cpp "%OUT%\sensors.res" /link /dependentloadflag:0x800 /delayload:pdh.dll /delayload:dxgi.dll delayimp.lib /subsystem:windows /dynamicbase /nxcompat /manifest:embed /manifestuac:"level='requireAdministrator' uiAccess='false'" /out:"%OUT%\FixmereSensors.exe"
if errorlevel 1 exit /b 1
cl /nologo /std:c++17 /utf-8 /O1 /MT /EHsc /W4 /WX /DFIXMERE_SENSORS_PREVIEW /Fo"%OUT%\fixmere_sensors-preview.obj" src\fixmere_sensors.cpp "%OUT%\sensors.res" /link /delayload:pdh.dll /delayload:dxgi.dll delayimp.lib /subsystem:windows /dynamicbase /nxcompat /manifest:embed /manifestuac:"level='asInvoker' uiAccess='false'" /out:"%OUT%\FixmereSensors-preview.exe"
if errorlevel 1 exit /b 1
cl /nologo /std:c++17 /utf-8 /O1 /MT /EHsc /W4 /WX /Fo"%OUT%\fixmere_sensors_core-tests.obj" tests\fixmere_sensors_core_tests.cpp /link /subsystem:console /out:"%OUT%\fixmere_sensors_core-tests.exe"
if errorlevel 1 exit /b 1
cl /nologo /std:c++17 /utf-8 /O1 /MT /EHsc /W4 /WX /Fo"%OUT%\job_findings-tests.obj" tests\job_findings_tests.cpp /link /subsystem:console /out:"%OUT%\job_findings-tests.exe"
if errorlevel 1 exit /b 1
rem Fixmere Uninstaller needs administrator access to remove system-wide programs. The preview is read-only (asInvoker).
set "STARTUP=Apps\startup-process"
cl /nologo /std:c++17 /utf-8 /O1 /MT /EHsc /W4 /WX /c /Fo"%OUT%\\" ^
 "%STARTUP%\registry\startup_registry.cpp" "%STARTUP%\folders\startup_folders.cpp" "%STARTUP%\services\startup_services.cpp"
if errorlevel 1 exit /b 1
cl /nologo /std:c++17 /utf-8 /O1 /MT /EHsc /W4 /WX /I"%STARTUP%" /Fo"%OUT%\fixmere_uninstaller.obj" src\fixmere_uninstaller.cpp "%OUT%\shadow.res" "%OUT%\startup_registry.obj" "%OUT%\startup_folders.obj" "%OUT%\startup_services.obj" /link /dependentloadflag:0x800 uuid.lib /subsystem:windows /dynamicbase /nxcompat /manifest:embed /manifestuac:"level='requireAdministrator' uiAccess='false'" /out:"%OUT%\FixmereUninstaller.exe"
if errorlevel 1 exit /b 1
cl /nologo /std:c++17 /utf-8 /O1 /MT /EHsc /W4 /WX /DFIXMERE_UNINSTALLER_PREVIEW /I"%STARTUP%" /Fo"%OUT%\fixmere_uninstaller-preview.obj" src\fixmere_uninstaller.cpp "%OUT%\shadow.res" "%OUT%\startup_registry.obj" "%OUT%\startup_folders.obj" "%OUT%\startup_services.obj" /link uuid.lib /subsystem:windows /dynamicbase /nxcompat /manifest:embed /manifestuac:"level='asInvoker' uiAccess='false'" /out:"%OUT%\FixmereUninstaller-preview.exe"
if errorlevel 1 exit /b 1
cl /nologo /std:c++17 /utf-8 /O1 /MT /EHsc /W4 /WX /I"%STARTUP%" /Fo"%OUT%\fixmere_uninstaller_core-tests.obj" tests\fixmere_uninstaller_core_tests.cpp /link /subsystem:console /manifest:embed /manifestuac:"level='asInvoker' uiAccess='false'" /out:"%OUT%\fixmere_uninstaller_core-tests.exe" advapi32.lib
if errorlevel 1 exit /b 1
cl /nologo /std:c++17 /utf-8 /O1 /MT /EHsc /W4 /WX /I"%STARTUP%" /Fo"%OUT%\fixmere_uninstaller_ui-tests.obj" tests\fixmere_uninstaller_ui_tests.cpp "%OUT%\startup_registry.obj" "%OUT%\startup_folders.obj" "%OUT%\startup_services.obj" /link uuid.lib /subsystem:console /manifest:embed /manifestuac:"level='asInvoker' uiAccess='false'" /out:"%OUT%\fixmere_uninstaller_ui-tests.exe"
if errorlevel 1 exit /b 1
rem Fixmere Crash Analyzer: reads crash dumps (administrator); the preview reads with the user's rights (asInvoker).
cl /nologo /std:c++17 /utf-8 /O1 /MT /EHsc /W4 /WX /Fo"%OUT%\fixmere_crash_analyzer.obj" src\fixmere_crash_analyzer.cpp "%OUT%\crash.res" /link /dependentloadflag:0x800 /DELAYLOAD:wevtapi.dll delayimp.lib /subsystem:windows /dynamicbase /nxcompat /manifest:embed /manifestuac:"level='requireAdministrator' uiAccess='false'" /out:"%OUT%\FixmereCrashAnalyzer.exe"
if errorlevel 1 exit /b 1
cl /nologo /std:c++17 /utf-8 /O1 /MT /EHsc /W4 /WX /DFIXMERE_CRASH_ANALYZER_PREVIEW /Fo"%OUT%\fixmere_crash_analyzer-preview.obj" src\fixmere_crash_analyzer.cpp "%OUT%\crash.res" /link /DELAYLOAD:wevtapi.dll delayimp.lib /subsystem:windows /dynamicbase /nxcompat /manifest:embed /manifestuac:"level='asInvoker' uiAccess='false'" /out:"%OUT%\FixmereCrashAnalyzer-preview.exe"
if errorlevel 1 exit /b 1
cl /nologo /std:c++17 /utf-8 /O1 /MT /EHsc /W4 /WX /Fo"%OUT%\fixmere_crash_analyzer_core-tests.obj" tests\fixmere_crash_analyzer_core_tests.cpp /link /subsystem:console /out:"%OUT%\fixmere_crash_analyzer_core-tests.exe"
if errorlevel 1 exit /b 1
rem Fixmere Latency: the real tool measures this PC (administrator); the preview replays typical data (asInvoker).
cl /nologo /std:c++17 /utf-8 /O1 /MT /EHsc /W4 /WX /Fo"%OUT%\fixmere_latency.obj" src\fixmere_latency.cpp "%OUT%\latency.res" /link /dependentloadflag:0x800 /subsystem:windows /dynamicbase /nxcompat /manifest:embed /manifestuac:"level='requireAdministrator' uiAccess='false'" /out:"%OUT%\FixmereLatency.exe"
if errorlevel 1 exit /b 1
cl /nologo /std:c++17 /utf-8 /O1 /MT /EHsc /W4 /WX /DFIXMERE_LATENCY_FORCE_PREVIEW /Fo"%OUT%\fixmere_latency-preview.obj" src\fixmere_latency.cpp "%OUT%\latency.res" /link /subsystem:windows /dynamicbase /nxcompat /manifest:embed /manifestuac:"level='asInvoker' uiAccess='false'" /out:"%OUT%\FixmereLatency-preview.exe"
if errorlevel 1 exit /b 1
cl /nologo /std:c++17 /utf-8 /O1 /MT /EHsc /W4 /WX /Fo"%OUT%\fixmere_latency_core-tests.obj" tests\fixmere_latency_core_tests.cpp /link /subsystem:console /out:"%OUT%\fixmere_latency_core-tests.exe"
if errorlevel 1 exit /b 1
cl /nologo /std:c++17 /utf-8 /O1 /MT /EHsc /W4 /WX /Fo"%OUT%\fixmere_latency_analysis-tests.obj" tests\fixmere_latency_analysis_tests.cpp /link /subsystem:console /out:"%OUT%\fixmere_latency_analysis-tests.exe"
if errorlevel 1 exit /b 1
cl /nologo /std:c++17 /utf-8 /O1 /MT /EHsc /W4 /WX /Fo"%OUT%\knowledge_base-tests.obj" tests\knowledge_base_tests.cpp /link /subsystem:console /manifest:embed /manifestuac:"level='asInvoker' uiAccess='false'" /out:"%OUT%\knowledge_base-tests.exe"
if errorlevel 1 exit /b 1
cl /nologo /std:c++17 /utf-8 /O1 /MT /EHsc /W4 /WX /Fo"%OUT%\windows_events-tests.obj" tests\windows_events_tests.cpp /link /subsystem:console /manifest:embed /manifestuac:"level='asInvoker' uiAccess='false'" /out:"%OUT%\windows_events-tests.exe"
if errorlevel 1 exit /b 1
cl /nologo /std:c++17 /utf-8 /O1 /MT /EHsc /W4 /WX /Fo"%OUT%\drive_history-tests.obj" tests\drive_history_tests.cpp /link /subsystem:console /out:"%OUT%\drive_history-tests.exe"
if errorlevel 1 exit /b 1
cl /nologo /std:c++17 /utf-8 /O1 /MT /EHsc /W4 /WX /Fo"%OUT%\fixmere_latency_ui-tests.obj" tests\fixmere_latency_ui_tests.cpp /link /subsystem:console /out:"%OUT%\fixmere_latency_ui-tests.exe"
if errorlevel 1 exit /b 1
cl /nologo /std:c++17 /utf-8 /O1 /MT /EHsc /W4 /DTEMP_CLEANER_FORCE_PREVIEW /Fo"%OUT%\cleaner-preview.obj" src\temp_cleaner.cpp "%OUT%\cleaner.res" /link /subsystem:windows /dynamicbase /nxcompat /manifest:embed /manifestuac:"level='asInvoker' uiAccess='false'" /out:"%OUT%\FixmereCleaner-preview.exe"
if errorlevel 1 exit /b 1
cl /nologo /std:c++17 /utf-8 /O1 /MT /EHsc /Fo"%OUT%\wdiag.obj" src\face_capability_guard.cpp "%OUT%\hardware.res" /link /subsystem:windows /dynamicbase /nxcompat /manifest:embed /manifestuac:"level='requireAdministrator' uiAccess='false'" /out:"%OUT%\wdiag.exe"
if errorlevel 1 exit /b 1
cl /nologo /std:c++17 /utf-8 /O1 /MT /EHsc /Fo"%OUT%\face-test.obj" src\face_capability_guard.cpp "%OUT%\hardware.res" /link /subsystem:windows /dynamicbase /nxcompat /manifest:embed /manifestuac:"level='asInvoker' uiAccess='false'" /out:"%OUT%\face-guard-test.exe"
if errorlevel 1 exit /b 1
cl /nologo /std:c++17 /utf-8 /O1 /MT /EHsc /W4 /Fo"%OUT%\job.obj" src\fixmere_job.cpp "%OUT%\events.res" /link /dependentloadflag:0x800 /subsystem:windows /dynamicbase /nxcompat /manifest:embed /manifestuac:"level='asInvoker' uiAccess='false'" /out:"%OUT%\FixmereJob.exe"
if errorlevel 1 exit /b 1
cl /nologo /std:c++17 /utf-8 /O1 /MT /EHsc /DCOMPACT_TEST /I tests\fixtures /Fo"%OUT%\compact-bootstrap-tests.obj" src\fast_bootstrap.cpp /link /subsystem:console /manifest:embed /manifestuac:"level='asInvoker' uiAccess='false'" /out:"%OUT%\compact-bootstrap-tests.exe"
if errorlevel 1 exit /b 1
for %%N in (FAST_SETUP FAST_UNINSTALL) do (
 cl /nologo /c /std:c++17 /utf-8 /O1 /MT /EHsc /D%%N /I tests\fixtures /Fo"%OUT%\%%N.obj" src\fast_bootstrap.cpp
 if errorlevel 1 exit /b 1
)
rem The unit tests share one set of flags: one /MP compile uses every core, then each test links on its own.
set "TESTS=brand_migration imaging_scroll_paint pe_builder pe_hub_dpi imaging_small_screen support_compact_layout recovery_async_ui network_import_ui home_theme shared_theme windows_recovery windows_fixes temp_cleaner disk_image_clone partition_core partition_engine partition_ui native_layout home_model home_updates home_entry workspace_model home_scroll home_launch report_io image_worker_startup recovery_dpi recovery_metadata native_diagnostics physical_clone physical_clone_ui image_naming progress_card bootstrap_ui distribution fixmere_job network_filter atomic_bytes app_preferences app_preferences_provider workspace_routes home_preferences fixmere_preferences fixmere_session desktop_preferences_schema window_bounds clone_discovery_lock drive_health packed_component ui_choice"
rem A NEW TEST (tests\<name>_tests.cpp) goes on the next line and in required_fixtures of tools\release\safe-suites.py.
set "TESTS=%TESTS% locked_ntfs fixmere_sensors_board astra_nice_board fixmere_sensors_memory_retry pixel_test shared_ui"
set "SOURCES="
for %%N in (%TESTS%) do call set "SOURCES=%%SOURCES%% tests\%%N_tests.cpp"
cl /nologo /MP /c /std:c++17 /utf-8 /O1 /MT /EHsc %FIXMERE_IDENTITY_CL% /I tests\fixtures /Fo"%OUT%\\" %SOURCES%
if errorlevel 1 exit /b 1
for %%N in (%TESTS%) do (
 link /nologo "%OUT%\%%N_tests.obj" "%OUT%\desktop-provider.obj" /subsystem:console /dynamicbase /nxcompat /manifest:embed /out:"%OUT%\%%N-tests.exe" advapi32.lib
 if errorlevel 1 exit /b 1
)
cl /nologo /std:c++17 /utf-8 /O1 /MT /EHsc /DFIXMERE_FORCE_HC /Fo"%OUT%\drive_health-hc-tests.obj" tests\drive_health_tests.cpp /link /subsystem:console /dynamicbase /nxcompat /manifest:embed /out:"%OUT%\drive_health-hc-tests.exe"
if errorlevel 1 exit /b 1
cl /nologo /std:c++17 /utf-8 /O1 /MT /EHsc /W4 /WX /I src /Fo"%OUT%\fixmere_monitor-window-tests.obj" Apps\startup-process\process-ui\window_tests.cpp /link /subsystem:console /manifest:embed /manifestuac:"level='asInvoker' uiAccess='false'" /out:"%OUT%\fixmere_monitor-window-tests.exe"
if errorlevel 1 exit /b 1
cl /nologo /std:c++17 /utf-8 /O1 /MT /EHsc /W4 /WX /Fo"%OUT%\desktop_info-tests.obj" tests\desktop_info_tests.cpp /link /subsystem:console /dynamicbase /nxcompat /manifest:embed /out:"%OUT%\desktop_info-tests.exe"
if errorlevel 1 exit /b 1
cl /nologo /std:c++17 /utf-8 /O1 /MT /EHsc /Fo"%OUT%\progress-card-preview.obj" tests\progress_card_preview.cpp /link /subsystem:console /out:"%OUT%\progress-card-preview.exe"
if errorlevel 1 exit /b 1
cl /nologo /std:c++17 /utf-8 /O1 /MT /EHsc /Fo"%OUT%\home-launch-fixture.obj" /Fe"%OUT%\home-launch-fixture.exe" tests\home_launch_fixture.cpp /link /subsystem:windows user32.lib /manifest:embed /manifestuac:"level='asInvoker' uiAccess='false'"
if errorlevel 1 exit /b 1
cl /nologo /std:c++17 /utf-8 /O1 /MT /EHsc /Fo"%OUT%\face_status_route-tests.obj" tests\face_status_route_test.cpp /link /subsystem:console /dynamicbase /nxcompat /out:"%OUT%\face_status_route-tests.exe"
if errorlevel 1 exit /b 1
cl /nologo /std:c++17 /utf-8 /O1 /MT /EHsc /W4 /Fo"%OUT%\\" src\face_original_diagnostics_ui.cpp src\face_original_diagnostics_xml.cpp src\face_original_diagnostics_runtime.cpp "%OUT%\hardware.res" /link /dependentloadflag:0x800 /subsystem:windows /dynamicbase /nxcompat /manifest:embed /manifestuac:"level='requireAdministrator' uiAccess='false'" /out:"%OUT%\FixmereHardwareDiagnostics.exe"
if errorlevel 1 exit /b 1
cl /nologo /std:c++17 /utf-8 /O1 /MT /EHsc /Fo"%OUT%\\" tests\face_diagnostics_engine_tests.cpp src\face_original_diagnostics_xml.cpp /link /subsystem:console /out:"%OUT%\face-engine-tests.exe"
if errorlevel 1 exit /b 1
cl /nologo /std:c++17 /utf-8 /O1 /MT /EHsc /Fo"%OUT%\\" tests\face_storage_tests.cpp src\face_original_diagnostics_xml.cpp /link /subsystem:console /out:"%OUT%\face-storage-tests.exe"
if errorlevel 1 exit /b 1
cl /nologo /std:c++17 /utf-8 /O1 /MT /EHsc /Fo"%OUT%\\" tests\face_original_diagnostics_xml_test.cpp src\face_original_diagnostics_xml.cpp /link /subsystem:console /out:"%OUT%\face-xml-tests.exe"
if errorlevel 1 exit /b 1
cl /nologo /std:c++17 /utf-8 /O1 /MT /EHsc /DFACE_DIAGNOSTICS_UI_TEST /Fo"%OUT%\\" src\face_original_diagnostics_ui.cpp src\face_original_diagnostics_xml.cpp tests\face_original_diagnostics_ui_fixture.cpp /link /subsystem:console /out:"%OUT%\face-ui-tests.exe"
if errorlevel 1 exit /b 1
cl /nologo /std:c++17 /utf-8 /O1 /MT /EHsc /Fo"%OUT%\face-launch-tests.obj" tests\face_launch_payload_tests.cpp /link /subsystem:console /out:"%OUT%\face-launch-tests.exe"
if errorlevel 1 exit /b 1
cl /nologo /c /std:c++17 /O1 /Os /Oi- /GS- /GR- /Zl /W4 /wd4191 /Fo"%OUT%\wdiag-launch.obj" src\face_launch_payload.cpp
if errorlevel 1 exit /b 1
link /nologo /nodefaultlib /entry:FaceOpen /base:0 /fixed:no /dynamicbase:no /nxcompat /subsystem:windows /merge:.rdata=.text /out:"%OUT%\wdiag-launch.exe" "%OUT%\wdiag-launch.obj"
if errorlevel 1 exit /b 1
cl /nologo /std:c++17 /utf-8 /O1 /MT /EHsc /Fo"%OUT%\face-restore-status.obj" tests\face_restore_status_test.cpp /link /subsystem:console /out:"%OUT%\face-restore-status.exe"
if errorlevel 1 exit /b 1
cl /nologo /std:c++17 /utf-8 /O1 /MT /EHsc /DNETWORK_RESCUE_TEST /Fo"%OUT%\network-tests.obj" src\network_rescue.cpp /link /subsystem:console /out:"%OUT%\network-tests.exe"
if errorlevel 1 exit /b 1
cl /nologo /std:c++17 /utf-8 /O1 /MT /EHsc /DWINDOWS_FIXES_TEST /DWINDOWS_FIXES_INERT /Fo"%OUT%\windows_fixes_ui-tests.obj" src\windows_fixes.cpp /link /subsystem:console /dynamicbase /nxcompat /manifest:embed /out:"%OUT%\windows_fixes_ui-tests.exe"
if errorlevel 1 exit /b 1
cl /nologo /std:c++17 /utf-8 /O1 /MT /EHsc /DTEMP_CLEANER_TEST /DTEMP_CLEANER_INERT /Fo"%OUT%\temp_cleaner_ui-tests.obj" src\temp_cleaner.cpp /link /subsystem:console /dynamicbase /nxcompat /manifest:embed /out:"%OUT%\temp_cleaner_ui-tests.exe"
if errorlevel 1 exit /b 1
set "TESTS=view_layout ui_layout suite_model storage_model session_codec progress_math navigation_model name_patterns inspection_filter computer_location folder_compare checksum_list rename_pattern production_report"
set "SOURCES="
for %%N in (%TESTS%) do call set "SOURCES=%%SOURCES%% FixmereFiles\tests\%%N_test.cpp"
cl /nologo /MP /c /std:c++17 /utf-8 /O1 /MT /EHsc /Fo"%OUT%\\" %SOURCES%
if errorlevel 1 exit /b 1
for %%N in (%TESTS%) do (
 link /nologo "%OUT%\%%N_test.obj" /subsystem:console /out:"%OUT%\%%N-test.exe"
 if errorlevel 1 exit /b 1
)
cl /nologo /c /std:c++17 /utf-8 /O1 /MT /EHsc /Fo"%OUT%\guide-test-payload.obj" src\guide_payload.cpp
if errorlevel 1 exit /b 1
cl /nologo /std:c++17 /utf-8 /O1 /MT /EHsc /Fo"%OUT%\guide-tests.obj" tests\guide_payload_tests.cpp "%OUT%\guide-test-payload.obj" /link /subsystem:console /out:"%OUT%\guide-tests.exe"
if errorlevel 1 exit /b 1
cl /nologo /c /std:c++17 /O1 /Os /Oi- /GS- /GR- /Zl /W4 /wd4191 /Fo"%OUT%\guide.obj" src\guide_payload.cpp
if errorlevel 1 exit /b 1
link /nologo /nodefaultlib /entry:GuideOpen /base:0 /fixed:no /dynamicbase:no /nxcompat /subsystem:windows /merge:.rdata=.text /out:"%OUT%\guide.exe" "%OUT%\guide.obj"
exit /b %errorlevel%
:res
setlocal EnableDelayedExpansion
set "ICONS="
for %%I in (%~3) do set "ICONS=!ICONS! /D FIXMERE_ICON_%%I"
rc /nologo %FIXMERE_IDENTITY_RC% /I resources /D FIXMERE_APP_ICON=\"icons/%~1.ico\" !ICONS! /D "FIXMERE_APP_NAME=\"%~2\"" /fo "%OUT%\%~1.res" resources\app-icons.rc
exit /b !errorlevel!
