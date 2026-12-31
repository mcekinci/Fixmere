#pragma once
// The speed of a running transfer: what the transfer bar shows as "Speed" and "highest", and the line over the whole job.
// As in Windows, the line runs from left to right with the progress: half done is half way.
#include <algorithm>
#include <vector>
class SpeedTrace {
    struct Mark { unsigned long long bytes; unsigned long ms; };
    std::vector<Mark> marks;                  // the last 2 seconds; the shown speed is their average, so one cached file does not make a peak
public:
    struct Point { double at; unsigned long long speed; }; // at: 0 is the start of the transfer, 1 its end
    static constexpr unsigned Steps=240;                   // readings within one step of the progress become their average
private:
    std::vector<Point> line; unsigned step=0,readings=0; unsigned long next=500; unsigned long long now=0,top=0;
public:
    void Clear() { *this=SpeedTrace(); }
    // bytes and ms (without pauses) since the job began; at: the part of the job that is done.
    void Add(unsigned long long bytes,unsigned long ms,double at) {
        if (!marks.empty() && ms<marks.back().ms) return;
        if (marks.empty()) marks.push_back({0,0});
        marks.push_back({bytes,ms});
        while (marks.size()>2 && ms-marks[1].ms>=2000) marks.erase(marks.begin());
        const unsigned long span=ms-marks.front().ms;
        if (ms<next || span<500) return;
        now=bytes>marks.front().bytes ? (bytes-marks.front().bytes)*1000/span : 0; // a file that failed half way takes its bytes back
        top=std::max(top,now);
        next=ms+500;
        if (line.empty()) { line.push_back({0,now}); line.push_back({0,now}); }
        at=std::min(1.0,std::max(at,line.back().at)); // a file that failed takes nothing off the line
        const auto reached=static_cast<unsigned>(at*Steps);
        if (reached!=step) { line.push_back({at,now}); step=reached; readings=1; }
        else { Point& p=line.back(); p.speed=(p.speed*readings+now)/(readings+1); ++readings; p.at=at; }
    }
    unsigned long long Now() const { return now; }
    unsigned long long Highest() const { return top; }
    const std::vector<Point>& Line() const { return line; }
};
