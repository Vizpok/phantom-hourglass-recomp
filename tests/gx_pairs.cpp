// Bench tool: pairs two GX scenes dumped by --gx-dump-at-frame (gx_scene_prev.txt, then gx_scene.txt) the way frame
// interpolation does (runtime/src/gx_match.cpp) and lists the chunks of the new scene with object matrices that pair
// with nothing, with the nearest chunk of the old scene by place.
//
//   gx_pairs <gx_scene_prev.txt> <gx_scene.txt>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <set>
#include <sstream>
#include <string>
#include <vector>

#include "gx_match.hpp"

using ntr::gx::Entry;

namespace {

bool load(const char* path, std::vector<Entry>& out) {
    std::ifstream f(path);
    if (!f) return false;
    std::string line;
    while (std::getline(f, line)) {
        if (line.empty() || line[0] == '#') continue;
        std::istringstream ss(line);
        std::string index, mode, op, p;
        ss >> index >> mode >> op;
        const uint8_t code = uint8_t(std::strtoul(op.c_str(), nullptr, 16));
        while (ss >> p) {
            if (p[0] == '*') p.erase(0, 1);
            out.push_back({code, uint32_t(std::strtoul(p.c_str(), nullptr, 16))});
        }
    }
    return true;
}

struct Info {
    size_t first = 0, entries = 0, matrices = 0;
    bool anchored = false;
    long long t[3] = {0, 0, 0};
    std::string ops;
};

std::vector<Info> describe(const std::vector<Entry>& e) {
    std::vector<Info> out;
    std::vector<uint8_t> mode(e.size(), 0);
    size_t cam = SIZE_MAX;
    for (size_t i = 0, m = 0; i < e.size(); i += ntr::gx::entry_count(e[i].op)) {
        if (e[i].op == 0x10) m = e[i].param & 3;
        mode[i] = uint8_t(m);
        if (cam == SIZE_MAX && (e[i].op == 0x16 || e[i].op == 0x17) && (m == 1 || m == 2)) cam = i;
    }
    // A reload of the camera (the same parameters): not where an object is.
    const auto reload = [&](size_t i) {
        if (cam == SIZE_MAX || e[i].op != e[cam].op) return false;
        for (int k = 0; k < ntr::gx::entry_count(e[cam].op); k++)
            if (i + size_t(k) >= e.size() || e[i + size_t(k)].param != e[cam + size_t(k)].param) return false;
        return true;
    };
    for (const auto& c : ntr::gx::chunks(e)) {
        Info info;
        info.first = c.first, info.entries = c.entries;
        int vertices = 0;
        for (size_t i = c.first; i < c.first + c.entries && i < e.size(); i += ntr::gx::entry_count(e[i].op)) {
            const uint8_t op = e[i].op;
            if (op >= 0x23 && op <= 0x28) {
                ++vertices;
                continue;
            }
            if (vertices) info.ops += " v" + std::to_string(vertices), vertices = 0;
            char buf[8];
            std::snprintf(buf, sizeof buf, " %02x", op);
            info.ops += buf;
            const bool position = mode[i] == 1 || mode[i] == 2;
            if (ntr::gx::is_matrix_param_op(op) && position) {
                ++info.matrices;
                int k = op == 0x1C ? 0 : (op == 0x16 || op == 0x18) ? 12 : (op == 0x17 || op == 0x19) ? 9 : -1;
                if (k >= 0 && !info.anchored && !reload(i)) {
                    info.anchored = true;
                    for (int d = 0; d < 3; d++) info.t[d] = int32_t(e[i + size_t(k) + size_t(d)].param);
                }
            }
        }
        if (vertices) info.ops += " v" + std::to_string(vertices);
        out.push_back(info);
    }
    return out;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 3) return std::fprintf(stderr, "usage: gx_pairs <gx_scene_prev.txt> <gx_scene.txt>\n"), 2;
    std::vector<Entry> a, b;
    if (!load(argv[1], a) || !load(argv[2], b)) return std::fprintf(stderr, "cannot read the dumps\n"), 1;
    const auto pairs = ntr::gx::paired_chunks(a, b);
    std::set<size_t> paired_a, paired_b;
    for (const auto& [i, j] : pairs) paired_a.insert(i), paired_b.insert(j);
    const auto ia = describe(a), ib = describe(b);
    std::vector<Entry> out = b;
    const auto r = ntr::gx::blend(a, b, out, 1, 2);
    std::printf("a: %zu entries, %zu chunks; b: %zu entries, %zu chunks; %zu pairs\n", a.size(), ia.size(), b.size(),
                ib.size(), pairs.size());
    std::printf("blend: %zu params blended, %zu snapped, cut %d, camera unaligned %d, unmatched %zu, reordered %zu\n",
                r.blended, r.snapped, int(r.cut), int(r.camera_unaligned), r.unmatched, r.reordered);
    // Paired chunks with matrix commands after their last END_VTXS (the set-up of the next object), and whether the
    // chunks after them pair with each other too (the tails then set up the same object).
    {
        const auto ca = ntr::gx::chunks(a), cb = ntr::gx::chunks(b);
        const auto index_of = [](const std::vector<ntr::gx::Chunk>& cs, size_t first) {
            for (size_t k = 0; k < cs.size(); k++)
                if (cs[k].first == first) return k;
            return SIZE_MAX;
        };
        const auto tail_matrices = [](const std::vector<Entry>& e, const ntr::gx::Chunk& c) {
            size_t last = SIZE_MAX, n = 0;
            for (size_t i = c.first; i < c.first + c.entries; i += ntr::gx::entry_count(e[i].op))
                if (e[i].op == 0x41) last = i;
            if (last == SIZE_MAX) return n;
            for (size_t i = last; i < c.first + c.entries; i += ntr::gx::entry_count(e[i].op))
                n += ntr::gx::is_matrix_param_op(e[i].op);
            return n;
        };
        std::set<std::pair<size_t, size_t>> set(pairs.begin(), pairs.end());
        int tails = 0, same_next = 0, other_next = 0;
        for (const auto& [x, y] : pairs) {
            const size_t i = index_of(ca, x), j = index_of(cb, y);
            if (i == SIZE_MAX || j == SIZE_MAX || !tail_matrices(a, ca[i]) || !tail_matrices(b, cb[j])) continue;
            ++tails;
            const bool next = i + 1 < ca.size() && j + 1 < cb.size() && set.count({ca[i + 1].first, cb[j + 1].first});
            (next ? same_next : other_next)++;
            if (!next && other_next <= 6)
                std::printf("tail b@%zu (a@%zu): the next chunks do not pair\n", y, x);
        }
        std::printf("tails with matrices: %d, next chunks paired %d, not %d\n", tails, same_next, other_next);
    }
    // The chunks of `b` paired otherwise than by order (align()), with what order would have paired them with.
    {
        const auto ca = ntr::gx::chunks(a), cb = ntr::gx::chunks(b);
        std::vector<size_t> order(cb.size(), SIZE_MAX);
        for (const auto& [i, j] : ntr::gx::align(ca, cb)) order[j] = ca[i].first;
        int shown = 0;
        for (size_t j = 0; j < cb.size(); j++) {
            size_t with = SIZE_MAX;
            for (const auto& [x, y] : pairs)
                if (y == cb[j].first) with = x;
            if (with == SIZE_MAX || with == order[j]) continue;
            if (shown++ < 12) {
                const Info* info = nullptr;
                for (const Info& c : ib)
                    if (c.first == cb[j].first) info = &c;
                std::printf("reordered b@%zu: with a@%zu, by order a@%s  %.120s\n", cb[j].first, with,
                            order[j] == SIZE_MAX ? "-" : std::to_string(order[j]).c_str(),
                            info ? info->ops.c_str() : "");
            }
        }
        std::printf("reordered against order: %d\n", shown);
    }
    // The matrix commands of paired chunks that changed and stayed as in `b` (snapped), with the texture parameters
    // in effect for texture matrices.
    {
        std::vector<uint8_t> mode_b(b.size(), 0);
        std::vector<uint32_t> tex_b(b.size(), 0);
        for (size_t i = 0, m = 0, t = 0; i < b.size(); i += ntr::gx::entry_count(b[i].op)) {
            if (b[i].op == 0x10) m = b[i].param & 3;
            if (b[i].op == 0x2A) t = b[i].param;
            mode_b[i] = uint8_t(m), tex_b[i] = uint32_t(t);
        }
        const auto chunks_a = ntr::gx::chunks(a), chunks_b = ntr::gx::chunks(b);
        const auto entries_of = [](const std::vector<ntr::gx::Chunk>& cs, size_t first) {
            for (const auto& c : cs)
                if (c.first == first) return c.entries;
            return size_t(0);
        };
        for (const auto& [i, j] : pairs) {
            size_t ja = i, jb = j;
            const size_t ea = i + entries_of(chunks_a, i), eb = j + entries_of(chunks_b, j);
            for (;;) {
                while (ja < ea && !ntr::gx::is_matrix_param_op(a[ja].op)) ja += ntr::gx::entry_count(a[ja].op);
                while (jb < eb && !ntr::gx::is_matrix_param_op(b[jb].op)) jb += ntr::gx::entry_count(b[jb].op);
                if (ja >= ea || jb >= eb || a[ja].op != b[jb].op) break;
                const int n = ntr::gx::entry_count(b[jb].op);
                bool changed = false, kept = true;
                for (int k = 0; k < n; k++) {
                    // (more than the rounding of a blend)
                    changed |= std::llabs(int64_t(int32_t(a[ja + size_t(k)].param)) - int32_t(b[jb + size_t(k)].param)) > 1;
                    kept &= out[jb + size_t(k)].param == b[jb + size_t(k)].param;
                }
                if (changed && kept) {
                    uint32_t tex = tex_b[jb];
                    for (size_t k = jb, c = 0; k < b.size() && c < 64; k += ntr::gx::entry_count(b[k].op), c++) {
                        if (b[k].op == 0x2A) tex = b[k].param;
                        if (b[k].op == 0x40 || ntr::gx::is_vertex_op(b[k].op)) break;
                    }
                    std::printf("snapped b@%zu m%u %02x tex %08x:", jb, mode_b[jb], b[jb].op, tex);
                    for (int k = 0; k < n; k++)
                        if (a[ja + size_t(k)].param != b[jb + size_t(k)].param)
                            std::printf(" [%d] %08x->%08x", k, a[ja + size_t(k)].param, b[jb + size_t(k)].param);
                    std::printf("\n");
                }
                ja += size_t(n), jb += size_t(n);
            }
        }
    }
    size_t lost = 0;
    for (const Info& c : ib) {
        if (paired_b.count(c.first) || !c.matrices) continue;
        lost += c.matrices;
        std::printf("b@%-6zu %2zu matrices", c.first, c.matrices);
        if (c.anchored) std::printf("  at (%.2f %.2f %.2f)", c.t[0] / 4096.0, c.t[1] / 4096.0, c.t[2] / 4096.0);
        std::printf("  %.200s\n", c.ops.c_str());
        // The nearest unpaired chunk of `a` by place.
        const Info* best = nullptr;
        long long best_d = 0;
        for (const Info& o : ia) {
            if (!o.anchored || !c.anchored || paired_a.count(o.first)) continue;
            const long long d = std::llabs(o.t[0] - c.t[0]) + std::llabs(o.t[1] - c.t[1]) + std::llabs(o.t[2] - c.t[2]);
            if (!best || d < best_d) best = &o, best_d = d;
        }
        if (best)
            std::printf("         nearest unpaired in a: @%zu at %.2f, %zu matrices  %.200s\n", best->first,
                        best_d / 4096.0, best->matrices, best->ops.c_str());
        // The chunks of `a` within 2 units, paired or not.
        for (const Info& o : ia) {
            if (!o.anchored || !c.anchored) continue;
            const long long d = std::llabs(o.t[0] - c.t[0]) + std::llabs(o.t[1] - c.t[1]) + std::llabs(o.t[2] - c.t[2]);
            if (d > 0x2000) continue;
            size_t with = SIZE_MAX;
            for (const auto& [i, j] : pairs)
                if (i == o.first) with = j;
            std::printf("         near in a: @%zu at %.2f, %zu matrices, paired with %s  %.160s\n", o.first,
                        d / 4096.0, o.matrices, with == SIZE_MAX ? "nothing" : ("b@" + std::to_string(with)).c_str(),
                        o.ops.c_str());
        }
    }
    std::printf("object matrices in unpaired chunks of b: %zu\n", lost);
    // What a blend costs (interpolation runs two or three per scene).
    const auto t0 = std::chrono::steady_clock::now();
    constexpr int kRuns = 200;
    for (int k = 0; k < kRuns; k++) {
        out = b;
        ntr::gx::blend(a, b, out, 1 + k % 2, 3);
    }
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    std::printf("blend: %.3f ms each\n", ms / kRuns);
    return 0;
}
