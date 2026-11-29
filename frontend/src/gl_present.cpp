#include "gl_present.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

#include "console_shader.hpp"
#include "font8x8_basic.h"
#include "font8x8_ext_latin.h"
#include "hd_layout.hpp"
#include "frontend/glad/glad.h"  // (melonDS's GL loader, which the runtime's GPU renderer uses too)
#include "png.hpp"
#include "stb_truetype.h"
#if defined(__ANDROID__) || defined(PH_GLES_TEST)
#include "gles_compat.hpp"
#endif

namespace ph {
namespace {

// The shaders' first lines: desktop GLSL 3.30, or GLSL ES 3.00 on the phone.
#ifdef __ANDROID__
constexpr bool kEs = true;
const char* kHeader = "#version 300 es\nprecision highp float;\nprecision highp sampler2D;\nprecision highp sampler2DArray;\n";
#else
constexpr bool kEs = false;
const char* kHeader = "#version 330 core\n";
#endif

const char* kVertex = R"(
layout(location = 0) in vec2 aPos;
layout(location = 1) in vec2 aUV;
uniform vec2 uView;
out vec2 vUV;
void main() {
    vUV = aUV;
    gl_Position = vec4(aPos.x / uView.x * 2.0 - 1.0, 1.0 - aPos.y / uView.y * 2.0, 0.0, 1.0);
}
)";

// uMode 0: a DS screen (a layer of the screens' array texture); 1: a filled box; 2: text (the font's coverage).
// The decorated frame ("Mar de noche", drawn here, no pictures): 3 the night sea behind the screens (uParam.x: seconds,
// the waves drift), 4 a soft shadow around the box uBox (window pixels; uParam.x: its reach), 5 a diamond (uColor,
// rim uParam), 6 a compass rose (uColor and uParam: its two golds).
// uSwap: the texture holds the software renderer's BGRA bytes uploaded as RGBA (ES has no GL_BGRA uploads).
const char* kFragment = R"(
in vec2 vUV;
out vec4 oColor;
uniform int uMode;
uniform sampler2DArray uTex;
uniform sampler2D uFont;
uniform float uLayer;
uniform vec4 uColor;
uniform int uSwap;
uniform vec2 uView;
uniform vec4 uBox;
uniform vec4 uParam;
uniform sampler2D uSprite;
float hash(vec2 p) { return fract(sin(dot(p, vec2(127.1, 311.7))) * 43758.5453); }
// One family of the rose's points: `n` of them from angle `a0`, `len` long; 1 inside (two-tone side in `side`).
float rose_points(vec2 q, float n, float a0, float len, float width, out float side) {
    float ang = atan(q.x, -q.y) - a0;
    float step_ = 6.2831853 / n;
    float k = floor(ang / step_ + 0.5);
    float th = ang - k * step_;
    float r = length(q);
    float u = r * cos(th), v = r * sin(th);
    side = v;
    float half_w = width * (1.0 - u / len);
    // (the pixel's size from r, which is smooth: v jumps where the nearest point changes, and fwidth(v) there would
    // leave a faint line out along every seam between two points)
    float aa = fwidth(r) * 1.2;
    return (u < 0.0 || u > len) ? 0.0 : clamp((half_w - abs(v)) / aa + 0.5, 0.0, 1.0);
}
void main() {
    if (uMode == 0) {
        vec3 c = texture(uTex, vec3(vUV, uLayer)).rgb;
        oColor = vec4(uSwap == 1 ? c.bgr : c, 1.0);
    }
    else if (uMode == 1) oColor = uColor;
    else if (uMode == 2) oColor = vec4(uColor.rgb, uColor.a * texture(uFont, vUV).r);
    else if (uMode == 3) {
        // Night sea: deep blue down to teal, seven slow waves in the lower half, stars above, a moon's glow.
        vec2 px = vUV * uView;
        float u = uView.y / 900.0;  // (designed at 900 pixels high)
        vec3 c = vec3(8.0 + 10.0 * vUV.y, 18.0 + 30.0 * vUV.y, 40.0 + 50.0 * vUV.y) / 255.0;
        float w = 0.0;
        for (int i = 0; i < 7; i++) {
            float k = float(i);
            float curve = uView.y * (0.55 + 0.065 * k) + (6.0 + 2.0 * k) * u *
                          sin(px.x / u * (0.006 + 0.0012 * k) + k * 1.7 + uParam.x * (0.10 + 0.03 * k));
            float s = (1.2 + 0.25 * k) * u;
            w += exp(-(px.y - curve) * (px.y - curve) / (2.0 * s * s)) * (0.18 + 0.03 * k);
        }
        c += w * vec3(90.0, 150.0, 190.0) / 255.0;
        vec2 g = (px - vec2(uView.x * 0.84, uView.y * 0.02)) / vec2(uView.x * 0.28, uView.y * 0.38);
        c += vec3(120.0, 170.0, 220.0) / 255.0 * 0.20 * exp(-dot(g, g) * 1.3);
        vec2 cell = floor(px / (9.0 * u));
        float h = hash(cell);
        if (h > 0.9935 && vUV.y < 0.5) {
            vec2 f = fract(px / (9.0 * u)) - 0.5;
            float twinkle = 0.55 + 0.45 * sin(uParam.x * (1.0 + 2.0 * fract(h * 97.0)) + h * 60.0);
            c += vec3(0.92, 0.94, 1.0) * twinkle * smoothstep(0.22, 0.0, length(f)) * (1.0 - vUV.y * 1.6);
        }
        oColor = vec4(c, 1.0);
    }
    else if (uMode == 4) {
        vec2 px = vec2(gl_FragCoord.x, uView.y - gl_FragCoord.y);
        vec2 d = max(uBox.xy - px, px - uBox.zw);
        float dist = length(max(d, 0.0));
        oColor = vec4(uColor.rgb, uColor.a * (1.0 - smoothstep(0.0, uParam.x, dist)));
    }
    else if (uMode == 5) {
        vec2 q = abs(vUV * 2.0 - 1.0);
        float dd = q.x + q.y, aa = fwidth(dd) * 1.2;
        float inside = clamp((1.0 - dd) / aa + 0.5, 0.0, 1.0);
        float core = clamp((0.62 - dd) / aa + 0.5, 0.0, 1.0);
        oColor = vec4(mix(uParam.rgb, uColor.rgb, core), inside);
    }
    else if (uMode == 7) {
        // A sprite of the game's (the showcase's atlas): in its colours (uParam.y: opacity), or as a silhouette in
        // uColor (uParam.x 1: not obtained yet).
        vec4 t = texture(uSprite, vUV);
        oColor = uParam.x > 0.5 ? vec4(uColor.rgb, uColor.a * t.a) : vec4(t.rgb, t.a * uParam.y);
    }
    else {
        // Compass rose: 4 long points, 4 between them, 8 short ones, each half light and half shaded; a fine ring.
        vec2 q = vUV * 2.0 - 1.0;
        float side, a;
        vec3 col = uColor.rgb;
        float cover = 0.0;
        a = rose_points(q, 4.0, 0.0, 0.92, 0.13, side);
        if (a > 0.0) { col = side > 0.0 ? uColor.rgb : uParam.rgb; cover = a; }
        else {
            a = rose_points(q, 4.0, 0.7853982, 0.58, 0.11, side);
            if (a > 0.0) { col = side > 0.0 ? uColor.rgb : uParam.rgb; cover = a; }
            else {
                a = rose_points(q, 8.0, 0.3926991, 0.38, 0.08, side);
                if (a > 0.0) { col = uParam.rgb; cover = a; }
            }
        }
        float r = length(q), ring_aa = fwidth(r) * 1.2;
        float ring = clamp((0.012 - abs(r - 0.985)) / ring_aa + 0.5, 0.0, 1.0);
        if (ring > cover) { col = uParam.rgb; cover = ring; }
        oColor = vec4(col, cover * uColor.a);
    }
}
)";

