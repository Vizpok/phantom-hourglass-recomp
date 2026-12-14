// A file written whole or not at all: through a temporary one beside it, so a crash, a full disk or a file that may not
// be changed never leaves a half-written save (nor the temporary one).
// Header only, standard library only (tests/test_controls.cpp).
#pragma once

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <vector>

namespace ph {

// Writes `data` to `p` (creating its folders) via `p` + ".tmp", renamed over `p` once it is all there. True: written;
// false: `p` is as it was and the temporary file is gone.
inline bool write_file_atomic(const std::filesystem::path& p, const std::vector<uint8_t>& data) {
    std::error_code ec;
    std::filesystem::create_directories(p.parent_path(), ec);
    std::filesystem::path tmp = p;
    tmp += ".tmp";
    bool ok = false;
    {
        std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
        if (!f) return false;
        f.write(reinterpret_cast<const char*>(data.data()), std::streamsize(data.size()));
        f.close();  // (the last of it is written here: a full disk may say so only now)
        ok = !f.fail();
    }
    // (and as much is there as was written)
    if (ok) ok = std::filesystem::file_size(tmp, ec) == data.size() && !ec;
    if (ok) {
        std::filesystem::rename(tmp, p, ec);
        ok = !ec;
    }
    if (!ok) std::filesystem::remove(tmp, ec);
    return ok;
}

}  // namespace ph
