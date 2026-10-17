// SPDX-FileCopyrightText: Copyright 2024 shadPS4 Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include "common/types.h"

namespace Common {

void* GetXmmPointer(void* ctx, u8 index);

void* GetRip(void* ctx);

void IncrementRip(void* ctx, u64 length);

bool IsWriteError(void* ctx);

// SRT code reserves r8 for its recovery epilogue and r9 for its entry stack pointer.
// Abort this invocation, without permanently changing cached code.
bool RecoverSrtReadFault(void* ctx);

} // namespace Common