unsigned compile(unsigned type, const char* body, std::string& error) {
    const unsigned s = glCreateShader(type);
    const char* src[2] = {kHeader, body};
    glShaderSource(s, 2, src, nullptr);
    glCompileShader(s);
    int ok = 0;
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[1024] = {};
        glGetShaderInfoLog(s, sizeof log, nullptr, log);
        error = std::string("shader: ") + log;
        glDeleteShader(s);
        return 0;
    }
    return s;
}

void set_color(int location, uint32_t argb) {
    glUniform4f(location, float((argb >> 16) & 0xFF) / 255.0f, float((argb >> 8) & 0xFF) / 255.0f,
                float(argb & 0xFF) / 255.0f, float(argb >> 24) / 255.0f);
}

}  // namespace

bool GlPresenter::init(SDL_Window* window, std::string& error) {
    window_ = window;
#ifdef __ANDROID__
    // OpenGL ES (the attributes were set before the window was made, see set_gl_attributes): 3.2 for the GPU
    // renderer, else 3.0 for the software renderer's picture.
    const int versions[][2] = {{3, 2}, {3, 0}};
#else
    set_gl_attributes();
    const int versions[][2] = {{4, 3}, {3, 3}};
#endif
    for (const auto& v : versions) {
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, v[0]);
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, v[1]);
        if ((context_ = SDL_GL_CreateContext(window))) break;
    }
    if (!context_) {
        error = std::string(kEs ? "OpenGL ES 3.0" : "OpenGL 3.3") + " is not available: " + SDL_GetError();
        return false;
    }
    SDL_GL_MakeCurrent(window, context_);
    if (!gladLoadGLLoader(reinterpret_cast<GLADloadproc>(SDL_GL_GetProcAddress))) {
        error = "cannot load the OpenGL functions";
        return false;
    }
    SDL_GL_SetSwapInterval(0);  // (the game paces itself to the DS's 59.83 Hz; set_vsync() turns the wait on)
    if (const char* v = reinterpret_cast<const char*>(glGetString(GL_VERSION))) version_ = v;
    if (const char* r = reinterpret_cast<const char*>(glGetString(GL_RENDERER))) version_ += std::string(" (") + r + ")";
#if defined(__ANDROID__)
    gpu_ok_ = GLAD_GL_VERSION_3_2 && install_gles_compat();
#elif defined(PH_GLES_TEST)
    gpu_ok_ = install_gles_compat();  // (the phone's shims, on desktop GL: the gles-test build)
    std::fprintf(stderr, "video: gles-test build: the phone's ES shaders and shims\n");
#else
    gpu_ok_ = true;
