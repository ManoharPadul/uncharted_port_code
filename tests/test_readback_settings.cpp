// SPDX-License-Identifier: GPL-2.0-or-later
#include <cassert>
#include <cstdlib>
#include "core/emulator_settings.h"

int main(int argc, char** argv) {
    assert(argc == 2);
    const auto expected = static_cast<u32>(std::strtoul(argv[1], nullptr, 10));
    assert(EmulatorSettingsImpl::GetInstance()->GetReadbacksMode() == expected);
}
