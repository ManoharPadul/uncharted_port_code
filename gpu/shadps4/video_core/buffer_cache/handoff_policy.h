// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "common/interval_set.h"

namespace VideoCore {
// Tracker state is page-granular: exclude the whole page even for a tiny GPU
// write, and exclude every unresolved shadow. Never reupload those from stale RAM.
class CpuHandoffRefresh {
public:
    static constexpr u64 PageBytes = 4096;
    void Preserve(u64 begin, u64 end) {
        if (begin >= end) return;
        protected_pages.Add({begin & ~(PageBytes - 1),
                             ((end - 1) & ~(PageBytes - 1)) + PageBytes});
    }
    void ForEachCpuRange(u64 begin, u64 end, auto&& callback) const {
        protected_pages.ForEachGap(begin, end, callback);
    }
private:
    IntervalList<> protected_pages;
};
} // namespace VideoCore