#endif

    const unsigned vs = compile(GL_VERTEX_SHADER, kVertex, error);
    const unsigned fs = vs ? compile(GL_FRAGMENT_SHADER, kFragment, error) : 0;
    if (!vs || !fs) return false;
    program_ = glCreateProgram();
    glAttachShader(program_, vs);
    glAttachShader(program_, fs);
    glLinkProgram(program_);
    glDeleteShader(vs);
    glDeleteShader(fs);
    int ok = 0;
    glGetProgramiv(program_, GL_LINK_STATUS, &ok);
    if (!ok) {
        error = "cannot link the display shader";
        return false;
    }
    u_view_ = glGetUniformLocation(program_, "uView");
    u_mode_ = glGetUniformLocation(program_, "uMode");
    u_layer_ = glGetUniformLocation(program_, "uLayer");
    u_color_ = glGetUniformLocation(program_, "uColor");
    u_tex_ = glGetUniformLocation(program_, "uTex");
    u_font_ = glGetUniformLocation(program_, "uFont");
    u_swap_ = glGetUniformLocation(program_, "uSwap");
    u_box_ = glGetUniformLocation(program_, "uBox");
    u_param_ = glGetUniformLocation(program_, "uParam");
    u_sprite_ = glGetUniformLocation(program_, "uSprite");

    glGenVertexArrays(1, &vao_);
    glGenBuffers(1, &vbo_);
    glBindVertexArray(vao_);
    glBindBuffer(GL_ARRAY_BUFFER, vbo_);
    glBufferData(GL_ARRAY_BUFFER, sizeof(float) * 24, nullptr, GL_DYNAMIC_DRAW);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, sizeof(float) * 4, reinterpret_cast<void*>(0));
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, sizeof(float) * 4, reinterpret_cast<void*>(sizeof(float) * 2));
    glEnableVertexAttribArray(0);
    glEnableVertexAttribArray(1);
    glBindVertexArray(0);

    // The software renderer's two screens.
    glGenTextures(1, &soft_tex_);
    glBindTexture(GL_TEXTURE_2D_ARRAY, soft_tex_);
    glTexImage3D(GL_TEXTURE_2D_ARRAY, 0, GL_RGBA8, 256, 192, 2, 0, kEs ? GL_RGBA : GL_BGRA, GL_UNSIGNED_BYTE, nullptr);
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

    // The font: Latin-1, 256 characters of 8x8 in a 16 x 16 grid (ASCII, then the accented letters from U+00A0).
    std::vector<uint8_t> atlas(128 * 128, 0);
    for (int c = 0; c < 256; c++) {
        const unsigned char* glyph = c < 128 ? font8x8_basic[c] : c >= 0xA0 ? font8x8_ext_latin[c - 0xA0] : nullptr;
        if (!glyph) continue;
        for (int y = 0; y < 8; y++)
            for (int x = 0; x < 8; x++)
                if (glyph[y] & (1u << x)) atlas[size_t((c / 16) * 8 + y) * 128 + size_t((c % 16) * 8 + x)] = 255;
    }
    glGenTextures(1, &font_tex_);
    glBindTexture(GL_TEXTURE_2D, font_tex_);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_R8, 128, 128, 0, GL_RED, GL_UNSIGNED_BYTE, atlas.data());
    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

    // The save state slots' pictures: both screens of each, two layers a slot.
    glGenTextures(1, &thumb_tex_);
    glBindTexture(GL_TEXTURE_2D_ARRAY, thumb_tex_);
    glTexImage3D(GL_TEXTURE_2D_ARRAY, 0, GL_RGBA8, 256, 192, kThumbLayers, 0, kEs ? GL_RGBA : GL_BGRA, GL_UNSIGNED_BYTE,
                 nullptr);
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

    glGenFramebuffers(1, &read_fbo_);
    return true;
}

void GlPresenter::shutdown() {
    if (!context_) return;
    glDeleteFramebuffers(1, &read_fbo_);
    glDeleteTextures(1, &soft_tex_);
    glDeleteTextures(1, &thumb_tex_);
    glDeleteTextures(1, &font_tex_);
    if (sprite_tex_) glDeleteTextures(1, &sprite_tex_);
    sprite_tex_ = 0;
    if (rom_font_tex_) glDeleteTextures(1, &rom_font_tex_);
    rom_font_tex_ = 0;
    for (unsigned& p : console_program_) {
        if (p) glDeleteProgram(p);
        p = 0;
    }
    if (console_tex_) glDeleteTextures(1, &console_tex_);
    if (console_fbo_) glDeleteFramebuffers(1, &console_fbo_);
    console_tex_ = console_fbo_ = 0;
    console_w_ = console_h_ = 0;
    console_model_ = -1;
    if (hd_font_tex_) glDeleteTextures(1, &hd_font_tex_);
    hd_font_tex_ = 0;
    hd_atlas_px_ = 0.0f;
    hd_glyphs_.clear();
    glDeleteBuffers(1, &vbo_);
    glDeleteVertexArrays(1, &vao_);
    glDeleteProgram(program_);
    SDL_GL_MakeCurrent(window_, nullptr);
    SDL_GL_DestroyContext(context_);
    context_ = nullptr;
}


void GlPresenter::begin(int width, int height) {
    width_ = width > 0 ? width : 1;
    height_ = height > 0 ? height : 1;
    // The runtime's GPU renderer leaves its own state behind: set everything this draw relies on.
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    if (!capture_path_.empty() && !capture_fbo_) {
        glGenTextures(1, &capture_tex_);
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, capture_tex_);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, width_, height_, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glGenFramebuffers(1, &capture_fbo_);
        glBindFramebuffer(GL_FRAMEBUFFER, capture_fbo_);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, capture_tex_, 0);
    }
    glViewport(0, 0, width_, height_);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_STENCIL_TEST);
    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_CULL_FACE);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    glUseProgram(program_);
    glBindVertexArray(vao_);
    glBindBuffer(GL_ARRAY_BUFFER, vbo_);
    glUniform2f(u_view_, float(width_), float(height_));
    glUniform1i(u_tex_, 0);
    glUniform1i(u_font_, 1);
    glUniform1i(u_sprite_, 2);
    glUniform1i(u_swap_, 0);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
}

void GlPresenter::quad(const Rect& r, float u0, float v0, float u1, float v1, float angle) {
    const float x0 = r.x, y0 = r.y, x1 = r.x + r.w, y1 = r.y + r.h;
    float v[24] = {x0, y0, u0, v0, x1, y0, u1, v0, x1, y1, u1, v1,
                   x0, y0, u0, v0, x1, y1, u1, v1, x0, y1, u0, v1};
    if (angle != 0) {
        const float cx = (x0 + x1) / 2, cy = (y0 + y1) / 2, c = std::cos(angle), s = std::sin(angle);
        for (int i = 0; i < 24; i += 4) {
            const float dx = v[i] - cx, dy = v[i + 1] - cy;
            v[i] = cx + dx * c - dy * s, v[i + 1] = cy + dx * s + dy * c;
        }
    }
    glBufferSubData(GL_ARRAY_BUFFER, 0, sizeof v, v);
    glDrawArrays(GL_TRIANGLES, 0, 6);
}

