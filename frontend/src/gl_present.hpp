// The display: OpenGL on the game's thread (OpenGL ES on the phone). Shows the DS screens from either renderer (the software one's pictures,
// uploaded, or the GPU renderer's texture at 2x-8x), plus filled boxes and 8x8 text for the menu and the FPS counter.
// Every call is made on the thread that called init() (the game thread: the runtime's GPU renderer needs the context
// current there).
#pragma once

#include <SDL3/SDL.h>

#include <array>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

#include "layout.hpp"
#include "ntr/runtime.hpp"
#include "ph_text.hpp"
#include "rom_sprites.hpp"

namespace ph {

class GlPresenter {
public:
    // Creates the window's OpenGL context (4.3 core, else 3.3 core) on the calling thread and loads its functions.
    bool init(SDL_Window* window, std::string& error);
    void shutdown();
    // Waits for the display's refresh on each swap (no tearing) or not. The game still paces itself to 59.83 Hz.
    void set_vsync(bool on);
    // The OpenGL version in use, e.g. "4.6.0 NVIDIA ...".
    std::string version() const { return version_; }
    // The runtime's GPU renderer can run on this context (on a phone: OpenGL ES 3.2, see gles_compat.hpp).
    bool gpu_ok() const { return gpu_ok_; }
    // The phone in the background: its window's surface goes, so the context is let go meanwhile.
    void release();
    bool acquire();
    // Rebuild the presenter after Android replaces or loses its EGL context.
    bool recover(std::string& error);
    bool can_display(const ntr::Frame& frame) const;

    // One displayed frame: begin, draw, end (shows it).
    void begin(int width, int height);  // window pixels
    // Layer 0 top, 1 bottom. `wide`: a widescreen picture's wide screen is shown whole (else its middle 256 pixels).
    void screen(const ntr::Frame& frame, int layer, const Rect& where, bool smooth, bool wide = false);
    // Optional HD vector text overlay for layer (0 top, 1 bottom), aligned to `where` (and any widescreen HUD moves).
    void draw_hd_text(int layer, const Rect& where, int wide_extra, const HudMove* hud = nullptr, int hud_count = 0);
    void fill(const Rect& where, uint32_t argb);
    // The decorated frame ("Mar de noche"), drawn by the shader: the night sea over the whole window (its waves drift
    // with `seconds`), a soft shadow reaching `reach` pixels around `box`, a diamond, a compass rose.
    void night_sea(float seconds);
    void soft_shadow(const Rect& box, float reach, uint32_t argb);
    void diamond(float cx, float cy, float half, uint32_t argb, uint32_t rim);
    void compass(float cx, float cy, float radius, uint32_t light, uint32_t shade);  // (as opaque as `light`)
    // The golden frame: two lines round `r` (the outer one `n` pixels out, the inner one 5 `u` inside it), a diamond of
    // half-size `d` on each outer corner. `u`: the design's pixel (900 pixels high). Golden, or in other colours.
    void gold_frame(const Rect& r, float n, float d, float u, uint32_t light = 0xFFD6B468, uint32_t deep = 0xFF96783C);
    // The console round the two screens (console_shader.hpp) over `body`: its model (console::kModels) and colour
    // (kFrameColors); `pressed` the DS's buttons held (ntr::Key bits), drawn pushed in. Drawn again only when one of
    // these changes.
    void console(const Rect& body, int model, int color, uint32_t pressed);
    // Compiles a model's shader (over a second the first time with some drivers, which keep it): before the game starts
    // rather than in its middle. False when it cannot be drawn.
    bool prepare_console(int model);
    // The game's own sprites (rom_sprites.hpp): the atlas uploaded once, then one drawn into `dst` in its colours (at
    // `alpha`), or as a silhouette in `silhouette_argb` (not obtained yet). Turned by `angle` (radians, clockwise) about its middle.
    void set_sprite_atlas(const SpriteAtlas& atlas);
    // One of its sprites has changed: `rgba` (0xAABBGGRR, r.w x r.h).
    void update_sprite(const SpriteRect& r, const uint32_t* rgba);
    void sprite(const SpriteRect& src, const Rect& dst, bool silhouette, uint32_t silhouette_argb, float alpha = 1.0f, float angle = 0);
    // The game's own font (rom_sprites.hpp): text at `scale` pixels a font pixel, its box's top left at (x, y); returns
    // the width. Latin-1, as tr() gives. Without the font, the 8x8 characters at about that size.
    void set_rom_font(const RomFont& font);
    float rom_text(float x, float y, float scale, const std::string& s, uint32_t argb);
    float rom_text_width(float scale, const std::string& s) const;
    // 8x8 characters at `size` pixels each; returns the width drawn.
    float text(float x, float y, float size, const std::string& s, uint32_t argb);
    void end();
    // Unattended tests: the next displayed frame (begin to end) is also written to `path`, a PNG of the whole window.
    // (Drawn to a texture of its own: a hidden window has no readable picture.)
    void capture(const std::string& path) { capture_path_ = path; }

