#pragma once
#include "tools.hpp"
// Opens another Fixmere program from Fixmere Files: a second Fixmere Files window, Fixmere Home, Processes or Fixmere Uninstaller.
enum class SuiteApp { Files, Home, Processes, Uninstaller };
bool FixmereHomeAvailable();
bool FixmereUninstallerAvailable(); // also in the standalone File Manager
bool LaunchSuiteApplication(HWND owner,SuiteApp target);