void GlPresenter::screen(const ntr::Frame& frame, int layer, const Rect& where, bool smooth, bool wide) {
    glActiveTexture(GL_TEXTURE0);
    if (frame.top && frame.bottom) {
        glBindTexture(GL_TEXTURE_2D_ARRAY, soft_tex_);
        glTexSubImage3D(GL_TEXTURE_2D_ARRAY, 0, 0, 0, layer, 256, 192, 1, kEs ? GL_RGBA : GL_BGRA, GL_UNSIGNED_BYTE,
                        layer == 0 ? frame.top : frame.bottom);
    } else if (frame.gl_texture) {
        glBindTexture(GL_TEXTURE_2D_ARRAY, frame.gl_texture);
    } else {
        return;
    }
    const int f = smooth ? GL_LINEAR : GL_NEAREST;
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MIN_FILTER, f);
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MAG_FILTER, f);
    // A widened picture (the GPU renderer's wide_extra) has the screen's 256 pixels in the middle; the wide screen
    // itself is shown whole when asked for (widescreen).
    float u0 = 0, u1 = 1;
    if (frame.wide_extra > 0 && !(wide && layer == frame.wide_layer)) {
        const float total = 256.0f + 2.0f * float(frame.wide_extra);
        u0 = float(frame.wide_extra) / total;
        u1 = 1 - u0;
    }
    glUniform1i(u_mode_, 0);
    glUniform1f(u_layer_, float(layer));
    glUniform1i(u_swap_, kEs && frame.top && frame.bottom ? 1 : 0);
    glDisable(GL_BLEND);
    quad(where, u0, 0, u1, 1);
    glEnable(GL_BLEND);
    glUniform1i(u_swap_, 0);
}

void GlPresenter::reset_hd_atlas(float px_height) {
    if (!hd_font_tex_) glGenTextures(1, &hd_font_tex_);
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, hd_font_tex_);
    std::vector<uint8_t> zeros(size_t(kHdAtlasSize) * size_t(kHdAtlasSize), 0);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_R8, kHdAtlasSize, kHdAtlasSize, 0, GL_RED, GL_UNSIGNED_BYTE, zeros.data());
    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glActiveTexture(GL_TEXTURE0);
    hd_atlas_px_ = px_height;
    hd_pen_x_ = 1;
    hd_pen_y_ = 1;
    hd_row_h_ = 0;
    hd_glyphs_.clear();
}

const GlPresenter::HdAtlasGlyph* GlPresenter::get_hd_glyph(uint16_t codepoint) {
    if (auto it = hd_glyphs_.find(codepoint); it != hd_glyphs_.end()) return &it->second;
    const stbtt_fontinfo* font = hd_font_info();
    if (!font || !hd_font_tex_ || hd_atlas_px_ <= 0.0f) return nullptr;

    // Calibrate scale on capital 'H' height so Inter Bold matches the DS dialogue box proportions cleanly.
    int hx0 = 0, hy0 = 0, hx1 = 0, hy1 = 0;
    stbtt_GetCodepointBox(font, 'H', &hx0, &hy0, &hx1, &hy1);
    const float cap_units = float(hy1 - hy0);
    const float scale = (cap_units > 10.0f) ? (hd_atlas_px_ / cap_units) : stbtt_ScaleForPixelHeight(font, hd_atlas_px_ * 1.5f);
    int w = 0, h = 0, xoff = 0, yoff = 0;
    unsigned char* bmp = stbtt_GetCodepointBitmap(font, scale, scale, int(codepoint), &w, &h, &xoff, &yoff);

    HdAtlasGlyph g;
    g.w = w;
    g.h = h;
    g.xoff = xoff;
    g.yoff = yoff;
    int advance = 0, bearing = 0;
    stbtt_GetCodepointHMetrics(font, int(codepoint), &advance, &bearing);
    g.advance = float(advance) * scale;
    if (bmp && w > 0 && h > 0) {
        if (hd_pen_x_ + w + 1 > kHdAtlasSize) {
            hd_pen_x_ = 1;
            hd_pen_y_ += hd_row_h_ + 1;
            hd_row_h_ = 0;
        }
        if (hd_pen_y_ + h + 1 <= kHdAtlasSize) {
            glActiveTexture(GL_TEXTURE1);
            glBindTexture(GL_TEXTURE_2D, hd_font_tex_);
            glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
            glTexSubImage2D(GL_TEXTURE_2D, 0, hd_pen_x_, hd_pen_y_, w, h, GL_RED, GL_UNSIGNED_BYTE, bmp);
            glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
            glActiveTexture(GL_TEXTURE0);
            const float inv = 1.0f / float(kHdAtlasSize);
            g.u0 = float(hd_pen_x_) * inv;
            g.v0 = float(hd_pen_y_) * inv;
            g.u1 = float(hd_pen_x_ + w) * inv;
            g.v1 = float(hd_pen_y_ + h) * inv;
            g.empty = false;
            hd_pen_x_ += w + 1;
            hd_row_h_ = std::max(hd_row_h_, h);
        }
    }
    if (bmp) stbtt_FreeBitmap(bmp, nullptr);
    auto [it, _] = hd_glyphs_.emplace(codepoint, g);
    return &it->second;
}

