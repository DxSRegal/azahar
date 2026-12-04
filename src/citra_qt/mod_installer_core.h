// Copyright 2026 Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#pragma once

#include <cstdint>
#include <filesystem>
#include <vector>

namespace ModInstaller {

enum class Kind { Mod, Textures };

struct Candidate {
    std::filesystem::path root;
    Kind kind;
};

/// Searches a folder (e.g. an extracted download) for installable mods and texture packs.
std::vector<Candidate> Scan(const std::filesystem::path& source);

/// True if the path below `source` names a title ID different from `program_id`.
bool HasForeignTitleId(const std::filesystem::path& source, const std::filesystem::path& root,
                       std::uint64_t program_id);

/**
 * Installs a candidate into `target` (load/mods/<ID> or load/textures/<ID>).
 * Replaced files are moved into a new "<target>.backup-N" folder, never deleted.
 * Throws std::filesystem::filesystem_error on failure.
 */
void Install(const Candidate& candidate, const std::filesystem::path& target);

} // namespace ModInstaller
