#include "../../../Pch.h"
#include "AllocationCounter.h"
#include <new>
#include <cstdlib>
#include <malloc.h>
#include <dbghelp.h>

#pragma comment(lib, "dbghelp.lib")

namespace
{
    thread_local uint64_t t_allocCount = 0;
    std::atomic<uint64_t> g_totalAllocCount = 0;

    // 呼び出し元の記録。確保の中では確保できないので、固定の大きさの配列に書く
    constexpr int kMaxCapturedAllocations = 8192;
    constexpr int kCaptureDepth = 24;
    thread_local bool t_isCapturing = false;
    void* g_capturedFrames[kMaxCapturedAllocations][kCaptureDepth] = {};
    uint16_t g_capturedFrameCounts[kMaxCapturedAllocations] = {};
    int g_capturedCount = 0;
    int g_droppedCount = 0;

    void CountAllocation()
    {
        ++t_allocCount;
        g_totalAllocCount.fetch_add(1, std::memory_order_relaxed);
        if (t_isCapturing)
        {
            if (g_capturedCount < kMaxCapturedAllocations)
            {
                const int captureIndex = g_capturedCount++;
                g_capturedFrameCounts[captureIndex] = RtlCaptureStackBackTrace(0, kCaptureDepth, g_capturedFrames[captureIndex], nullptr);
            }
            else
            {
                ++g_droppedCount;
            }
        }
    }

    void* Allocate(std::size_t size)
    {
        CountAllocation();
        // 0 バイトでも、ほかと違うポインタを返す決まり
        return std::malloc(size ? size : 1);
    }

    void* AllocateAligned(std::size_t size, std::align_val_t alignment)
    {
        CountAllocation();
        return _aligned_malloc(size ? size : 1, static_cast<std::size_t>(alignment));
    }

    // 呼び出し元を探すときに飛ばす関数(確保そのものと、標準ライブラリの中)
    bool IsAllocatorInternal(const char* pSymbolName)
    {
        return std::strncmp(pSymbolName, "std::", 5) == 0 || std::strncmp(pSymbolName, "operator new", 12) == 0
            || std::strstr(pSymbolName, "AllocationCounter") != nullptr || std::strstr(pSymbolName, "anonymous namespace") != nullptr
            || std::strncmp(pSymbolName, "RtlCaptureStackBackTrace", 24) == 0;
    }
}

uint64_t AllocationCounter::GetThreadCount()
{
    return t_allocCount;
}

uint64_t AllocationCounter::GetTotalCount()
{
    return g_totalAllocCount.load(std::memory_order_relaxed);
}

void AllocationCounter::StartCapture()
{
    g_capturedCount = 0;
    g_droppedCount = 0;
    t_isCapturing = true;
}

void AllocationCounter::StopCapture()
{
    t_isCapturing = false;
}

bool AllocationCounter::IsCapturing()
{
    return t_isCapturing;
}

std::string AllocationCounter::BuildCaptureReport(int maxSites)
{
    // 記録している間に作る文字列などの確保は、記録に入れない
    const bool wasCapturing = t_isCapturing;
    t_isCapturing = false;

    HANDLE process = GetCurrentProcess();
    SymSetOptions(SymGetOptions() | SYMOPT_UNDNAME | SYMOPT_DEFERRED_LOADS | SYMOPT_LOAD_LINES);
    // Tracy が先に初期化していると失敗するが、その場合もシンボルは引ける
    SymInitialize(process, nullptr, TRUE);

    struct Site
    {
        std::string function;
        std::string location;  // ファイル名:行
        std::string via;       // すぐ内側の標準ライブラリの関数(どの入れ物の確保か)
        int count = 0;
    };
    std::vector<Site> sites;

    alignas(SYMBOL_INFO) char symbolBuffer[sizeof(SYMBOL_INFO) + 512] = {};
    SYMBOL_INFO* pSymbol = reinterpret_cast<SYMBOL_INFO*>(symbolBuffer);
    for (int captureIndex = 0; captureIndex < g_capturedCount; ++captureIndex)
    {
        std::string via;
        std::string function = "(unknown)";
        std::string location;
        for (int frameIndex = 0; frameIndex < g_capturedFrameCounts[captureIndex]; ++frameIndex)
        {
            const DWORD64 address = reinterpret_cast<DWORD64>(g_capturedFrames[captureIndex][frameIndex]);
            std::memset(symbolBuffer, 0, sizeof(symbolBuffer));
            pSymbol->SizeOfStruct = sizeof(SYMBOL_INFO);
            pSymbol->MaxNameLen = 511;
            DWORD64 displacement = 0;
            if (!SymFromAddr(process, address, &displacement, pSymbol))
            {
                continue;
            }
            if (IsAllocatorInternal(pSymbol->Name))
            {
                if (std::strncmp(pSymbol->Name, "std::", 5) == 0)
                {
                    via = pSymbol->Name;
                }
                continue;
            }
            function = pSymbol->Name;
            IMAGEHLP_LINE64 line = {};
            line.SizeOfStruct = sizeof(line);
            DWORD lineDisplacement = 0;
            if (SymGetLineFromAddr64(process, address, &lineDisplacement, &line))
            {
                const char* pFileName = std::strrchr(line.FileName, '\\');
                location = std::string(pFileName ? pFileName + 1 : line.FileName) + ":" + std::to_string(line.LineNumber);
            }
            break;
        }
        // 標準ライブラリの関数名はテンプレートの引数で長くなるので、先頭だけ残す
        if (via.size() > 80)
        {
            via = via.substr(0, 80) + "...";
        }

        auto it = std::find_if(sites.begin(), sites.end(), [&](const Site& site)
        {
            return site.function == function && site.location == location && site.via == via;
        });
        if (it == sites.end())
        {
            sites.push_back({ function, location, via, 1 });
        }
        else
        {
            it->count++;
        }
    }

    std::sort(sites.begin(), sites.end(), [](const Site& lhs, const Site& rhs)
    {
        return lhs.count > rhs.count;
    });

    std::string report = "allocations: " + std::to_string(g_capturedCount);
    if (g_droppedCount > 0)
    {
        report += " (+" + std::to_string(g_droppedCount) + " not recorded)";
    }
    report += "\n";
    const int siteCount = (std::min)(static_cast<int>(sites.size()), maxSites);
    for (int siteIndex = 0; siteIndex < siteCount; ++siteIndex)
    {
        const Site& site = sites[siteIndex];
        char line[64];
        snprintf(line, sizeof(line), "%6d  ", site.count);
        report += line + site.function;
        if (!site.location.empty())
        {
            report += "  (" + site.location + ")";
        }
        if (!site.via.empty())
        {
            report += "  [" + site.via + "]";
        }
        report += "\n";
    }

    t_isCapturing = wasCapturing;
    return report;
}

