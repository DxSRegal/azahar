// Copyright 2026 Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#pragma once

#include "common/common_types.h"

class QWidget;

namespace ModInstaller {

/// Asks for an extracted mod or texture pack folder and installs it for the given title.
void RunDialog(QWidget* parent, u64 program_id);

} // namespace ModInstaller