void GlPresenter::draw_hd_text(int layer, const Rect& where, int wide_extra, const HudMove* hud, int hud_count) {
    hd_text_draw_list(layer, hd_scratch_);
    if (hd_scratch_.empty() || where.w <= 0.0f || where.h <= 0.0f) return;
    if (!hd_font_info()) return;

    const float sx = where.w / (256.0f + 2.0f * float(wide_extra));
    const float sy = where.h / 192.0f;
    // Calibrate capital height to 9.2 DS pixels (for a 16-DS-px cell).
    constexpr float kCapDsPx = 9.2f;
    const float target_cap_px = std::clamp(std::round(kCapDsPx * sy), 16.0f, 96.0f);
    if (!hd_font_tex_ || std::fabs(target_cap_px - hd_atlas_px_) > std::max(3.0f, hd_atlas_px_ * 0.15f)) {
        reset_hd_atlas(target_cap_px);
    }

    // Clip HD text strictly to the DS screen rectangle (OpenGL scissor Y originates at window bottom).
    const int sc_x = std::clamp(int(std::floor(where.x)), 0, width_);
    const int sc_y = std::clamp(int(std::floor(float(height_) - (where.y + where.h))), 0, height_);
    const int sc_w = std::clamp(int(std::ceil(where.w)), 0, width_ - sc_x);
    const int sc_h = std::clamp(int(std::ceil(where.h)), 0, height_ - sc_y);
    glEnable(GL_SCISSOR_TEST);
    glScissor(sc_x, sc_y, sc_w, sc_h);

    glUniform1i(u_mode_, 2);
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, hd_font_tex_);
    glActiveTexture(GL_TEXTURE0);

    // A letter's width in its place, at most a little more than the game's letter.
    const auto ink_of = [&](const HdGlyph& g) {
        HdInk ink;
        if (const HdAtlasGlyph* ag = get_hd_glyph(g.codepoint)) {
            const float k = kCapDsPx * g.cell_h / 16.0f / hd_atlas_px_;
            ink.width = std::min(float(ag->w) * k, std::max({1.0f, g.slot_w, g.char_w}) * 1.08f);
            ink.bearing = float(ag->xoff) * k, ink.advance = ag->advance * k;
        }
        return ink;
    };
    hd_layout(hd_scratch_, hd_left_, ink_of);
    for (size_t at = 0; at < hd_scratch_.size(); at++) {
        const HdGlyph& g = hd_scratch_[at];
        const HdAtlasGlyph* ag = get_hd_glyph(g.codepoint);
        if (!ag || ag->empty) continue;

        float ds_x = hd_left_[at];
        const float ds_y = g.ds_y;
        for (int i = 0; i < hud_count; ++i) {
            const HudMove& m = hud[i];
            // (The whole box inside the moved piece, not just this letter: ph_text.hpp.)
            if (g.box_x0 >= float(m.x0) - 1.0f && g.box_x1 <= float(m.x1) + 1.0f && g.box_y0 >= float(m.y0) - 1.0f &&
                g.box_y1 <= float(m.y1) + 1.0f) {
                ds_x += float(m.dx);
                break;
            }
        }

        const float cell_ratio = g.cell_h / 16.0f;
        const float scale_y = (kCapDsPx * cell_ratio * sy) / hd_atlas_px_;
        const float draw_w = ink_of(g).width * sx;
        const float draw_h = float(ag->h) * scale_y;
        const float draw_x = where.x + (ds_x + float(wide_extra)) * sx;
        const float base_y = where.y + (ds_y + g.baseline - 1.5f) * sy;
        const float draw_y = base_y + float(ag->yoff) * scale_y;

        // Add a subtle dark shadow behind light text (white/colored on dark boxes); keep dark ink crisp on parchment.
        const float r = float((g.argb >> 16) & 0xFFu) / 255.0f;
        const float gr = float((g.argb >> 8) & 0xFFu) / 255.0f;
        const float b = float(g.argb & 0xFFu) / 255.0f;
        const float luma = 0.299f * r + 0.587f * gr + 0.114f * b;
        if (luma > 0.45f) {
            set_color(u_color_, 0x80000000u);
            quad({draw_x + 0.45f * sx, draw_y + 0.65f * sy, draw_w, draw_h}, ag->u0, ag->v0, ag->u1, ag->v1);
        }

        set_color(u_color_, g.argb);
        quad({draw_x, draw_y, draw_w, draw_h}, ag->u0, ag->v0, ag->u1, ag->v1);
    }

    glDisable(GL_SCISSOR_TEST);
}

void GlPresenter::fill(const Rect& where, uint32_t argb) {
    glUniform1i(u_mode_, 1);
    set_color(u_color_, argb);
    quad(where, 0, 0, 0, 0);
}

// ---- the decorated frame, "Mar de noche" (the shader's modes 3-6) ------------------------------------------------

void GlPresenter::night_sea(float seconds) {
    glUniform1i(u_mode_, 3);
    glUniform4f(u_param_, seconds, 0, 0, 0);
    quad({0, 0, float(width_), float(height_)}, 0, 0, 1, 1);
}

void GlPresenter::soft_shadow(const Rect& box, float reach, uint32_t argb) {
    glUniform1i(u_mode_, 4);
    set_color(u_color_, argb);
    glUniform4f(u_box_, box.x, box.y, box.x + box.w, box.y + box.h);
    glUniform4f(u_param_, reach, 0, 0, 0);
    quad({box.x - reach, box.y - reach, box.w + 2 * reach, box.h + 2 * reach}, 0, 0, 1, 1);
}

void GlPresenter::diamond(float cx, float cy, float half, uint32_t argb, uint32_t rim) {
    glUniform1i(u_mode_, 5);
    set_color(u_color_, argb);
    set_color(u_param_, rim);
    quad({cx - half, cy - half, 2 * half, 2 * half}, 0, 0, 1, 1);
}

void GlPresenter::set_sprite_atlas(const SpriteAtlas& atlas) {
    if (atlas.width <= 0 || atlas.height <= 0) return;
    if (!sprite_tex_) glGenTextures(1, &sprite_tex_);
    glActiveTexture(GL_TEXTURE2);
    glBindTexture(GL_TEXTURE_2D, sprite_tex_);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, atlas.width, atlas.height, 0, GL_RGBA, GL_UNSIGNED_BYTE, atlas.rgba.data());
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);  // (the DS's pixels, sharp)
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glActiveTexture(GL_TEXTURE0);
    sprite_w_ = atlas.width, sprite_h_ = atlas.height;
}