    // Save state pictures: both screens (256 x 384, 0xAARRGGBB, top then bottom) of slot 0-11, kept in a texture;
    // thumbnail() draws one screen of one (layer 0 top, 1 bottom).
    void set_thumbnail(int slot, const uint32_t* pixels);
    void thumbnail(int slot, int layer, const Rect& where);

    // Both screens of `frame`, stacked (top then bottom), at the renderer's resolution, as 0xAARRGGBB rows.
    bool read_screens(const ntr::Frame& frame, std::vector<uint32_t>& out, int& width, int& height);

private:
    struct HdAtlasGlyph {
        float u0 = 0, v0 = 0, u1 = 0, v1 = 0;
        int w = 0, h = 0, xoff = 0, yoff = 0;
        float advance = 0;
        bool empty = true;
    };
    void quad(const Rect& r, float u0, float v0, float u1, float v1, float angle = 0);
    void reset_hd_atlas(float px_height);
    const HdAtlasGlyph* get_hd_glyph(uint16_t codepoint);

    SDL_Window* window_ = nullptr;
    SDL_GLContext context_ = nullptr;
    std::string version_;
    static constexpr int kThumbLayers = 32;  // (two a slot or autosave)
    static constexpr int kHdAtlasSize = 1024;
    unsigned program_ = 0, vao_ = 0, vbo_ = 0, soft_tex_ = 0, font_tex_ = 0, hd_font_tex_ = 0, read_fbo_ = 0, thumb_tex_ = 0;
    float hd_atlas_px_ = 0.0f;
    int hd_pen_x_ = 1, hd_pen_y_ = 1, hd_row_h_ = 0;
    std::unordered_map<uint16_t, HdAtlasGlyph> hd_glyphs_;
    std::vector<HdGlyph> hd_scratch_;
    std::vector<float> hd_left_;
    mutable unsigned checked_frame_texture_ = 0;
    mutable bool checked_frame_texture_valid_ = true;
    int u_view_ = -1, u_mode_ = -1, u_layer_ = -1, u_color_ = -1, u_tex_ = -1, u_font_ = -1;
    int u_swap_ = -1, u_box_ = -1, u_param_ = -1, u_sprite_ = -1;
    unsigned sprite_tex_ = 0, rom_font_tex_ = 0;
    std::array<unsigned, console::kModelCount> console_program_{};
    unsigned console_tex_ = 0, console_fbo_ = 0;
    std::array<bool, console::kModelCount> console_failed_{};
    int console_w_ = 0, console_h_ = 0, console_model_ = -1, console_color_ = -1;  // what console_tex_ holds
    float console_k_ = 0;
    uint32_t console_pressed_ = 0;
    RomFont rom_font_;  // (its measures; the letters are in the texture)
    std::string capture_path_;
    unsigned capture_tex_ = 0, capture_fbo_ = 0;
    int sprite_w_ = 1, sprite_h_ = 1;
    int width_ = 1, height_ = 1;
    bool gpu_ok_ = false;
    int errors_logged_ = 0;
};

// The GL context attributes, set before the window is made (Android picks the surface's format then).
void set_gl_attributes();

}  // namespace ph