// ---------------------------------------------------------------
// グローバルの operator new / delete の置き換え。
// 置き換えるときは、普通の形と配列の形、nothrow、アライメント指定の組をすべて同じ確保の仕方にそろえる
// ---------------------------------------------------------------
void* operator new(std::size_t size)
{
    void* pMemory = Allocate(size);
    if (!pMemory)
    {
        throw std::bad_alloc();
    }
    return pMemory;
}

void* operator new[](std::size_t size)
{
    void* pMemory = Allocate(size);
    if (!pMemory)
    {
        throw std::bad_alloc();
    }
    return pMemory;
}

void* operator new(std::size_t size, const std::nothrow_t&) noexcept
{
    return Allocate(size);
}

void* operator new[](std::size_t size, const std::nothrow_t&) noexcept
{
    return Allocate(size);
}

void operator delete(void* pMemory) noexcept
{
    std::free(pMemory);
}

void operator delete[](void* pMemory) noexcept
{
    std::free(pMemory);
}

void operator delete(void* pMemory, std::size_t) noexcept
{
    std::free(pMemory);
}

void operator delete[](void* pMemory, std::size_t) noexcept
{
    std::free(pMemory);
}

void operator delete(void* pMemory, const std::nothrow_t&) noexcept
{
    std::free(pMemory);
}

void operator delete[](void* pMemory, const std::nothrow_t&) noexcept
{
    std::free(pMemory);
}

void* operator new(std::size_t size, std::align_val_t alignment)
{
    void* pMemory = AllocateAligned(size, alignment);
    if (!pMemory)
    {
        throw std::bad_alloc();
    }
    return pMemory;
}

void* operator new[](std::size_t size, std::align_val_t alignment)
{
    void* pMemory = AllocateAligned(size, alignment);
    if (!pMemory)
    {
        throw std::bad_alloc();
    }
    return pMemory;
}

void* operator new(std::size_t size, std::align_val_t alignment, const std::nothrow_t&) noexcept
{
    return AllocateAligned(size, alignment);
}

void* operator new[](std::size_t size, std::align_val_t alignment, const std::nothrow_t&) noexcept
{
    return AllocateAligned(size, alignment);
}

void operator delete(void* pMemory, std::align_val_t) noexcept
{
    _aligned_free(pMemory);
}

void operator delete[](void* pMemory, std::align_val_t) noexcept
{
    _aligned_free(pMemory);
}

void operator delete(void* pMemory, std::size_t, std::align_val_t) noexcept
{
    _aligned_free(pMemory);
}

void operator delete[](void* pMemory, std::size_t, std::align_val_t) noexcept
{
    _aligned_free(pMemory);
}

void operator delete(void* pMemory, std::align_val_t, const std::nothrow_t&) noexcept
{
    _aligned_free(pMemory);
}

void operator delete[](void* pMemory, std::align_val_t, const std::nothrow_t&) noexcept
{
    _aligned_free(pMemory);
}