void GlPresenter::update_sprite(const SpriteRect& r, const uint32_t* rgba) {
    if (!sprite_tex_ || r.w <= 0) return;
    glActiveTexture(GL_TEXTURE2);
    glBindTexture(GL_TEXTURE_2D, sprite_tex_);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    glTexSubImage2D(GL_TEXTURE_2D, 0, r.x, r.y, r.w, r.h, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
    glActiveTexture(GL_TEXTURE0);
}

void GlPresenter::sprite(const SpriteRect& src, const Rect& dst, bool silhouette, uint32_t silhouette_argb, float alpha, float angle) {
    if (!sprite_tex_ || src.w <= 0) return;
    glActiveTexture(GL_TEXTURE2);
    glBindTexture(GL_TEXTURE_2D, sprite_tex_);
    glActiveTexture(GL_TEXTURE0);
    glUniform1i(u_mode_, 7);
    set_color(u_color_, silhouette_argb);
    glUniform4f(u_param_, silhouette ? 1.0f : 0.0f, alpha, 0, 0);
    const float sw = float(sprite_w_), sh = float(sprite_h_);
    quad(dst, float(src.x) / sw, float(src.y) / sh, float(src.x + src.w) / sw, float(src.y + src.h) / sh, angle);
}

void GlPresenter::gold_frame(const Rect& r, float n, float d, float u, uint32_t light, uint32_t deep) {
    const auto box = [&](float grow, float t, uint32_t c) {
        const float x0 = r.x - grow, y0 = r.y - grow, x1 = r.x + r.w + grow, y1 = r.y + r.h + grow;
        fill({x0, y0, x1 - x0, t}, c);
        fill({x0, y1 - t, x1 - x0, t}, c);
        fill({x0, y0, t, y1 - y0}, c);
        fill({x1 - t, y0, t, y1 - y0}, c);
    };
    box(n, std::max(1.0f, 2.0f * u), light);
    box(n - 5.0f * u, std::max(1.0f, 1.0f * u), deep);
    for (const float cx : {r.x - n, r.x + r.w + n})
        for (const float cy : {r.y - n, r.y + r.h + n}) diamond(cx, cy, d, light, deep);
}

void GlPresenter::compass(float cx, float cy, float radius, uint32_t light, uint32_t shade) {
    glUniform1i(u_mode_, 6);
    set_color(u_color_, light);
    set_color(u_param_, shade);
    quad({cx - radius, cy - radius, 2 * radius, 2 * radius}, 0, 0, 1, 1);
}

// ---- the console round the two screens ---------------------------------------------------------------------------
bool GlPresenter::prepare_console(int model) {
    if (model < 0 || model >= console::kModelCount || console_failed_[size_t(model)]) return false;
    unsigned& program = console_program_[size_t(model)];
    if (!program) {
        static const char* kConsoleVertex = R"(
layout(location = 0) in vec2 aPos;
uniform vec3 uMap;
uniform vec2 uView;
out vec2 vP;
void main() {
    vP = aPos * uMap.z + uMap.xy;
    gl_Position = vec4(aPos.x / uView.x * 2.0 - 1.0, 1.0 - aPos.y / uView.y * 2.0, 0.0, 1.0);
}
)";
        std::string error, fragment;
        for (const char* part : kConsoleCommon) fragment += part;
        for (const char* const* part = kConsoleModels[model]; *part; part++) fragment += *part;
        const unsigned vs = compile(GL_VERTEX_SHADER, kConsoleVertex, error);
        const unsigned fs = vs ? compile(GL_FRAGMENT_SHADER, fragment.c_str(), error) : 0;
        int ok = 0;
        if (vs && fs) {
            program = glCreateProgram();
            glAttachShader(program, vs);
            glAttachShader(program, fs);
            glLinkProgram(program);
            glGetProgramiv(program, GL_LINK_STATUS, &ok);
            if (!ok) error = "cannot link";
        }
        if (vs) glDeleteShader(vs);
        if (fs) glDeleteShader(fs);
        if (!ok) {
            std::fprintf(stderr, "video: the console cannot be drawn: %s\n", error.c_str());
            if (program) glDeleteProgram(program);
            program = 0;
            console_failed_[size_t(model)] = true;
            return false;
        }
        if (!console_tex_) glGenTextures(1, &console_tex_), glGenFramebuffers(1, &console_fbo_);
    }
    return true;
}

void GlPresenter::console(const Rect& body, int model, int color, uint32_t pressed) {
    if (!prepare_console(model)) return;
    const unsigned program = console_program_[size_t(model)];
    const console::Model& c = console::kModels[model];
    const float k = body.w / c.w;
    const int w = int(std::ceil((c.w + 2 * console::kMargin) * k)), h = int(std::ceil((c.h + 2 * console::kMargin) * k));
    // The console's corner on a whole pixel of the texture, as it is on the window's: its lines stay sharp.
    const float corner = std::floor(console::kMargin * k);
    glActiveTexture(GL_TEXTURE2);
    glBindTexture(GL_TEXTURE_2D, console_tex_);
    if (w != console_w_ || h != console_h_ || k != console_k_ || model != console_model_ || color != console_color_ ||
        pressed != console_pressed_) {
        if (w != console_w_ || h != console_h_) {
            glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);  // (drawn pixel for pixel)
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        }
        console_w_ = w, console_h_ = h, console_k_ = k;
        console_model_ = model, console_color_ = color, console_pressed_ = pressed;
        glBindFramebuffer(GL_FRAMEBUFFER, console_fbo_);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, console_tex_, 0);
        glViewport(0, 0, w, h);
        glDisable(GL_BLEND);
        glUseProgram(program);
        glUniform2f(glGetUniformLocation(program, "uView"), float(w), float(h));
        glUniform3f(glGetUniformLocation(program, "uMap"), -corner / k, -corner / k, 1.0f / k);
        glUniform1i(glGetUniformLocation(program, "uFinish"), color);
        glUniform1i(glGetUniformLocation(program, "uPressed"), int(pressed));
        glUniform1f(glGetUniformLocation(program, "uSeconds"), 0.0f);
        quad({0, 0, float(w), float(h)}, 0, 0, 1, 1);
        glUseProgram(program_);
        glEnable(GL_BLEND);
        glBindFramebuffer(GL_FRAMEBUFFER, capture_fbo_);  // (0 but in a capture)
        glViewport(0, 0, width_, height_);
    }
    glActiveTexture(GL_TEXTURE0);
    glUniform1i(u_mode_, 7);
    glUniform4f(u_param_, 0, 1, 0, 0);
    quad({body.x - corner, body.y - corner, float(w), float(h)}, 0, 1, 1, 0);  // (the texture's rows go up)
}

