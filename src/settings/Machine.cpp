#include "settings/Machine.h"

#include <QFile>
#include <QSysInfo>

#ifdef _WIN32
#include <windows.h>
#include <dxgi1_4.h>
#include <psapi.h>
#include <wrl/client.h>
#else
#include <unistd.h>
#endif

namespace e360 {

QVariantMap Machine::look() const {
    QVariantMap out{{"system", QSysInfo::prettyProductName()}, {"memory", 0.0}, {"used", 0.0}, {"card", QString()}, {"cardMemory", 0.0}, {"cardUsed", 0.0}};
#ifdef _WIN32
    MEMORYSTATUSEX all{};
    all.dwLength = sizeof all;
    if (GlobalMemoryStatusEx(&all)) out["memory"] = double(all.ullTotalPhys) / 1048576;
    PROCESS_MEMORY_COUNTERS mine{};
    if (GetProcessMemoryInfo(GetCurrentProcess(), &mine, sizeof mine)) out["used"] = double(mine.WorkingSetSize) / 1048576;
    using Microsoft::WRL::ComPtr;
    ComPtr<IDXGIFactory1> factory;
    ComPtr<IDXGIAdapter1> adapter;
    if (SUCCEEDED(CreateDXGIFactory1(IID_PPV_ARGS(&factory))) && SUCCEEDED(factory->EnumAdapters1(0, &adapter))) {
        DXGI_ADAPTER_DESC1 about{};
        if (SUCCEEDED(adapter->GetDesc1(&about))) {
            out["card"] = QString::fromWCharArray(about.Description);
            out["cardMemory"] = double(about.DedicatedVideoMemory) / 1048576;
        }
        ComPtr<IDXGIAdapter3> newer;
        DXGI_QUERY_VIDEO_MEMORY_INFO now{};
        if (SUCCEEDED(adapter.As(&newer)) && SUCCEEDED(newer->QueryVideoMemoryInfo(0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, &now)))
            out["cardUsed"] = double(now.CurrentUsage) / 1048576;
    }
#else
    const double page = double(sysconf(_SC_PAGESIZE));
    out["memory"] = double(sysconf(_SC_PHYS_PAGES)) * page / 1048576;
    if (QFile f("/proc/self/statm"); f.open(QIODevice::ReadOnly)) out["used"] = f.readAll().split(' ').value(1).toDouble() * page / 1048576;
#endif
    return out;
}

}  // namespace e360
