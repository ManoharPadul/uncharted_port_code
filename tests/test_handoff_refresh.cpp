// SPDX-License-Identifier: GPL-2.0-or-later
#include <array>
#include <cassert>
#include <cstdio>
#include <utility>
#include <vector>
#include "video_core/buffer_cache/handoff_policy.h"

int main() {
    VideoCore::CpuHandoffRefresh refresh;
    refresh.Preserve(0x2fff, 0x3001); // tiny GPU write spans two tracker pages
    refresh.Preserve(0x5100, 0x5200); // tracker-owned page
    refresh.Preserve(0x7000, 0x8000); // unresolved shadow
    std::vector<std::pair<u64,u64>> cpu;
    refresh.ForEachCpuRange(0x1000,0x9000,[&](u64 begin,u64 end) {
        cpu.emplace_back(begin,end);
    });
    const std::vector<std::pair<u64,u64>> expected={
        {0x1000,0x2000},{0x4000,0x5000},{0x6000,0x7000},{0x8000,0x9000}};
    assert(cpu==expected);
    // Do not visit preserved-only, empty or reversed ranges.
    for (auto [begin,end] : std::array{std::pair{0x2000ull,0x4000ull},
                                     std::pair{0x3000ull,0x3000ull},
                                     std::pair{0x4000ull,0x2000ull}}) {
        refresh.ForEachCpuRange(begin,end,[](u64,u64) { assert(false); });
    }
    // A whole resident range stays CPU-owned without GPU/shadow exclusions.
    VideoCore::CpuHandoffRefresh clean;
    unsigned calls=0;
    clean.ForEachCpuRange(0x1000,0x9000,[&](u64 begin,u64 end) {
        assert(begin==0x1000 && end==0x9000); ++calls;
    });
    assert(calls==1);
    std::puts("Handoff CPU refresh: GPU-page/shadow exclusion and clean ranges PASS");
}
