#ifndef SCREENCRAG_DAMAGE_RENDERER_H
#define SCREENCRAG_DAMAGE_RENDERER_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    SC_MODE_SUBTLE = 0,         /* Right ~27%: green hairlines + mild dim */
    SC_MODE_NATURAL = 1,        /* Right ~41%: half-dead ghosted LCD + green line + small COF pinch (Default) */
    SC_MODE_PURPLE = 2,         /* Right ~44%: OLED/T-CON green-channel failure with magenta lines & purple bleed */
    SC_MODE_SEVERE = 3,         /* Right ~50%: opaque powered-on dead half-blackout + bright seam lines */
    SC_MODE_CRUSHED_CORNER = 4, /* Lower-right impact ink pool (black/purple) + vertical/horizontal fault lines */
    SC_MODE_WRECKED = 5,        /* Right ~52% opaque dead half + failing horizontal bottom gate-driver strip */
    SC_MODE_COUNT = 6
} sc_damage_mode_t;

/* Human-readable preset title (matches Windows tray menu verbatim). */
const char *sc_mode_display_name(sc_damage_mode_t mode);

/* Canonical identifier used in settings.ini and CLI flags (e.g. "CrushedCorner"). */
const char *sc_mode_key_name(sc_damage_mode_t mode);

/* Case-insensitive parse of mode name or 0..5 index. Returns true on match. */
bool sc_mode_parse(const char *str, sc_damage_mode_t *out_mode);

/*
 * Renders pixel-exact premultiplied BGRA32 damage frame into out_buf.
 * out_buf must have capacity width * height * 4 bytes and will be zero-initialized.
 * Output byte order per pixel: [B, G, R, A] premultiplied (matches Windows
 * Format32bppPArgb, Cairo CAIRO_FORMAT_ARGB32 on little-endian, and CoreGraphics
 * kCGBitmapByteOrder32Little | kCGImageAlphaPremultipliedFirst).
 */
void sc_render_panel_damage(
    uint8_t *out_buf,
    int width,
    int height,
    sc_damage_mode_t mode,
    int flicker_variant,
    int flicker_seed
);

/*
 * Renders a 1920x1080 composite preview (synthetic desktop + damage overlay)
 * into out_bgra (must be 1920 * 1080 * 4 bytes, premultiplied BGRA32).
 */
void sc_render_preview_composite(
    uint8_t *out_bgra,
    int width,
    int height,
    sc_damage_mode_t mode
);

/*
 * Writes a premultiplied BGRA32 buffer as a standard straight-alpha RGBA PNG.
 * Returns 0 on success, non-zero on error.
 */
int sc_write_bgra_png(const char *path, const uint8_t *bgra, int width, int height);

#ifdef __cplusplus
}
#endif

#endif /* SCREENCRAG_DAMAGE_RENDERER_H */
