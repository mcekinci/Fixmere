#pragma once
#include "../ui/controller.hpp"
namespace startup_app {
struct Options {startup_ui::View view=startup_ui::View::Locations;bool preview=false,restoreDelays=false;};
inline bool options(const std::vector<std::wstring>& args,Options& output){Options next;bool page=false;for(std::size_t i=0;i<args.size();++i){if(args[i]==L"--restore-delays"){if(args.size()!=1)return false;next.restoreDelays=true;}else if(args[i]==L"--preview"){if(next.preview)return false;next.preview=true;}else if(args[i]==L"--page"){if(page||++i==args.size())return false;page=true;if(args[i]==L"startup")next.view=startup_ui::View::Locations;else if(args[i]==L"undo")next.view=startup_ui::View::Undo;else return false;}else return false;}output=next;return true;}
}
