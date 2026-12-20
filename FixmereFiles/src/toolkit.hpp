#pragma once
#include "tools.hpp"
// Opens another Fixmere program from Fixmere Files: a second Fixmere Files window, Fixmere Home or Processes.
enum class SuiteApp { Files, Home, Processes };
bool FixmereHomeAvailable();
bool LaunchSuiteApplication(HWND owner,SuiteApp target);