void GlPresenter::set_vsync(bool on) {
    // Without it every swap lands mid-scan: with 3D interpolated to 60 each frame differs, so the tear shows.
    if (!SDL_GL_SetSwapInterval(on ? 1 : 0)) std::fprintf(stderr, "video: vsync %s failed: %s\n", on ? "on" : "off", SDL_GetError());
    else std::fprintf(stderr, "video: vsync %s\n", on ? "on" : "off");
}

float GlPresenter::text(float x, float y, float size, const std::string& s, uint32_t argb) {
    glUniform1i(u_mode_, 2);
    set_color(u_color_, argb);
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, font_tex_);
    glActiveTexture(GL_TEXTURE0);
    float cx = x;
    for (unsigned char c : s) {  // (Latin-1: ph::tr() turns the translations' UTF-8 into it, one byte a letter)
        if (c >= 128 && c < 0xA0) c = '?';
        const float u0 = float(c % 16) * 8.0f / 128.0f, v0 = float(c / 16) * 8.0f / 128.0f;
        quad({cx, y, size, size}, u0, v0, u0 + 8.0f / 128.0f, v0 + 8.0f / 128.0f);
        cx += size;
    }
    return cx - x;
}

void GlPresenter::set_rom_font(const RomFont& font) {
    if (!font.ok()) return;
    if (!rom_font_tex_) glGenTextures(1, &rom_font_tex_);
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, rom_font_tex_);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_R8, font.atlas_w, font.atlas_h, 0, GL_RED, GL_UNSIGNED_BYTE, font.coverage.data());
    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);  // (the DS's pixels, sharp, as the sprites)
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glActiveTexture(GL_TEXTURE0);
    rom_font_ = font;
    rom_font_.coverage.assign(1, 0);  // (in the texture now; ok() stays true)
}

float GlPresenter::rom_text_width(float scale, const std::string& s) const {
    if (!rom_font_tex_) return 10.0f * scale * float(s.size());
    float w = 0;
    for (const unsigned char c : s) {
        const RomFont::Glyph& g = rom_font_.glyph[c];
        w += float(g.ok ? g.advance : rom_font_.cell_w / 2) * scale;
    }
    return w;
}

float GlPresenter::rom_text(float x, float y, float scale, const std::string& s, uint32_t argb) {
    if (!rom_font_tex_) return text(x, y + 3.0f * scale, 10.0f * scale, s, argb);
    glUniform1i(u_mode_, 2);
    set_color(u_color_, argb);
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, rom_font_tex_);
    glActiveTexture(GL_TEXTURE0);
    const float aw = float(rom_font_.atlas_w), ah = float(rom_font_.atlas_h);
    float cx = x;
    for (const unsigned char c : s) {
        const RomFont::Glyph& g = rom_font_.glyph[c];
        if (g.ok && g.width > 0) {
            const float u0 = float(rom_font_.cell_x(c)), v0 = float(rom_font_.cell_y(c));
            quad({cx + float(g.left) * scale, y, float(g.width) * scale, float(rom_font_.cell_h) * scale}, u0 / aw, v0 / ah,
                 (u0 + float(g.width)) / aw, (v0 + float(rom_font_.cell_h)) / ah);
        }
        cx += float(g.ok ? g.advance : rom_font_.cell_w / 2) * scale;
    }
    return cx - x;
}

void GlPresenter::set_thumbnail(int slot, const uint32_t* pixels) {
    if (slot < 0 || slot * 2 + 1 >= kThumbLayers || !pixels) return;
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D_ARRAY, thumb_tex_);
    glTexSubImage3D(GL_TEXTURE_2D_ARRAY, 0, 0, 0, slot * 2, 256, 192, 2, kEs ? GL_RGBA : GL_BGRA, GL_UNSIGNED_BYTE, pixels);
}

void GlPresenter::thumbnail(int slot, int layer, const Rect& where) {
    if (slot < 0 || slot * 2 + 1 >= kThumbLayers) return;
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D_ARRAY, thumb_tex_);
    glUniform1i(u_mode_, 0);
    glUniform1f(u_layer_, float(slot * 2 + layer));
    glUniform1i(u_swap_, kEs ? 1 : 0);
    quad(where, 0, 0, 1, 1);
    glUniform1i(u_swap_, 0);
}

