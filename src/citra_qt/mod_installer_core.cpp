// Copyright 2026 Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <algorithm>
#include <cctype>
#include <string>
#include <system_error>
#include "citra_qt/mod_installer_core.h"

namespace fs = std::filesystem;

namespace ModInstaller {
namespace {

// Entries the loader in core/file_sys/ncch_container.cpp reads from load/mods/<ID>.
constexpr const char* MOD_ENTRIES[] = {"code.bps",  "code.ips",   "code.bin",     "exheader.bin",
                                       "icon.bin",  "banner.bnr", "logo.bcma.lz", "romfs",
                                       "romfs_ext", "exefs"};

std::string Lower(const fs::path& path) {
    const auto u8 = path.u8string();
    std::string out(u8.begin(), u8.end());
    std::transform(out.begin(), out.end(), out.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return out;
}

bool IsTitleId(const std::string& name) {
    return name.size() == 16 && name.rfind("0004", 0) == 0 &&
           std::all_of(name.begin(), name.end(),
                       [](unsigned char c) { return std::isxdigit(c) != 0; });
}

bool IsModRoot(const fs::path& dir) {
    for (const char* name : {"code.bps", "code.ips", "code.bin", "exheader.bin"}) {
        if (fs::is_regular_file(dir / name))
            return true;
    }
    for (const char* name : {"romfs", "romfs_ext", "exefs"}) {
        if (fs::is_directory(dir / name))
            return true;
    }
    return false;
}

bool IsTextureRoot(const fs::path& dir) {
    return fs::is_regular_file(dir / "pack.json") ||
           (IsTitleId(Lower(dir.filename())) && Lower(dir.parent_path().filename()) == "textures");
}

void ScanDir(const fs::path& dir, int depth, std::vector<Candidate>& out) {
    if (IsModRoot(dir)) {
        out.push_back({dir, Kind::Mod});
        return;
    }
    if (IsTextureRoot(dir)) {
        out.push_back({dir, Kind::Textures});
        return;
    }
    if (depth >= 6)
        return;
    for (const auto& entry : fs::directory_iterator(dir)) {
        if (entry.is_directory() && !entry.is_symlink())
            ScanDir(entry.path(), depth + 1, out);
    }
}

bool HasImages(const fs::path& dir) {
    for (const auto& entry : fs::recursive_directory_iterator(dir)) {
        const auto ext = Lower(entry.path().extension());
        if (entry.is_regular_file() && (ext == ".png" || ext == ".dds"))
            return true;
    }
    return false;
}

fs::path FreeSibling(const fs::path& target, const char* suffix) {
    for (int i = 1;; ++i) {
        fs::path candidate = target;
        candidate += suffix + std::to_string(i);
        if (!fs::exists(candidate))
            return candidate;
    }
}

void MoveToBackup(const fs::path& target, const fs::path& backup, const fs::path& relative) {
    if (!fs::exists(target / relative))
        return;
    fs::create_directories((backup / relative).parent_path());
    fs::rename(target / relative, backup / relative);
}

void MergeFile(const fs::path& file, const fs::path& target, const fs::path& backup,
               const fs::path& relative) {
    MoveToBackup(target, backup, relative);
    fs::create_directories((target / relative).parent_path());
    fs::copy_file(file, target / relative);
}

bool Contains(const fs::path& parent, const fs::path& child) {
    const auto rel = fs::weakly_canonical(child).lexically_relative(fs::weakly_canonical(parent));
    return !rel.empty() && *rel.begin() != "..";
}

} // namespace

std::vector<Candidate> Scan(const fs::path& source) {
    std::vector<Candidate> out;
    ScanDir(source, 0, out);
    // Texture packs without pack.json: take the selected folder itself.
    if (out.empty() && HasImages(source))
        out.push_back({source, Kind::Textures});
    return out;
}

bool HasForeignTitleId(const fs::path& source, const fs::path& root, std::uint64_t program_id) {
    constexpr char digits[] = "0123456789abcdef";
    std::string own(16, '0');
    for (int i = 15; i >= 0; --i, program_id >>= 4)
        own[i] = digits[program_id & 0xF];

    // Only look at the selected folder and what is below it.
    fs::path relative = source.filename() / root.lexically_relative(source);
    return std::any_of(relative.begin(), relative.end(), [&own](const fs::path& part) {
        const auto name = Lower(part);
        return IsTitleId(name) && name != own;
    });
}

void Install(const Candidate& candidate, const fs::path& destination) {
    // A trailing separator would put the backup folder inside the target.
    const fs::path target = destination.has_filename() ? destination : destination.parent_path();
    const fs::path& root = candidate.root;
    if (Contains(root, target) || Contains(target, root)) {
        throw fs::filesystem_error("source and target overlap", root, target,
                                   std::make_error_code(std::errc::invalid_argument));
    }
    const fs::path backup = FreeSibling(target, ".backup-");

    if (candidate.kind == Kind::Textures) {
        // Texture packs are replaced as a whole. Copy first, so a failed copy changes nothing.
        const fs::path staging = FreeSibling(target, ".installing-");
        fs::create_directories(staging);
        fs::copy(root, staging, fs::copy_options::recursive | fs::copy_options::skip_symlinks);
        if (fs::exists(target))
            fs::rename(target, backup);
        fs::rename(staging, target);
        return;
    }

    // An old code patch could take priority over the new one, so move all of them away.
    const bool has_code = [&root] {
        for (const char* name : {"code.bps", "code.ips", "exefs/code.bps", "exefs/code.ips"}) {
            if (fs::exists(root / name))
                return true;
        }
        return false;
    }();
    if (has_code) {
        for (const char* name : {"code.bps", "code.ips", "exefs/code.bps", "exefs/code.ips"})
            MoveToBackup(target, backup, name);
    }

    fs::create_directories(target);
    for (const char* name : MOD_ENTRIES) {
        const fs::path source = root / name;
        if (fs::is_regular_file(source)) {
            MergeFile(source, target, backup, name);
        } else if (fs::is_directory(source)) {
            for (const auto& entry : fs::recursive_directory_iterator(source)) {
                if (entry.is_regular_file() && !entry.is_symlink()) {
                    MergeFile(entry.path(), target, backup, entry.path().lexically_relative(root));
                }
            }
        }
    }
}

} // namespace ModInstaller
