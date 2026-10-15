// SPDX-FileCopyrightText: Copyright 2026 shadPS4 Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <cstdlib>
#include <cstdint>
#include <string_view>

namespace Common::Uncharted {

inline std::string_view EnvironmentValue(const char* primary, const char* compatibility) {
    if (const char* value = std::getenv(primary); value && *value) {
        return value;
    }
    if (const char* value = std::getenv(compatibility); value && *value) {
        return value;
    }
    return {};
}

inline bool IsUncharted1ExecutableSelected() {
    const auto executable = EnvironmentValue("UNCHARTED_EXEC_PATH", "BB_EXEC_PATH");
    if (executable != "/app0/eboot.bin") {
        return false;
    }
    const auto title_id = EnvironmentValue("UNCHARTED_TITLE_ID", "BB_TITLE_ID");
    return title_id == "CUSA03280" || title_id == "CUSA02320" || title_id == "CUSA02343" ||
           title_id == "CUSA02344";
}

inline bool IsUncharted2ExecutableSelected() {
    const auto executable = EnvironmentValue("UNCHARTED_EXEC_PATH", "BB_EXEC_PATH");
    if (executable == "/app0/big2-ps4_Shipping.elf") {
        return true;
    }
    return executable == "/app0/eboot.bin" &&
           EnvironmentValue("UNCHARTED_TITLE_ID", "BB_TITLE_ID") == "CUSA03281";
}

inline bool IsUncharted3ExecutableSelected() {
    const auto executable = EnvironmentValue("UNCHARTED_EXEC_PATH", "BB_EXEC_PATH");
    if (executable == "/app0/big3-ps4_Shipping.elf") {
        return true;
    }
    return executable == "/app0/eboot.bin" &&
           EnvironmentValue("UNCHARTED_TITLE_ID", "BB_TITLE_ID") == "CUSA03282";
}

} // namespace Common::Uncharted
