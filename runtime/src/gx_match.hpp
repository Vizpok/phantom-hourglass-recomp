// Matching and blending GX command streams (frame interpolation, see gx_stream.hpp). No melonDS dependency, so it is
// unit tested on its own (tests/test_gx.cpp).
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <utility>
#include <vector>

namespace ntr::gx {

// One GX command FIFO entry. A command with n parameters takes n entries (at least one), all with its opcode.
struct Entry {
    uint8_t op;
    uint32_t param;
};

// Parameters each GX command takes (0 for unknown opcodes). (A table: blending walks every command of a scene several
// times.)
inline constexpr std::array<uint8_t, 256> kParamCounts = [] {
    std::array<uint8_t, 256> n{};
    for (int op : {0x10, 0x12, 0x13, 0x14, 0x20, 0x21, 0x22, 0x24, 0x25, 0x26, 0x27, 0x28, 0x29, 0x2A, 0x2B, 0x30, 0x31,
                   0x32, 0x33, 0x40, 0x50, 0x60, 0x72})
        n[size_t(op)] = 1;
    n[0x16] = n[0x18] = 16;
    n[0x17] = n[0x19] = 12;
    n[0x1A] = 9;
    n[0x1B] = n[0x1C] = 3;
    n[0x23] = 2;
    n[0x34] = 32;
    n[0x70] = 3;
    n[0x71] = 2;
    return n;
}();
inline int param_count(uint8_t op) { return kParamCounts[op]; }
inline int entry_count(uint8_t op) { return kParamCounts[op] > 1 ? kParamCounts[op] : 1; }
inline bool is_matrix_op(uint8_t op) { return op >= 0x10 && op <= 0x1C; }
// Commands that load or multiply a matrix with parameters from the stream (what interpolation blends).
inline bool is_matrix_param_op(uint8_t op) { return op >= 0x16 && op <= 0x1C; }
// Vertex data: colour, normal, texture coordinates, positions.
inline bool is_vertex_op(uint8_t op) { return op >= 0x20 && op <= 0x28; }

bool same_opcodes(const std::vector<Entry>& a, const std::vector<Entry>& b);

// A run of commands drawn with one matrix setup: it starts where the stream sets the matrix mode or loads or restores
// a matrix after something that was not matrix work, and after the camera load. Its key covers the opcodes and the
// polygon attributes and texture size and format (not the alpha or polygon ID, which change as an object fades or as
// others come and go before it, nor the texture address or palette, which animated textures swap; nor the matrix
// stack, lights and end of scene), so the same object drawn in two scenes gets the same key even when its matrices
// (or vertices) moved. Instances of one model share a key.
struct Chunk {
    uint64_t key = 0;
    size_t first = 0, entries = 0;
};
std::vector<Chunk> chunks(const std::vector<Entry>& e);

// Chunks of `a` and `b` that line up: the longest common subsequence of their keys (weighted by size), as pairs of
// indices. Empty when the scenes are too large to align.
std::vector<std::pair<size_t, size_t>> align(const std::vector<Chunk>& a, const std::vector<Chunk>& b);

// The chunks that blend() pairs, as the index of their first command in `a` and in `b` (for tools).
std::vector<std::pair<size_t, size_t>> paired_chunks(const std::vector<Entry>& a, const std::vector<Entry>& b);

// Blends the matrix parameters of `out` (a copy of `b`) back towards `a` by (den - num) / den, where the two streams
// match: chunks that pair up (instances of one model by where they are, the rest by their order), and the camera. Object matrices (position mode, other than the camera) have their 3x3
// part blended as a rotation along the shortest arc plus a linear scale/shear; everything else is blended
// element-wise (the camera so that its rounding moves nothing it looks at: its translation from its eye). Matrix commands that jumped are left as they are in `b`; if the camera jumped, nothing is blended and
// `cut` is set.
// Which chunks of two scenes blend() pairs (indices into ca and cb), as worked out for the scenes at a and b.
struct SceneInfo;  // what blend() works out of one scene on its own: its matrix modes, chunks and where they are
struct Pairs {
    const Entry* a = nullptr;
    const Entry* b = nullptr;
    size_t na = 0, nb = 0;
    std::vector<Chunk> ca, cb;
    std::vector<std::pair<size_t, size_t>> pairs;
    size_t reordered = 0;
    // The two scenes' own (sb is the next pair's sa, when the next scene comes and b is its `a`: kept for it).
    std::shared_ptr<const SceneInfo> sa, sb;
};

struct Blend {
    size_t blended = 0;  // parameters changed (0: nothing to interpolate)
    size_t snapped = 0;  // matrix commands that jumped, left as they are in `b`
    bool cut = false;
    // For the probe: whether the camera load lined up with nothing in `a`, and how many object matrix commands (position
    // mode) of `b` lined up with nothing (they stay as in `b`).
    bool camera_unaligned = false;
    size_t unmatched = 0;
    size_t reordered = 0;  // object chunks of `b` paired by where they are otherwise than by their order in the stream
};
//
// Texture matrices (texture matrix mode) scroll textures and wrap around: their translations blend the short way round
// the repeat of the texture they move (a step of more than half the texture is taken as the wrap it is); one that
// still moved more than a quarter of the repeat jumped.
//
// `pairs`: which chunks pair up does not depend on the fraction; pass the same Pairs to the blends of one pair of
// scenes to work it out once (it is worked out again when the scenes are not the ones it was worked out for, told by
// their address and size). Kept for the next pair, whose `a` is this pair's `b` (the same vector, moved: the same
// address), it works out only the new scene. So a Pairs given to scenes one after another must have seen each of them:
// one that missed a scene is cleared (a freed scene's address may come back with another scene in it).
Blend blend(const std::vector<Entry>& a, const std::vector<Entry>& b, std::vector<Entry>& out, int num, int den,
            Pairs* pairs = nullptr);

}  // namespace ntr::gx
