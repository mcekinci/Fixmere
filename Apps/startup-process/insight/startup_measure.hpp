#pragma once
#include "../ui/controller.hpp"
namespace startup_insight {
std::vector<Record> readRecords();
Timing readTiming();
// Adds the measured use, the advice and the start times to a list whose publishers were already read.
void fill(startup_ui::Inventory&,const std::function<bool()>& stop={});
void advise(startup_ui::Inventory&,const std::vector<Record>&);
}
