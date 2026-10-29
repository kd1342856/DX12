#pragma once
#include <cstdint>
#include <string>

//=============================
//
// メモリ確保の回数
//
//   グローバルの operator new / delete を置き換え(AllocationCounter.cpp)、operator new が
//   呼ばれた回数をスレッドごとと全体で数える。中身は malloc / free(既定の new と同じ)。
//   malloc を直接呼ぶ確保(ImGui など)や、DLL の中の確保は数えない。
//   Profiler は CPU 区間の前後の差を取り、区間の中で何回確保したかを出す。
//
//   どこで確保しているかを調べるときは、StartCapture と StopCapture の間の確保の呼び出し元
//   (スタック)を記録し、BuildCaptureReport で場所ごとにまとめる。記録するのは呼んだスレッドだけ。
//
//=============================
namespace AllocationCounter
{
    // このスレッドで operator new した回数(起動からの合計)
    uint64_t GetThreadCount();
    // 全スレッドで operator new した回数(起動からの合計)
    uint64_t GetTotalCount();

    // このスレッドの確保の呼び出し元の記録を始める・止める(前の記録は消える)
    void StartCapture();
    void StopCapture();
    bool IsCapturing();
    // 記録した呼び出し元を、場所(関数と行)ごとに数えて、多い順に並べた文字列にする。
    // シンボルを引くので重い。止めた後に呼ぶ
    std::string BuildCaptureReport(int maxSites);
}
