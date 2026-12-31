#pragma once
#include <windows.h>
// A UTC file time as local time, with the clock offset of that date. FileTimeToLocalFileTime uses today's offset, so a
// summer date read in winter came out an hour off.
inline bool localTime(const FILETIME& utc,SYSTEMTIME& local){
 SYSTEMTIME universal{};
 return FileTimeToSystemTime(&utc,&universal)&&SystemTimeToTzSpecificLocalTime(nullptr,&universal,&local);
}