void GlPresenter::end() {
#if defined(PH_GL_DIAGNOSTICS)
    // OpenGL error polling can force driver work on some phones; enable only for diagnosis.
    for (GLenum e; errors_logged_ < 40 && (e = glGetError()) != GL_NO_ERROR;)
        std::fprintf(stderr, "video: OpenGL error 0x%04x (%d logged)\n", unsigned(e), ++errors_logged_);
#endif
    glBindVertexArray(0);
    glUseProgram(0);
    if (capture_fbo_) {
        std::vector<uint32_t> up(size_t(width_) * size_t(height_)), down(up.size());  // (OpenGL's rows go up)
        glBindFramebuffer(GL_FRAMEBUFFER, capture_fbo_);
        glPixelStorei(GL_PACK_ALIGNMENT, 4);
        glReadBuffer(GL_COLOR_ATTACHMENT0);
        glReadPixels(0, 0, width_, height_, GL_RGBA, GL_UNSIGNED_BYTE, up.data());
        for (int y = 0; y < height_; y++)
            for (int x = 0; x < width_; x++) {
                const uint32_t p = up[size_t(height_ - 1 - y) * size_t(width_) + size_t(x)];
                down[size_t(y) * size_t(width_) + size_t(x)] = 0xFF000000u | (p & 0xFFu) << 16 | (p & 0xFF00u) | (p >> 16 & 0xFFu);
            }
        if (!write_png(capture_path_, down.data(), width_, height_))
            std::fprintf(stderr, "capture: cannot write %s\n", capture_path_.c_str());
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        glDeleteFramebuffers(1, &capture_fbo_);
        glDeleteTextures(1, &capture_tex_);
        capture_fbo_ = capture_tex_ = 0;
        capture_path_.clear();
    }
    if (!SDL_GL_SwapWindow(window_)) {
        if (errors_logged_ < 40) {
            std::fprintf(stderr, "video: SDL_GL_SwapWindow failed: %s\n", SDL_GetError());
            ++errors_logged_;
        }
    }
}

bool GlPresenter::read_screens(const ntr::Frame& frame, std::vector<uint32_t>& out, int& width, int& height) {
    if (frame.top && frame.bottom) {
        width = 256;
        height = 384;
        out.resize(size_t(width) * height);
        std::memcpy(out.data(), frame.top, sizeof(uint32_t) * 256 * 192);
        std::memcpy(out.data() + 256 * 192, frame.bottom, sizeof(uint32_t) * 256 * 192);
        return true;
    }
    if (!frame.gl_texture) return false;
    int w = 0, h = 0;
    glBindTexture(GL_TEXTURE_2D_ARRAY, frame.gl_texture);
    glGetTexLevelParameteriv(GL_TEXTURE_2D_ARRAY, 0, GL_TEXTURE_WIDTH, &w);
    glGetTexLevelParameteriv(GL_TEXTURE_2D_ARRAY, 0, GL_TEXTURE_HEIGHT, &h);
    if (w <= 0 || h <= 0) return false;
    width = w;
    height = h * 2;
    out.resize(size_t(w) * h * 2);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, read_fbo_);
    glPixelStorei(GL_PACK_ALIGNMENT, 4);
    for (int layer = 0; layer < 2; layer++) {
        glFramebufferTextureLayer(GL_READ_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, frame.gl_texture, 0, layer);
        glReadBuffer(GL_COLOR_ATTACHMENT0);
        glReadPixels(0, 0, w, h, kEs ? GL_RGBA : GL_BGRA, GL_UNSIGNED_BYTE, out.data() + size_t(layer) * w * h);
    }
    glBindFramebuffer(GL_READ_FRAMEBUFFER, 0);
    if (kEs)  // (RGBA bytes: to 0xAARRGGBB)
        for (uint32_t& p : out) p = (p & 0xFF00FF00u) | (p & 0xFFu) << 16 | (p >> 16 & 0xFFu);
    return true;
}

void set_gl_attributes() {
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
#ifdef __ANDROID__
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 2);
    SDL_GL_SetAttribute(SDL_GL_RED_SIZE, 8);
    SDL_GL_SetAttribute(SDL_GL_GREEN_SIZE, 8);
    SDL_GL_SetAttribute(SDL_GL_BLUE_SIZE, 8);
    SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 0);
#else
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_FLAGS, SDL_GL_CONTEXT_FORWARD_COMPATIBLE_FLAG);
#endif
}

void GlPresenter::release() { SDL_GL_MakeCurrent(window_, nullptr); }

bool GlPresenter::acquire() {
    if (!SDL_GL_MakeCurrent(window_, context_)) return false;
    return SDL_GL_GetCurrentContext() == context_ && program_ && glIsProgram(program_) && vao_ && glIsVertexArray(vao_);
}

bool GlPresenter::recover(std::string& error) {
    // A context lost by Android invalidates all GL names. Abandon those names instead of
    // deleting them in the replacement context, then create a fresh presenter context.
    SDL_GL_MakeCurrent(window_, nullptr);
    context_ = nullptr;
    program_ = vao_ = vbo_ = soft_tex_ = font_tex_ = hd_font_tex_ = read_fbo_ = thumb_tex_ = 0;
    sprite_tex_ = rom_font_tex_ = capture_tex_ = capture_fbo_ = 0;
    console_program_ = {};
    console_failed_ = {};
    console_tex_ = console_fbo_ = 0;
    console_w_ = console_h_ = 0;
    console_model_ = -1;
    hd_atlas_px_ = 0.0f;
    hd_glyphs_.clear();
    checked_frame_texture_ = 0;
    checked_frame_texture_valid_ = true;
    u_view_ = u_mode_ = u_layer_ = u_color_ = u_tex_ = u_font_ = u_swap_ = u_box_ = u_param_ = u_sprite_ = -1;
    gpu_ok_ = false;
    errors_logged_ = 0;
    version_.clear();
    return init(window_, error);
}

bool GlPresenter::can_display(const ntr::Frame& frame) const {
    if (SDL_GL_GetCurrentContext() != context_ || !program_ || !vao_)
        return false;
    // Frame texture names are stable during normal rendering. Checking GL object validity every frame
    // can serialize the CPU with the driver, so only validate when the runtime changes the texture.
    if (frame.gl_texture != checked_frame_texture_) {
        checked_frame_texture_ = frame.gl_texture;
        checked_frame_texture_valid_ = !frame.gl_texture || glIsTexture(frame.gl_texture);
    }
    return checked_frame_texture_valid_;
}

}  // namespace ph
