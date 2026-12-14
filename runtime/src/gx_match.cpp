#include "gx_match.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <memory>
#include <unordered_map>

namespace ntr::gx {

namespace {

// The camera: the first matrix load in position mode (the projection matrix stays fixed in this game).
size_t camera_load(const std::vector<Entry>& e) {
    uint32_t mode = 0;
    for (size_t i = 0; i < e.size(); i += entry_count(e[i].op)) {
        if (e[i].op == 0x10) mode = e[i].param & 3;
        if ((e[i].op == 0x16 || e[i].op == 0x17) && (mode == 1 || mode == 2)) return i;
    }
    return SIZE_MAX;
}

// Whether the command at e[i] loads the camera matrix again (Phantom Hourglass does before each shadow and each
// skinned model, then moves from there).
bool camera_reload(const std::vector<Entry>& e, size_t i, size_t cam) {
    if (cam == SIZE_MAX || i == cam || e[i].op != e[cam].op) return false;
    const size_t n = size_t(entry_count(e[cam].op));
    if (i + n > e.size() || cam + n > e.size()) return false;
    for (size_t k = 0; k < n; k++)
        if (e[i + k].param != e[cam + k].param) return false;
    return true;
}

// Whether the command at e[i] multiplies by the camera's own matrix.
bool camera_copy(const std::vector<Entry>& e, size_t i, size_t cam) {
    if (cam == SIZE_MAX || i == cam) return false;
    const uint8_t load = e[cam].op;
    if ((load != 0x17 || e[i].op != 0x19) && (load != 0x16 || e[i].op != 0x18)) return false;
    const size_t n = size_t(entry_count(load));
    if (i + n > e.size() || cam + n > e.size()) return false;
    for (size_t k = 0; k < n; k++)
        if (e[i + k].param != e[cam + k].param) return false;
    return true;
}

// Whether the command at e[i], on identity, translates by nothing, or in the view, before the camera is multiplied on
// (Phantom Hourglass begins its particles with one or the other): it places no object. Nor does a step towards the viewer
// before a multiply that takes it further than that (the glow of a torch: it is drawn a little before its flame).
bool places_nothing(const std::vector<Entry>& e, size_t i, size_t cam) {
    if (e[i].op != 0x1C || i + 3 > e.size()) return false;
    if (const size_t m = i + 3; m < e.size() && (e[m].op == 0x18 || e[m].op == 0x19)) {
        const size_t k = m + (e[m].op == 0x18 ? 12 : 9);
        if (!e[i].param && !e[i + 1].param && k + 3 <= e.size()) {
            int64_t far = 0;
            for (size_t d = 0; d < 3; d++) far += std::llabs(int64_t(int32_t(e[k + d].param)));
            if (far > std::llabs(int64_t(int32_t(e[i + 2].param)))) return true;
        }
    }
    return (!e[i].param && !e[i + 1].param && !e[i + 2].param) || (i + 3 < e.size() && camera_copy(e, i + 3, cam));
}

// Commands that do not tell what an object is, left out of chunk keys: the matrix stack (Phantom Hourglass draws its
// first object after the camera with a push where the others pop and push), the lights (set once, after the camera),
// the material colours and shininess (set once for a run of objects, so only the first carries them: blob shadows),
// the end of the scene and the viewport (after the last object).
bool keyless(uint8_t op) {
    return (op >= 0x11 && op <= 0x14) || (op >= 0x30 && op <= 0x34) || op == 0x50 || op == 0x60;
}

}  // namespace

std::vector<Chunk> chunks(const std::vector<Entry>& e) {
    std::vector<Chunk> out;
    // The camera load ends its chunk: what follows is the first object, which then gets the key its twins get (and the
    // camera's chunk keeps the same key whatever is drawn first). An object matrix load starts a chunk too, unless the
    // matrix mode was set right before it: it starts an object (Phantom Hourglass reloads the camera before each
    // shadow and skinned model), and the end of the object before, which the stream gives in the same run of matrix
    // work, would otherwise join the new object's key.
    const size_t cam = camera_load(e);
    const size_t after_camera = cam == SIZE_MAX ? SIZE_MAX : cam + entry_count(e[cam].op);
    uint8_t prev_op = 0;
    uint32_t mode = 0;
    uint64_t h = 0, h_drawn = 0;  // the key so far, and as it was at the chunk's last END_VTXS
    bool drawn = false;
    for (size_t i = 0; i < e.size();) {
        const uint8_t op = e[i].op;
        const size_t n = std::min<size_t>(entry_count(op), e.size() - i);
        if (op == 0x10) mode = e[i].param & 3;
        const bool starts = op == 0x10 || op == 0x12 || op == 0x14 || op == 0x15 || op == 0x16 || op == 0x17;
        const bool load = (op == 0x16 || op == 0x17) && (mode == 1 || mode == 2) && prev_op != 0x10;
        if (out.empty() || (starts && !is_matrix_op(prev_op)) || load || i == after_camera) {
            out.push_back({0, i, 0});
            h = 1469598103934665603ull;
            drawn = false;
        }
        const auto mix = [&](uint64_t v) {
            h ^= v;
            h *= 1099511628211ull;
        };
        // (a reload of the camera that starts an object does what a pop to it does: the game draws one object either way
        // from frame to frame)
        const bool reload = prev_op != 0x10 && camera_reload(e, i, cam);
        if (!keyless(op) && !reload) mix(op);
        if (op == 0x10) mix(e[i].param);
        // The texture's size and format, not its address (animated textures swap the address, and the palette).
        if (op == 0x2A) mix(e[i].param >> 16);
        if (op == 0x29) mix(e[i].param & 0xFFFF);  // without the alpha and polygon ID
        // What comes after a chunk's last vertex list sets up the next object (its polygon attributes, say: particles
        // set them before their matrix), so it is left out of the key: the last of a run would differ otherwise.
        if (op == 0x41) h_drawn = h, drawn = true;
        out.back().key = drawn ? h_drawn : h;
        out.back().entries += n;
        prev_op = op;
        i += n;
    }
    return out;
}

std::vector<std::pair<size_t, size_t>> align(const std::vector<Chunk>& a, const std::vector<Chunk>& b) {
    const size_t n = a.size(), m = b.size();
    std::vector<std::pair<size_t, size_t>> out;
    if (n == 0 || m == 0 || n * m > 16'000'000) return out;
    std::vector<uint32_t> dp((n + 1) * (m + 1), 0);  // dp[i][j]: entries matched in a[i..], b[j..]
    const auto at = [&](size_t i, size_t j) -> uint32_t& { return dp[i * (m + 1) + j]; };
    for (size_t i = n; i-- > 0;)
        for (size_t j = m; j-- > 0;)
            at(i, j) = a[i].key == b[j].key ? at(i + 1, j + 1) + uint32_t(b[j].entries)
                                            : std::max(at(i + 1, j), at(i, j + 1));
    for (size_t i = 0, j = 0; i < n && j < m;) {
        if (a[i].key == b[j].key && at(i, j) == at(i + 1, j + 1) + b[j].entries) {
            out.push_back({i, j});
            ++i, ++j;
        } else if (at(i + 1, j) >= at(i, j + 1)) {
            ++i;
        } else {
            ++j;
        }
    }
    return out;
}
bool same_opcodes(const std::vector<Entry>& a, const std::vector<Entry>& b) {
    return a.size() == b.size() &&
           std::equal(a.begin(), a.end(), b.begin(), [](const Entry& x, const Entry& y) { return x.op == y.op; });
}

namespace {

// Matrix parameters are 1.19.12 fixed point. A matrix command whose parameters move further than this between two
// scenes jumped rather than moved (a camera cut, a teleport): it is not blended.
constexpr int32_t kJumpLinear = 0x800;         // 0.5 in a rotation/scale element
constexpr int32_t kJumpTranslation = 0x10000;  // 16 units

// Whether the matrix command starting at a[ia] / b[ib] jumped. With `outside_3x3`, only the parameters outside its
// 3x3 part are checked (the translation, and the w column of a 4x4), for when that part is blended as a rotation.
bool jumped(const std::vector<Entry>& a, size_t ia, const std::vector<Entry>& b, size_t ib, bool outside_3x3 = false) {
    const uint8_t op = b[ib].op;
    const int n = entry_count(op);
    for (int k = 0; k < n; k++) {
        const bool in_3x3 = (op == 0x16 || op == 0x18) ? k < 12 && k % 4 != 3 : (op >= 0x17 && op <= 0x1A) && k < 9;
        if (outside_3x3 && in_3x3) continue;
        const int64_t d = int64_t(int32_t(b[ib + k].param)) - int32_t(a[ia + k].param);
        // The translation row: the last three parameters of 4x4 (before w) and 4x3 loads/multiplies, and translate.
        const bool translation = op == 0x1C || ((op == 0x17 || op == 0x19) && k >= 9) ||
                                 ((op == 0x16 || op == 0x18) && k >= 12 && k < 15);
        if (std::abs(d) > (translation ? kJumpTranslation : kJumpLinear)) return true;
    }
    return false;
}

// Rotations are blended along the shortest arc (element-wise blending shrinks a turning object: by 3.4% at the
// midpoint of a 30-degree turn). A turn further than this between two scenes is a snap, not a turn: near 180 degrees
// the direction is ambiguous anyway.
constexpr double kJumpAngle = 120.0 * 3.14159265358979323846 / 180.0;
// The stretch part of a matrix (scale and shear) jumped if an element moved further than this.
constexpr double kJumpStretch = 0.5;

using Mat3 = std::array<std::array<double, 3>, 3>;

double det(const Mat3& m) {
    return m[0][0] * (m[1][1] * m[2][2] - m[1][2] * m[2][1]) - m[0][1] * (m[1][0] * m[2][2] - m[1][2] * m[2][0]) +
           m[0][2] * (m[1][0] * m[2][1] - m[1][1] * m[2][0]);
}

Mat3 mul(const Mat3& a, const Mat3& b) {
    Mat3 r{};
    for (int i = 0; i < 3; i++)
        for (int j = 0; j < 3; j++)
            for (int k = 0; k < 3; k++) r[i][j] += a[i][k] * b[k][j];
    return r;
}

Mat3 transpose(const Mat3& m) {
    Mat3 r{};
    for (int i = 0; i < 3; i++)
        for (int j = 0; j < 3; j++) r[i][j] = m[j][i];
    return r;
}

// The rotation of a matrix: the orthogonal factor of its polar decomposition, by Newton's iteration
// Q <- (Q + Q^-T) / 2. False for a degenerate matrix (an object scaled to nothing).
bool rotation_of(const Mat3& m, Mat3& q) {
    if (std::abs(det(m)) < 1e-9) return false;
    q = m;
    for (int it = 0; it < 30; it++) {
        const double d = det(q);
        if (std::abs(d) < 1e-12) return false;
        Mat3 inv_t{};  // the inverse transposed: the cofactor matrix over the determinant
        for (int i = 0; i < 3; i++)
            for (int j = 0; j < 3; j++) {
                const int i1 = (i + 1) % 3, i2 = (i + 2) % 3, j1 = (j + 1) % 3, j2 = (j + 2) % 3;
                inv_t[i][j] = (q[i1][j1] * q[i2][j2] - q[i1][j2] * q[i2][j1]) / d;
            }
        double change = 0;
        for (int i = 0; i < 3; i++)
            for (int j = 0; j < 3; j++) {
                const double v = (q[i][j] + inv_t[i][j]) / 2;
                change = std::max(change, std::abs(v - q[i][j]));
                q[i][j] = v;
            }
        if (change < 1e-12) return true;
    }
    return true;
}

using Quat = std::array<double, 4>;  // w, x, y, z

Quat to_quat(const Mat3& m) {
    Quat q;
    const double tr = m[0][0] + m[1][1] + m[2][2];
    if (tr > 0) {
        const double s = std::sqrt(tr + 1) * 2;
        q = {s / 4, (m[2][1] - m[1][2]) / s, (m[0][2] - m[2][0]) / s, (m[1][0] - m[0][1]) / s};
    } else if (m[0][0] > m[1][1] && m[0][0] > m[2][2]) {
        const double s = std::sqrt(1 + m[0][0] - m[1][1] - m[2][2]) * 2;
        q = {(m[2][1] - m[1][2]) / s, s / 4, (m[0][1] + m[1][0]) / s, (m[0][2] + m[2][0]) / s};
    } else if (m[1][1] > m[2][2]) {
        const double s = std::sqrt(1 + m[1][1] - m[0][0] - m[2][2]) * 2;
        q = {(m[0][2] - m[2][0]) / s, (m[0][1] + m[1][0]) / s, s / 4, (m[1][2] + m[2][1]) / s};
    } else {
        const double s = std::sqrt(1 + m[2][2] - m[0][0] - m[1][1]) * 2;
        q = {(m[1][0] - m[0][1]) / s, (m[0][2] + m[2][0]) / s, (m[1][2] + m[2][1]) / s, s / 4};
    }
    return q;
}

Mat3 from_quat(const Quat& q) {
    const double w = q[0], x = q[1], y = q[2], z = q[3];
    return {{{1 - 2 * (y * y + z * z), 2 * (x * y - w * z), 2 * (x * z + w * y)},
             {2 * (x * y + w * z), 1 - 2 * (x * x + z * z), 2 * (y * z - w * x)},
             {2 * (x * z - w * y), 2 * (y * z + w * x), 1 - 2 * (x * x + y * y)}}};
}

// Where a matrix command keeps its 3x3 part: the parameter index of each row.
bool linear_rows(uint8_t op, int rows[3]) {
    switch (op) {
    case 0x16: case 0x18: rows[0] = 0, rows[1] = 4, rows[2] = 8; return true;           // 4x4
    case 0x17: case 0x19: case 0x1A: rows[0] = 0, rows[1] = 3, rows[2] = 6; return true;  // 4x3, 3x3
    default: return false;
    }
}

enum class Linear { Blended, Jumped, Unsupported };

// Blends the 3x3 part of the matrix command at a[ia] / out[ib] by fraction t from a: the rotation along the shortest
// arc, the rest (M = S R, with S the scale and shear) linearly. Unsupported when either matrix is degenerate or only
// one is mirrored; the caller then blends element-wise.
Linear blend_linear(const std::vector<Entry>& a, size_t ia, std::vector<Entry>& out, size_t ib, double t) {
    int rows[3];
    if (!linear_rows(out[ib].op, rows)) return Linear::Unsupported;
    Mat3 ma, mb;
    for (int r = 0; r < 3; r++)
        for (int k = 0; k < 3; k++) {
            ma[r][k] = int32_t(a[ia + rows[r] + k].param) / 4096.0;
            mb[r][k] = int32_t(out[ib + rows[r] + k].param) / 4096.0;
        }
    Mat3 qa, qb;
    if (!rotation_of(ma, qa) || !rotation_of(mb, qb)) return Linear::Unsupported;
    const bool mirrored_a = det(qa) < 0, mirrored_b = det(qb) < 0;
    if (mirrored_a != mirrored_b) return Linear::Unsupported;
    if (mirrored_a) {  // a mirror is a rotation of the negated matrix (in 3D, negating flips the determinant)
        for (auto& row : qa)
            for (double& v : row) v = -v;
        for (auto& row : qb)
            for (double& v : row) v = -v;
    }
    // M = S R with S = M R^T; the sign of a mirror stays in S.
    const Mat3 sa = mul(ma, transpose(qa)), sb = mul(mb, transpose(qb));
    for (int i = 0; i < 3; i++)
        for (int j = 0; j < 3; j++)
            if (std::abs(sb[i][j] - sa[i][j]) > kJumpStretch) return Linear::Jumped;
    Quat pa = to_quat(qa), pb = to_quat(qb);
    double dot = pa[0] * pb[0] + pa[1] * pb[1] + pa[2] * pb[2] + pa[3] * pb[3];
    if (dot < 0) {  // the same rotation has two quaternions: take the one on the short way round
        for (double& v : pb) v = -v;
        dot = -dot;
    }
    const double angle = 2 * std::acos(std::min(1.0, dot));
    if (angle > kJumpAngle) return Linear::Jumped;
    Quat p;
    if (dot > 0.9999) {  // nearly the same rotation: a normalised lerp is exact enough
        for (int i = 0; i < 4; i++) p[i] = pa[i] + (pb[i] - pa[i]) * t;
    } else {
        const double half = std::acos(dot), s = std::sin(half);
        const double wa = std::sin((1 - t) * half) / s, wb = std::sin(t * half) / s;
        for (int i = 0; i < 4; i++) p[i] = pa[i] * wa + pb[i] * wb;
    }
    const double len = std::sqrt(p[0] * p[0] + p[1] * p[1] + p[2] * p[2] + p[3] * p[3]);
    for (double& v : p) v /= len;
    Mat3 s{};
    for (int i = 0; i < 3; i++)
        for (int j = 0; j < 3; j++) s[i][j] = sa[i][j] + (sb[i][j] - sa[i][j]) * t;
    const Mat3 m = mul(s, from_quat(p));
    for (int r = 0; r < 3; r++)
        for (int k = 0; k < 3; k++) {
            const double v = std::round(m[r][k] * 4096.0);
            out[ib + rows[r] + k].param = uint32_t(int32_t(std::clamp(v, -2147483648.0, 2147483647.0)));
        }
    return Linear::Blended;
}

// The camera, blended element-wise (see blend): the matrix in out[ib], between a[ia] and what out[ib] holds of the new
// scene in b[ib], by fraction t from a. Its elements are rounded, and what it draws is far from the world's origin: in
// Phantom Hourglass's sea the ship is 1.25 units from the camera and 90 from the origin, so a rotation element off by
// half of 1/4096 moved the ship by most of a DS pixel, in the blended frames only (it wobbled as the camera turned).
// So, as the game builds it: the rotation rounded, and then the translation that puts the (exactly blended) eye at the
// view's origin, where the rounding moves nothing. False (element-wise then) when it is not a rotation and a
// translation.
bool blend_camera(const std::vector<Entry>& a, size_t ia, const std::vector<Entry>& b, size_t ib, std::vector<Entry>& out,
                  double t) {
    int rows[3];
    const uint8_t op = b[ib].op;
    if ((op != 0x16 && op != 0x17) || !linear_rows(op, rows)) return false;
    const int at = op == 0x16 ? 12 : 9;  // the translation's first parameter
    const auto exact = [&](int p) {
        const double va = int32_t(a[ia + p].param), vb = int32_t(b[ib + p].param);
        return va + (vb - va) * t;
    };
    if (op == 0x16)
        for (const int p : {3, 7, 11, 15})
            if (a[ia + p].param != (p == 15 ? 0x1000u : 0u) || b[ib + p].param != (p == 15 ? 0x1000u : 0u)) return false;
    Mat3 m;
    for (int r = 0; r < 3; r++)
        for (int k = 0; k < 3; k++) m[r][k] = exact(rows[r] + k) / 4096.0;
    const double d = det(m);
    if (std::abs(d) < 1e-3) return false;
    // The eye: the world point e with e M + t = 0 (row vectors), so e = -t M^-1.
    std::array<double, 3> tr{exact(at), exact(at + 1), exact(at + 2)}, eye{};
    for (int i = 0; i < 3; i++)
        for (int j = 0; j < 3; j++) {  // M^-1[j][i] = cofactor[i][j] / d
            const int i1 = (i + 1) % 3, i2 = (i + 2) % 3, j1 = (j + 1) % 3, j2 = (j + 2) % 3;
            eye[size_t(i)] -= tr[size_t(j)] * (m[i1][j1] * m[i2][j2] - m[i1][j2] * m[i2][j1]) / d;
        }
    const auto put = [&](int p, double v) {
        out[ib + p].param = uint32_t(int32_t(std::clamp(std::round(v), -2147483648.0, 2147483647.0)));
    };
    for (int r = 0; r < 3; r++)
        for (int k = 0; k < 3; k++) put(rows[r] + k, m[r][k] * 4096.0);
    for (int k = 0; k < 3; k++) {
        double v = 0;
        for (int r = 0; r < 3; r++) v -= eye[size_t(r)] * double(int32_t(out[ib + rows[r] + k].param)) / 4096.0;
        put(at + k, v);
    }
    return true;
}

// The matrix mode each command runs in.
std::vector<uint8_t> matrix_modes(const std::vector<Entry>& e) {
    std::vector<uint8_t> mode(e.size(), 0);
    for (size_t i = 0, m = 0; i < e.size(); i += entry_count(e[i].op)) {
        if (e[i].op == 0x10) m = e[i].param & 3;
        mode[i] = uint8_t(m);
    }
    return mode;
}

// Where a chunk's object is: the object whose matrix is current when the chunk draws (at its first vertex; at its
// end, for a chunk that draws nothing). It tells apart the instances of one model, which share a chunk key and come in
// the stream in an order that shifts as objects enter and leave the view.
//
// The object of a matrix is followed through the scene: a multiply with a translation onto the camera (after a reload
// of it, a pop or a restore back to it) places an object in the world (billboards, shadows, the root of a skinned
// model); onto identity, or a load that is not the camera, places one in view space (the game composed the camera in:
// particles, billboards); multiplies onto an object keep its identity (the nodes of a skinned model, a part's offset
// or scale), and stores, restores, pushes and pops carry it (a skinned model's parts restore the slots its root's
// chunk stored). A chunk drawn on the camera itself (or on what this does not follow) has no anchor. `view`: the
// translation is in view space (it moves as the camera does).
// A translation onto identity that is empty, or comes before the camera's own matrix, places nothing: the game begins its
// particles so, and what follows places them (taken as their place, it had all of an effect's rays, or the glows of
// all the flames in a room, in one point, and each blended with another). A multiply by the camera's own matrix onto
// identity is the camera again.
struct Anchor {
    bool ok = false, view = false;
    int64_t t[3] = {0, 0, 0};
    int32_t r[9] = {};  // the 3x3 part of the matrix that places it (none: zero), which tells apart those in one place
    int64_t p[3] = {0, 0, 0};  // and how far the multiplies onto it moved what is drawn (parts of one room, say)
};

std::vector<Anchor> anchors_of(const std::vector<Entry>& e, const std::vector<uint8_t>& mode,
                               const std::vector<Chunk>& cs, size_t cam) {
    enum Base : uint8_t { kCamera, kIdentity, kObject };  // what the current object matrix stands on
    struct Current {
        Base base = kCamera;
        Anchor anchor;
    };
    Current cur;
    std::vector<Current> stack;
    std::array<Current, 32> slots{};
    std::vector<Anchor> out(cs.size());
    for (size_t c = 0; c < cs.size(); c++) {
        const size_t end = std::min(cs[c].first + cs[c].entries, e.size());
        bool drawn = false;
        for (size_t i = cs[c].first; i < end; i += entry_count(e[i].op)) {
            const uint8_t op = e[i].op;
            if (!drawn && (op == 0x40 || is_vertex_op(op))) {
                drawn = true;
                if (cur.base == kObject) out[c] = cur.anchor;
            }
            if (mode[i] != 1 && mode[i] != 2) continue;
            switch (op) {
            case 0x11:  // push
                if (stack.size() < 64) stack.push_back(cur);
                break;
            case 0x12: {  // pop n (a 6-bit signed count)
                const int n = int(e[i].param & 0x3F) - ((e[i].param & 0x20) ? 64 : 0);
                for (int k = 0; k < n && !stack.empty(); k++) cur = stack.back(), stack.pop_back();
                break;
            }
            case 0x13: slots[e[i].param & 31] = cur; break;
            case 0x14: cur = slots[e[i].param & 31]; break;
            case 0x15: cur = {kIdentity, {}}; break;
            case 0x16: case 0x17: case 0x18: case 0x19: case 0x1C: {
                const bool load = op == 0x16 || op == 0x17;
                const size_t k = op == 0x1C ? 0 : (op == 0x16 || op == 0x18) ? 12 : 9;
                if (i + k + 3 > e.size()) break;
                if (load && (i == cam || camera_reload(e, i, cam))) {
                    cur = {kCamera, {}};
                    break;
                }
                if (!load && cur.base == kObject) {  // (a node or part of the same object)
                    for (size_t d = 0; d < 3; d++) cur.anchor.p[d] += int32_t(e[i + k + d].param);
                    break;
                }
                if (cur.base == kIdentity && places_nothing(e, i, cam)) break;
                if (cur.base == kIdentity && camera_copy(e, i, cam)) {
                    cur = {kCamera, {}};
                    break;
                }
                Anchor a;
                a.ok = true;
                a.view = load || cur.base == kIdentity;
                for (size_t d = 0; d < 3; d++) a.t[d] = int32_t(e[i + k + d].param);
                if (int rows[3]; linear_rows(op, rows))
                    for (int r = 0; r < 3; r++)
                        for (int c = 0; c < 3; c++) a.r[r * 3 + c] = int32_t(e[i + size_t(rows[r] + c)].param);
                cur = {kObject, a};
                break;
            }
            default: break;
            }
        }
        if (!drawn && cur.base == kObject) out[c] = cur.anchor;
        // A chunk with no matrix to blend needs no partner (a skinned mesh drawn vertex by vertex, each restoring its
        // bone: many small chunks of one key on one anchor).
        bool matrices = false;
        for (size_t i = cs[c].first; i < end && !matrices; i += entry_count(e[i].op)) matrices = is_matrix_param_op(e[i].op);
        if (!matrices) out[c] = {};
    }
    return out;
}

// A scene's camera, to bring view-space anchors to the world: v_view = v_world C + T (row vectors), so
// v_world = (v_view - T) C^-1.
struct CameraFrame {
    bool ok = false;
    double inv[3][3] = {};
    int64_t t[3] = {0, 0, 0};
};

CameraFrame camera_frame(const std::vector<Entry>& e, size_t cam) {
    CameraFrame f;
    int rows[3];
    if (cam == SIZE_MAX || !linear_rows(e[cam].op, rows) || cam + size_t(entry_count(e[cam].op)) > e.size()) return f;
    Mat3 m;
    for (int r = 0; r < 3; r++)
        for (int k = 0; k < 3; k++) m[r][k] = int32_t(e[cam + size_t(rows[r] + k)].param) / 4096.0;
    const double d = det(m);
    if (std::abs(d) < 1e-9) return f;
    for (int i = 0; i < 3; i++)
        for (int j = 0; j < 3; j++) {  // the inverse: the cofactor matrix transposed over the determinant
            const int j1 = (j + 1) % 3, j2 = (j + 2) % 3, i1 = (i + 1) % 3, i2 = (i + 2) % 3;
            f.inv[i][j] = (m[j1][i1] * m[j2][i2] - m[j1][i2] * m[j2][i1]) / d;
        }
    const size_t tk = e[cam].op == 0x16 ? 12 : 9;
    for (size_t k = 0; k < 3; k++) f.t[k] = int32_t(e[cam + tk + k].param);
    f.ok = true;
    return f;
}

void to_world(Anchor& a, const CameraFrame& f) {
    if (!a.ok || !a.view || !f.ok) return;
    double w[3] = {0, 0, 0};
    for (int c = 0; c < 3; c++)
        for (int r = 0; r < 3; r++) w[c] += double(a.t[r] - f.t[r]) * f.inv[r][c];
    for (int c = 0; c < 3; c++) a.t[c] = std::llround(std::clamp(w[c], -1e15, 1e15));  // (a camera nearly flat)
}

// Instances closer than this (1 unit) to an instance in the other scene pair with it even when another is nearly as
// close (the blend then moves it less than this).
constexpr int64_t kTwinNear = 0x1000;
// Instances in (nearly) one place, as the rays of one effect, pair by how they are turned: the difference of their 3x3
// parts counts, but no more than this (a quarter of a unit), so it never outweighs being in another place.
constexpr int64_t kTurnMax = 0x400;
// Groups of instances larger than this (instances in `a` times instances in `b`) pair by their order.
constexpr size_t kTwinPairsMax = 1'000'000;
// Chunks paired by matrix layout alone (their keys differ) are this close at most (2 units: further than the game's
// objects move in a step; the leftovers are mostly an object that left the view and another that entered).
constexpr int64_t kLayoutNear = 0x2000;
// Instances of one model this far apart (8 units: far more than the game's objects move in a step) do not pair, even
// alone in each scene (a lone pair that far is two different objects whose keys happen to match).
constexpr int64_t kTwinFar = 0x8000;

// The layout of a chunk's matrix commands (their opcodes and matrix modes; not reloads of the camera that start an
// object, as chunk keys): what blending walks through. Chunks with the same layout can blend with each other whatever else they draw.
std::vector<uint64_t> matrix_layouts(const std::vector<Entry>& e, const std::vector<uint8_t>& mode,
                                     const std::vector<Chunk>& cs, size_t cam) {
    std::vector<uint64_t> out(cs.size());
    for (size_t c = 0; c < cs.size(); c++) {
        uint64_t h = 1469598103934665603ull;
        const size_t end = std::min(cs[c].first + cs[c].entries, e.size());
        uint8_t prev_op = 0;
        for (size_t i = cs[c].first; i < end; prev_op = e[i].op, i += entry_count(e[i].op))
            if (is_matrix_param_op(e[i].op) && !(prev_op != 0x10 && camera_reload(e, i, cam)))
                h = (h ^ (uint64_t(e[i].op) << 8 | mode[i])) * 1099511628211ull;
        out[c] = h;
    }
    return out;
}

// Pairs the chunks of `a` and `b`. Chunks with an anchor pair by where they are, among the chunks with the same key:
// each with its nearest in the other scene when it is that one's nearest too, and clearly nearer than the second
// nearest (or within kTwinNear), and within kTwinFar (jumped() then decides whether it moved or jumped). Then the
// anchored chunks left over the same way among those with the same matrix layout but another key, within kLayoutNear
// (an object whose key changed: shadows the game builds each frame encode their vertices differently). Anchors in view
// space are in the world by then. An instance with no clear partner (it entered or left the view,
// or sits between two) is left out: shown as in `b`, it moves at the game's rate, where a wrong partner would slide
// it towards another object and back. The other chunks pair by their order (align). `reordered` counts the anchored
// chunks of `b` paired otherwise than by their order.
std::vector<std::pair<size_t, size_t>> pair_chunks(const std::vector<Chunk>& ca, const std::vector<Chunk>& cb,
                                                   const std::vector<Anchor>& aa, const std::vector<Anchor>& ab,
                                                   const std::vector<uint64_t>& la, const std::vector<uint64_t>& lb,
                                                   size_t& reordered) {
    struct Group {
        std::vector<size_t> a, b;
    };
    std::unordered_map<uint64_t, Group> groups;
    for (size_t i = 0; i < ca.size(); i++)
        if (aa[i].ok) groups[ca[i].key].a.push_back(i);
    for (size_t j = 0; j < cb.size(); j++)
        if (ab[j].ok) groups[cb[j].key].b.push_back(j);
    const auto by_place = [&](uint64_t key) {
        const auto it = groups.find(key);
        return it != groups.end() && it->second.a.size() * it->second.b.size() <= kTwinPairsMax;
    };
    std::vector<std::pair<size_t, size_t>> out;
    std::vector<size_t> by_order(cb.size(), SIZE_MAX), partner(cb.size(), SIZE_MAX);
    std::vector<uint8_t> used(ca.size(), 0);
    std::vector<std::pair<size_t, size_t>> mixed;
    for (const auto& [i, j] : align(ca, cb)) {
        by_order[j] = i;
        if (aa[i].ok != ab[j].ok) {  // (paired below if nothing else pairs either)
            mixed.push_back({i, j});
            continue;
        }
        if (aa[i].ok && by_place(cb[j].key)) continue;  // (paired below)
        out.push_back({i, j});
        partner[j] = i;
        used[i] = 1;
    }
    constexpr int64_t kNone = INT64_MAX;
    struct Nearest {
        size_t at = SIZE_MAX, order = SIZE_MAX;  // the nearest; ties go to the nearer in drawing order
        int64_t d1 = kNone, d2 = kNone;          // its distance, and the second-nearest's
    };
    const auto offer = [](Nearest& n, size_t at, int64_t d, size_t order) {
        if (d < n.d1 || (d == n.d1 && order < n.order)) {
            n.d2 = n.d1;
            n.d1 = d, n.at = at, n.order = order;
        } else if (d < n.d2) {
            n.d2 = d;
        }
    };
    const auto clear = [](const Nearest& n) { return n.d2 == kNone || n.d1 < std::max(kTwinNear, n.d2 / 2); };
    // (`other_keys`: only chunks of different keys are candidates; ones of the same key had their chance by key)
    const auto pair_group = [&](const Group& g, int64_t within, bool other_keys) {
        std::vector<Nearest> for_a(g.a.size()), for_b(g.b.size());
        for (size_t x = 0; x < g.a.size(); x++)
            for (size_t y = 0; y < g.b.size(); y++) {
                if (other_keys && ca[g.a[x]].key == cb[g.b[y]].key) continue;
                const Anchor &p = aa[g.a[x]], &q = ab[g.b[y]];
                int64_t turn = 0;
                for (int k = 0; k < 9; k++) turn += std::llabs(int64_t(q.r[k]) - p.r[k]);
                for (int k = 0; k < 3; k++) turn += std::llabs(q.p[k] - p.p[k]);
                const int64_t d = std::llabs(q.t[0] - p.t[0]) + std::llabs(q.t[1] - p.t[1]) +
                                  std::llabs(q.t[2] - p.t[2]) + std::min(turn, kTurnMax);
                const size_t order = x > y ? x - y : y - x;
                offer(for_a[x], y, d, order);
                offer(for_b[y], x, d, order);
            }
        for (size_t y = 0; y < g.b.size(); y++) {
            const size_t x = for_b[y].at;
            if (x == SIZE_MAX || for_a[x].at != y || !clear(for_b[y]) || !clear(for_a[x]) || for_b[y].d1 > within)
                continue;
            out.push_back({g.a[x], g.b[y]});
            partner[g.b[y]] = g.a[x];
            used[g.a[x]] = 1;
        }
    };
    for (const auto& [key, g] : groups)
        if (!g.a.empty() && !g.b.empty() && by_place(key)) pair_group(g, kTwinFar, false);
    // Chunks the order paired where only one of the two has an anchor (an object drawn exactly where the camera is),
    // when neither paired otherwise.
    for (const auto& [i, j] : mixed)
        if (!used[i] && partner[j] == SIZE_MAX) {
            out.push_back({i, j});
            partner[j] = i;
            used[i] = 1;
        }
    // The anchored chunks left over, by matrix layout.
    std::unordered_map<uint64_t, Group> layouts;
    for (size_t i = 0; i < ca.size(); i++)
        if (aa[i].ok && !used[i]) layouts[la[i]].a.push_back(i);
    for (size_t j = 0; j < cb.size(); j++)
        if (ab[j].ok && partner[j] == SIZE_MAX) layouts[lb[j]].b.push_back(j);
    for (const auto& [layout, g] : layouts)
        if (!g.a.empty() && !g.b.empty() && g.a.size() * g.b.size() <= kTwinPairsMax)
            pair_group(g, kLayoutNear, true);
    for (size_t j = 0; j < cb.size(); j++)
        reordered += ab[j].ok && partner[j] != SIZE_MAX && partner[j] != by_order[j];
    return out;
}

// The texture parameters (TEXIMAGE_PARAM) the vertices after the command at e[i] use: the last set before the first
// vertex list after it (the game sets the texture matrix after the material, or before). `tex` is the one set at i.
uint32_t texture_after(const std::vector<Entry>& e, size_t i, uint32_t tex) {
    for (size_t k = i, n = 0; k < e.size() && n < 64; k += entry_count(e[k].op), n++) {
        if (e[k].op == 0x2A) tex = e[k].param;
        if (e[k].op == 0x40 || is_vertex_op(e[k].op)) break;
    }
    return tex;
}

// For parameter p of a texture matrix command: the texture coordinate it moves (0: s, 1: t) in texture coordinate
// source mode 1, which adds rows 2 and 3 of the matrix to the coordinates; -1 for the other parameters.
int texture_axis(uint8_t op, size_t p) {
    switch (op) {
    case 0x16: case 0x18: return (p == 8 || p == 12) ? 0 : (p == 9 || p == 13) ? 1 : -1;
    case 0x17: case 0x19: return (p == 6 || p == 9) ? 0 : (p == 7 || p == 10) ? 1 : -1;
    case 0x1C: return p < 2 ? int(p) : -1;
    default: return -1;
    }
}

// A texture's width (s) or height (t), in the matrix's translation: one texel is 0x10000 (texture coordinates are
// 1/16 texel and the matrix 1/4096).
int64_t texture_size(uint32_t tex, int axis) { return (int64_t(8) << ((tex >> (20 + 3 * axis)) & 7)) * 0x10000; }

// Where a texture's coordinates repeat along an axis, in the matrix's translation: its size, twice that when mirrored.
// 0 when it does not repeat.
int64_t texture_period(uint32_t tex, int axis) {
    if (!(tex >> (16 + axis) & 1)) return 0;
    return texture_size(tex, axis) * ((tex >> (18 + axis) & 1) ? 2 : 1);
}

// The translation row of a matrix command (as jumped() counts it).
bool translation_param(uint8_t op, size_t p) {
    return op == 0x1C || ((op == 0x17 || op == 0x19) && p >= 9) || ((op == 0x16 || op == 0x18) && p >= 12 && p < 15);
}

// What the game placed in view space itself (particles, billboards: a matrix loaded, or multiplied onto identity, with
// the camera composed in) and blend() left as in the new scene -- a particle just born, one whose partner was not
// found -- stands under the new scene's camera in a picture drawn with the blended one: for a frame or two it was a
// camera step off, and flames and sparkles shook while the camera moved. Those get the blended camera too:
// M C_b^-1 C_out, only the place for a billboard (it faces the view whatever the camera). `left[i]`: the command at
// b[i] was not blended. Not under a projection without depth (the pictures drawn flat over the scene).
void follow_camera(const std::vector<Entry>& b, const std::vector<uint8_t>& mode, size_t cam, const std::vector<uint8_t>& left,
                   std::vector<Entry>& out) {
    const CameraFrame from = camera_frame(b, cam);
    int rows[3];
    if (!from.ok || !linear_rows(b[cam].op, rows)) return;
    const size_t n = size_t(entry_count(b[cam].op)), tk = b[cam].op == 0x16 ? 12 : 9;
    bool same = true;
    for (size_t k = 0; k < n; k++) same &= out[cam + k].param == b[cam + k].param;
    if (same) return;
    Mat3 to;
    double to_t[3];
    for (int r = 0; r < 3; r++)
        for (int k = 0; k < 3; k++) to[r][k] = int32_t(out[cam + size_t(rows[r] + k)].param) / 4096.0;
    for (size_t k = 0; k < 3; k++) to_t[k] = int32_t(out[cam + tk + k].param);
    // From the new scene's view to the blended one: v' = (v - t_b) C_b^-1 C_out + t_out.
    Mat3 turn{};
    for (int i = 0; i < 3; i++)
        for (int j = 0; j < 3; j++)
            for (int k = 0; k < 3; k++) turn[i][j] += from.inv[i][k] * to[k][j];
    enum Base : uint8_t { kCamera, kIdentity, kObject };
    Base cur = kCamera;
    std::vector<Base> stack;
    std::array<Base, 32> slots{};
    bool depth = true, stored_depth = true;  // the projection's
    std::vector<uint8_t> depths;
    const auto put = [&](size_t i, double v) {
        out[i].param = uint32_t(int32_t(std::clamp(std::round(v), -2147483648.0, 2147483647.0)));
    };
    for (size_t i = 0; i < b.size(); i += size_t(entry_count(b[i].op))) {
        const uint8_t op = b[i].op;
        if (mode[i] == 0) {
            if (op == 0x16 && i + 16 <= b.size()) depth = b[i + 11].param != 0;
            else if (op == 0x15) depth = false;
            else if (op == 0x11) depths.push_back(depth);
            else if (op == 0x12 && !depths.empty()) depth = depths.back() != 0, depths.pop_back();
            else if (op == 0x13) stored_depth = depth;
            else if (op == 0x14) depth = stored_depth;
            continue;
        }
        if (mode[i] != 1 && mode[i] != 2) continue;
        switch (op) {
        case 0x11:
            if (stack.size() < 64) stack.push_back(cur);
            break;
        case 0x12: {
            const int m = int(b[i].param & 0x3F) - ((b[i].param & 0x20) ? 64 : 0);
            for (int k = 0; k < m && !stack.empty(); k++) cur = stack.back(), stack.pop_back();
            break;
        }
        case 0x13: slots[b[i].param & 31] = cur; break;
        case 0x14: cur = slots[b[i].param & 31]; break;
        case 0x15: cur = kIdentity; break;
        case 0x16: case 0x17: case 0x18: case 0x19: case 0x1C: {
            const bool load = op == 0x16 || op == 0x17;
            const size_t k = op == 0x1C ? 0 : (op == 0x16 || op == 0x18) ? 12 : 9;
            if (i + size_t(entry_count(op)) > b.size()) break;
            if (load && (i == cam || camera_reload(b, i, cam))) {
                cur = kCamera;
                break;
            }
            if (cur == kIdentity && places_nothing(b, i, cam)) break;
            if (cur == kIdentity && camera_copy(b, i, cam)) {
                cur = kCamera;
                break;
            }
            const bool view = load || cur == kIdentity;
            if (!(!load && cur == kObject)) cur = kObject;
            if (!view || !depth || !left[i]) break;
            double v[3];
            for (size_t d = 0; d < 3; d++) v[d] = double(int32_t(b[i + k + d].param)) - double(from.t[d]);
            for (size_t d = 0; d < 3; d++)
                put(i + k + d, v[0] * turn[0][d] + v[1] * turn[1][d] + v[2] * turn[2][d] + to_t[d]);
            int r3[3];
            if (linear_rows(op, r3)) {
                Mat3 m;
                for (int r = 0; r < 3; r++)
                    for (int c = 0; c < 3; c++) m[r][c] = int32_t(b[i + size_t(r3[r] + c)].param) / 4096.0;
                if (m[0][2] == 0 && m[1][2] == 0 && m[2][0] == 0 && m[2][1] == 0) break;  // (a billboard)
                const Mat3 t = mul(m, turn);
                for (int r = 0; r < 3; r++)
                    for (int c = 0; c < 3; c++) put(i + size_t(r3[r] + c), t[r][c] * 4096.0);
            }
            break;
        }
        default: break;
        }
    }
}

// How blend pairs the chunks of two scenes: by place and order (pair_chunks), and, where the streams have the same
// opcodes, a chunk of `b` without an anchor that paired with nothing with the chunk in its place in `a` when nothing
// else took that one (it changed key: a polygon or texture mode), as the streams line up there. (Anchored chunks had
// their chance by place: one left over is new, or has no clear partner.)
}  // namespace

struct SceneInfo {
    const Entry* data = nullptr;  // the scene it was worked out of
    size_t n = 0;
    std::vector<uint8_t> mode;  // matrix_modes
    std::vector<Chunk> chunks;
    std::vector<Anchor> anchors;  // in the world
    std::vector<uint64_t> layouts;
    size_t objects = 0;              // object matrix commands (matrix parameters, in a position mode)
    std::vector<size_t> reloads;     // the camera again: its reloads, and multiplies by it onto identity
};

namespace {

std::shared_ptr<const SceneInfo> scene_info(const std::vector<Entry>& e) {
    auto s = std::make_shared<SceneInfo>();
    s->data = e.data(), s->n = e.size();
    s->mode = matrix_modes(e);
    const size_t cam = camera_load(e);
    s->chunks = chunks(e);
    s->anchors = anchors_of(e, s->mode, s->chunks, cam);
    const CameraFrame f = camera_frame(e, cam);
    for (Anchor& x : s->anchors) to_world(x, f);
    s->layouts = matrix_layouts(e, s->mode, s->chunks, cam);
    for (size_t i = 0; i < e.size(); i += entry_count(e[i].op)) {
        if (s->mode[i] != 1 && s->mode[i] != 2) continue;
        s->objects += is_matrix_param_op(e[i].op);
        if (camera_reload(e, i, cam) || camera_copy(e, i, cam)) s->reloads.push_back(i);
    }
    return s;
}

void pair_scenes(const std::vector<Entry>& a, const std::vector<Entry>& b, std::shared_ptr<const SceneInfo> ia,
                 std::shared_ptr<const SceneInfo> ib, Pairs& p) {
    p.a = a.data(), p.b = b.data(), p.na = a.size(), p.nb = b.size();
    p.ca = ia->chunks, p.cb = ib->chunks;
    p.reordered = 0;
    const std::vector<Anchor>& aa = ia->anchors;
    const std::vector<Anchor>& ab = ib->anchors;
    p.pairs = pair_chunks(p.ca, p.cb, aa, ab, ia->layouts, ib->layouts, p.reordered);
    if (same_opcodes(a, b) && p.ca.size() == p.cb.size()) {
        std::vector<uint8_t> used(p.ca.size(), 0), paired(p.cb.size(), 0);
        for (const auto& [i, j] : p.pairs) used[i] = 1, paired[j] = 1;
        for (size_t j = 0; j < p.cb.size(); j++)
            if (!paired[j] && !used[j] && !(aa[j].ok && ab[j].ok) && p.ca[j].first == p.cb[j].first &&
                p.ca[j].entries == p.cb[j].entries)
                p.pairs.push_back({j, j});
    }
    p.sa = std::move(ia), p.sb = std::move(ib);
}

// The pairing of a and b in `p`, worked out unless it is there; a's own is b's of the pair before when a is that scene.
void pairing_for(const std::vector<Entry>& a, const std::vector<Entry>& b, Pairs& p) {
    if (p.sa && p.sb && p.a == a.data() && p.b == b.data() && p.na == a.size() && p.nb == b.size()) return;
    std::shared_ptr<const SceneInfo> ia =
        p.sb && p.sb->data == a.data() && p.sb->n == a.size() ? p.sb : scene_info(a);
    pair_scenes(a, b, std::move(ia), scene_info(b), p);
}
}  // namespace

std::vector<std::pair<size_t, size_t>> paired_chunks(const std::vector<Entry>& a, const std::vector<Entry>& b) {
    Pairs p;
    pairing_for(a, b, p);
    std::vector<std::pair<size_t, size_t>> out;
    for (const auto& [i, j] : p.pairs) out.push_back({p.ca[i].first, p.cb[j].first});
    return out;
}

Blend blend(const std::vector<Entry>& a, const std::vector<Entry>& b, std::vector<Entry>& out, int num, int den,
            Pairs* cache) {
    // A camera cut: show the new scene as it is.
    const size_t cam_a = camera_load(a), cam_b = camera_load(b);
    const bool cameras = cam_a != SIZE_MAX && cam_b != SIZE_MAX && b[cam_b].op == a[cam_a].op &&
                         cam_b + entry_count(b[cam_b].op) <= b.size() && cam_a + entry_count(a[cam_a].op) <= a.size();
    if (cameras && jumped(a, cam_a, b, cam_b)) return {0, 0, true};
    const auto lerp = [&](uint32_t x, uint32_t y) {
        const int64_t from = int32_t(y), to = int32_t(x);  // from the new scene back towards the old one
        return uint32_t(int32_t(from + (to - from) * (den - num) / den));
    };
    // Which chunks pair up, and the matrix mode each command runs in (object matrices are the ones in the position
    // modes): the same for every fraction.
    Pairs local;
    Pairs& pairing = cache ? *cache : local;
    pairing_for(a, b, pairing);
    const std::vector<uint8_t>& mode_a = pairing.sa->mode;
    const std::vector<uint8_t>& mode = pairing.sb->mode;
    size_t blended = 0, snapped = 0;
    std::vector<uint8_t> covered(b.size(), 0);  // the commands of `b` that lined up with one of `a`
    size_t covered_objects = 0;                 // of which object matrix commands
    const auto cover = [&](size_t i) {
        if (covered[i]) return;
        covered[i] = 1;
        covered_objects += is_matrix_param_op(b[i].op) && (mode[i] == 1 || mode[i] == 2);
    };
    std::vector<uint8_t> left(b.size(), 1);     // those that were not blended with it (nor the same in both)
    std::vector<uint32_t> teximage;             // the texture parameters set at each command of `b` (when needed)
    // Blends a matrix command both scenes have (at a[ja] and b[jb]).
    const auto blend_command = [&](size_t ja, size_t jb) {
        const uint8_t op = b[jb].op;
        const size_t len = size_t(entry_count(op));
        if (!is_matrix_param_op(op) || a[ja].op != op || ja + len > a.size() || jb + len > b.size()) return;
        bool changed = false;
        for (size_t p = 0; p < len; p++) changed |= a[ja + p].param != b[jb + p].param;
        left[jb] = changed;
        if (!changed) return;
        // Texture matrices (mode 3): scrolling textures wrap around (water, sparkles: Phantom Hourglass's translations
        // step by a few texels and then jump back by a texture's size, under the jump limits), and a blend across a
        // wrap would slide the texture back the long way for a frame. A translation of a repeating texture is blended
        // the short way round its repeat instead. One that moved more than a quarter of the repeat (or of the texture,
        // when it does not repeat) jumped: a flipbook, say, where scrolls (Phantom Hourglass's effects slide clamped
        // textures by a couple of texels a step) move a small part of it. Other parameters jump past kJumpLinear (and
        // translations unused by the texture coordinates past kJumpTranslation), as other matrices: a command that
        // jumped is left as in `b`.
        if (mode[jb] == 3) {
            if (teximage.empty()) {
                teximage.assign(b.size(), 0);
                for (size_t i = 0, t = 0; i < b.size(); i += entry_count(b[i].op)) {
                    if (b[i].op == 0x2A) t = b[i].param;
                    teximage[i] = uint32_t(t);
                }
            }
            const uint32_t tex = texture_after(b, jb, teximage[jb]);
            const bool coordinates = (tex >> 30) == 1;
            int64_t steps[16];
            for (size_t p = 0; p < len && p < 16; p++) {
                const int64_t va = int32_t(a[ja + p].param), vb = int32_t(b[jb + p].param);
                int64_t step = vb - va, limit = translation_param(op, p) ? kJumpTranslation : kJumpLinear;
                if (const int axis = coordinates ? texture_axis(op, p) : -1; axis >= 0) {
                    limit = texture_size(tex, axis) / 4;
                    if (const int64_t period = texture_period(tex, axis); period > 0) {
                        step = ((step + period / 2) % period + period) % period - period / 2;
                        limit = period / 4;
                    }
                }
                if (std::llabs(step) > limit) {
                    ++snapped;
                    return;
                }
                steps[p] = step;
            }
            for (size_t p = 0; p < len && p < 16; p++) {
                const int64_t v = int64_t(int32_t(a[ja + p].param)) + steps[p] * num / den;
                const uint32_t value = uint32_t(int32_t(std::clamp<int64_t>(v, INT32_MIN, INT32_MAX)));
                if (value != out[jb + p].param) ++blended;
                out[jb + p].param = value;
            }
            return;
        }
        // Object matrices turn along the shortest arc. The camera stays element-wise: like RT64, which found
        // cameras look better that way, and its jumps are what detects cuts.
        int rows[3];
        Linear linear = Linear::Unsupported;
        if ((mode[jb] == 1 || mode[jb] == 2) && jb != cam_b && linear_rows(op, rows)) {
            if (jumped(a, ja, out, jb, /*outside_3x3=*/true)) {
                ++snapped;
                return;
            }
            linear = blend_linear(a, ja, out, jb, double(num) / den);
            if (linear == Linear::Jumped) {
                ++snapped;
                return;
            }
        }
        if (linear == Linear::Unsupported && jumped(a, ja, out, jb)) {
            ++snapped;
            return;
        }
        left[jb] = 0;
        if (jb == cam_b && cameras && blend_camera(a, ja, b, jb, out, double(num) / den)) {
            ++blended;
            return;
        }
        for (size_t p = 0; p < len; p++) {
            if (a[ja + p].param == b[jb + p].param) continue;
            ++blended;
            const auto in_row = [&](int r) { return p >= size_t(rows[r]) && p < size_t(rows[r]) + 3; };
            const bool in_3x3 = linear == Linear::Blended && (in_row(0) || in_row(1) || in_row(2));
            if (!in_3x3) out[jb + p].param = lerp(a[ja + p].param, b[jb + p].param);
        }
    };
    // Where a chunk's last vertex list ends (its end if it draws none): what follows sets up the next object.
    const auto drawn_end = [](const std::vector<Entry>& e, const Chunk& c) {
        const size_t end = std::min(c.first + c.entries, e.size());
        size_t last = end;
        for (size_t i = c.first; i < end; i += entry_count(e[i].op))
            if (e[i].op == 0x41) last = i + size_t(entry_count(e[i].op));
        return last;
    };
    // Blends two chunks that pair up: their matrix commands one for one (the rest is not blended; it may differ, between
    // the first object after the camera and the others, or in chunks paired by matrix layout). A reload of the camera
    // where the other scene has a different command (it popped back to the camera instead) is passed over: reloads get
    // the blended camera below. The set-up of the next object after the chunk's last vertex list blends only with
    // `tail` (the chunks after these pair too: the same next object).
    const auto blend_chunks = [&](const Chunk& x, const Chunk& y, bool tail) {
        size_t ja = x.first, jb = y.first;
        const size_t ea = tail ? std::min(x.first + x.entries, a.size()) : drawn_end(a, x);
        const size_t eb = tail ? std::min(y.first + y.entries, b.size()) : drawn_end(b, y);
        for (;;) {
            while (ja < ea && !is_matrix_param_op(a[ja].op)) ja += entry_count(a[ja].op);
            while (jb < eb && !is_matrix_param_op(b[jb].op)) jb += entry_count(b[jb].op);
            if (ja >= ea || jb >= eb) break;
            if (a[ja].op != b[jb].op || mode_a[ja] != mode[jb]) {
                if (camera_reload(a, ja, cam_a)) ja += entry_count(a[ja].op);
                else if (camera_reload(b, jb, cam_b)) jb += entry_count(b[jb].op);
                else break;
                continue;
            }
            cover(jb);
            blend_command(ja, jb);
            ja += entry_count(a[ja].op), jb += entry_count(b[jb].op);
        }
    };
    Blend r;
    r.reordered = pairing.reordered;
    std::vector<size_t> partner_of(pairing.ca.size(), SIZE_MAX);
    for (const auto& [i, j] : pairing.pairs) partner_of[i] = j;
    for (const auto& [i, j] : pairing.pairs) {
        const bool tail = i + 1 < pairing.ca.size() && partner_of[i + 1] == j + 1;
        blend_chunks(pairing.ca[i], pairing.cb[j], tail);
    }
    // The camera blends even when its chunk paired with nothing (something set up with it changed): everything drawn
    // on top of it would show the new scene's camera otherwise, the whole picture a step ahead for a frame.
    if (cameras && !covered[cam_b]) {
        r.camera_unaligned = true;
        cover(cam_b);
        blend_command(cam_a, cam_b);
    }
    // Reloads of the camera (before shadows and skinned models; some effects multiply it onto identity instead) are the
    // camera, blended as it is: one left as in `b`
    // (its chunk paired with nothing) would draw its object a camera step off, shadow and all.
    if (cameras) {
        const size_t n = size_t(entry_count(b[cam_b].op));
        for (const size_t i : pairing.sb->reloads) {
            for (size_t k = 0; k < n; k++) out[i + k].param = out[cam_b + k].param;
            cover(i);
        }
    }
    if (cameras) follow_camera(b, mode, cam_b, left, out);
    r.blended = blended;
    r.snapped = snapped;
    r.unmatched = pairing.sb->objects - covered_objects;
    return r;
}

}  // namespace ntr::gx
