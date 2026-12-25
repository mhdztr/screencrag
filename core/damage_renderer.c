#include "damage_renderer.h"

#include <ctype.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

/* ============================================================================
 * Exact .NET Framework 4.x System.Random (Knuth subtractive generator)
 * Guarantees bit-for-bit identical procedural damage across Win/Linux/macOS.
 * ============================================================================ */

#define DOTNET_MBIG  2147483647
#define DOTNET_MSEED 161803398

typedef struct {
    int32_t inext;
    int32_t inextp;
    int32_t seed_array[56];
} dotnet_rng_t;

static void rng_init(dotnet_rng_t *rng, int32_t seed) {
    memset(rng, 0, sizeof(*rng));
    int32_t subtraction = (seed == INT32_MIN) ? DOTNET_MBIG : (seed < 0 ? -seed : seed);
    int32_t mj = DOTNET_MSEED - subtraction;
    rng->seed_array[55] = mj;
    int32_t mk = 1;

    for (int i = 1; i < 55; i++) {
        int ii = (21 * i) % 55;
        rng->seed_array[ii] = mk;
        mk = mj - mk;
        if (mk < 0) mk += DOTNET_MBIG;
        mj = rng->seed_array[ii];
    }
    for (int k = 1; k < 5; k++) {
        for (int i = 1; i < 56; i++) {
            rng->seed_array[i] -= rng->seed_array[1 + (i + 30) % 55];
            if (rng->seed_array[i] < 0) rng->seed_array[i] += DOTNET_MBIG;
        }
    }
    rng->inext = 0;
    rng->inextp = 21;
}

static int32_t rng_internal_sample(dotnet_rng_t *rng) {
    int32_t loc_inext = rng->inext;
    int32_t loc_inextp = rng->inextp;

    if (++loc_inext >= 56) loc_inext = 1;
    if (++loc_inextp >= 56) loc_inextp = 1;

    int32_t ret = rng->seed_array[loc_inext] - rng->seed_array[loc_inextp];
    if (ret == DOTNET_MBIG) ret--;
    if (ret < 0) ret += DOTNET_MBIG;

    rng->seed_array[loc_inext] = ret;
    rng->inext = loc_inext;
    rng->inextp = loc_inextp;
    return ret;
}

static double rng_next_double(dotnet_rng_t *rng) {
    return (double)rng_internal_sample(rng) * (1.0 / (double)DOTNET_MBIG);
}

static int32_t rng_next_range(dotnet_rng_t *rng, int32_t min_val, int32_t max_val) {
    int64_t range = (int64_t)max_val - (int64_t)min_val;
    if (range <= 0) return min_val;
    return (int32_t)((int64_t)(rng_next_double(rng) * (double)range) + (int64_t)min_val);
}

/* ============================================================================
 * Mode Metadata & Parsing
 * ============================================================================ */

const char *sc_mode_display_name(sc_damage_mode_t mode) {
    switch (mode) {
        case SC_MODE_SUBTLE:         return "Subtle \xe2\x80\x94 Edge Fault";
        case SC_MODE_NATURAL:        return "Natural \xe2\x80\x94 Half-Dead LCD";
        case SC_MODE_PURPLE:         return "Purple \xe2\x80\x94 OLED / T-CON Bleed";
        case SC_MODE_SEVERE:         return "Severe \xe2\x80\x94 Opaque Half-Blackout";
        case SC_MODE_CRUSHED_CORNER: return "Crushed Corner \xe2\x80\x94 Ink Bleed";
        case SC_MODE_WRECKED:        return "Wrecked \xe2\x80\x94 Opaque Half + Bottom Strip";
        default:                     return "Natural \xe2\x80\x94 Half-Dead LCD";
    }
}

const char *sc_mode_key_name(sc_damage_mode_t mode) {
    switch (mode) {
        case SC_MODE_SUBTLE:         return "Subtle";
        case SC_MODE_NATURAL:        return "Natural";
        case SC_MODE_PURPLE:         return "Purple";
        case SC_MODE_SEVERE:         return "Severe";
        case SC_MODE_CRUSHED_CORNER: return "CrushedCorner";
        case SC_MODE_WRECKED:        return "Wrecked";
        default:                     return "Natural";
    }
}

static bool streq_ci(const char *a, const char *b) {
    while (*a && *b) {
        if (tolower((unsigned char)*a) != tolower((unsigned char)*b)) return false;
        a++;
        b++;
    }
    return *a == '\0' && *b == '\0';
}

bool sc_mode_parse(const char *str, sc_damage_mode_t *out_mode) {
    if (!str || !*str || !out_mode) return false;
    if (streq_ci(str, "Subtle") || streq_ci(str, "0")) {
        *out_mode = SC_MODE_SUBTLE; return true;
    }
    if (streq_ci(str, "Natural") || streq_ci(str, "1")) {
        *out_mode = SC_MODE_NATURAL; return true;
    }
    if (streq_ci(str, "Purple") || streq_ci(str, "2")) {
        *out_mode = SC_MODE_PURPLE; return true;
    }
    if (streq_ci(str, "Severe") || streq_ci(str, "3")) {
        *out_mode = SC_MODE_SEVERE; return true;
    }
    if (streq_ci(str, "CrushedCorner") || streq_ci(str, "crushed-corner") ||
        streq_ci(str, "crushed_corner") || streq_ci(str, "crushed") || streq_ci(str, "4")) {
        *out_mode = SC_MODE_CRUSHED_CORNER; return true;
    }
    if (streq_ci(str, "Wrecked") || streq_ci(str, "5")) {
        *out_mode = SC_MODE_WRECKED; return true;
    }
    return false;
}

/* ============================================================================
 * Core Math & Compositing Primitives
 * ============================================================================ */

typedef struct {
    int x;
    int y_start; /* 0 = top */
    int y_end;   /* -1 = height */
    uint8_t r, g, b, a;
    float top_fade;
    float bottom_fade;
    bool shimmer;
} vline_t;

typedef struct {
    int y;
    int x_start;
    int x_end; /* -1 = width */
    uint8_t r, g, b, a;
    float left_fade;
    float right_fade;
    bool shimmer;
} hline_t;

typedef struct {
    int split_x;
    int transition_margin_w;
    double base_alpha;
    double min_alpha;
    double max_alpha;
    double bottom_extra_alpha;
    double scanline_strength;
    double base_r, base_g, base_b;
    double var_r, var_g, var_b;
    double seam_tint_r, seam_tint_g, seam_tint_b;
    double second_cof_step_a;
    double mura_amp;
    bool opaque_backlight;
} panel_zone_style_t;

static inline int sc_min_i(int a, int b) { return a < b ? a : b; }
static inline int sc_max_i(int a, int b) { return a > b ? a : b; }
static inline double sc_min_d(double a, double b) { return a < b ? a : b; }
static inline double sc_max_d(double a, double b) { return a > b ? a : b; }

static inline uint8_t clamp_byte(double v) {
    if (v < 0.0) return 0;
    if (v > 255.0) return 255;
    return (uint8_t)v;
}

static inline int32_t ashr32(int32_t v, int shift) {
    uint32_t u = (uint32_t)v;
    if (v >= 0) return (int32_t)(u >> shift);
    return (int32_t)(~(~u >> shift));
}

static float hash2d(int32_t x, int32_t y, int32_t seed) {
    uint32_t u = (uint32_t)x * 374761393u + (uint32_t)y * 668265263u + (uint32_t)seed * 1442695041u;
    int32_t n = (int32_t)u;
    u = (uint32_t)(n ^ ashr32(n, 13)) * 1274126177u;
    n = (int32_t)u;
    n = n ^ ashr32(n, 16);
    return (float)(n & 0x7FFFFFFF) / (float)0x7FFFFFFF;
}

static float smooth_noise(float x, float y, int32_t seed) {
    int32_t ix = (int32_t)floor((double)x);
    int32_t iy = (int32_t)floor((double)y);
    float fx = x - (float)ix;
    float fy = y - (float)iy;
    float ux = fx * fx * (3.0f - 2.0f * fx);
    float uy = fy * fy * (3.0f - 2.0f * fy);

    float a = hash2d(ix, iy, seed);
    float b = hash2d(ix + 1, iy, seed);
    float c = hash2d(ix, iy + 1, seed);
    float d = hash2d(ix + 1, iy + 1, seed);

    return a + (b - a) * ux + (c - a) * uy + (a - b - c + d) * ux * uy;
}

static float fbm(float x, float y, int32_t seed) {
    float val = 0.0f;
    float amp = 0.55f;
    float freq = 1.0f;
    for (int i = 0; i < 4; i++) {
        val += amp * smooth_noise(x * freq, y * freq, seed + i * 31);
        freq *= 2.05f;
        amp *= 0.5f;
    }
    return val;
}

static inline void src_over_pixel(uint8_t *buf, size_t idx, double r, double g, double b, double src_a) {
    if (src_a <= 0.002) return;
    if (src_a > 1.0) src_a = 1.0;

    double dst_b = (double)buf[idx + 0];
    double dst_g = (double)buf[idx + 1];
    double dst_r = (double)buf[idx + 2];
    double dst_a = (double)buf[idx + 3] / 255.0;

    double inv_src_a = 1.0 - src_a;
    double out_a = src_a + dst_a * inv_src_a;
    buf[idx + 0] = clamp_byte(b * src_a + dst_b * inv_src_a);
    buf[idx + 1] = clamp_byte(g * src_a + dst_g * inv_src_a);
    buf[idx + 2] = clamp_byte(r * src_a + dst_r * inv_src_a);
    buf[idx + 3] = clamp_byte(out_a * 255.0);
}

/* ============================================================================
 * Damage Layer Builders (1:1 parity with Program.cs)
 * ============================================================================ */

static void render_dead_panel_base(
    uint8_t *buf,
    int width,
    int height,
    const panel_zone_style_t *st,
    dotnet_rng_t *rng,
    dotnet_rng_t *f_rng,
    int flicker_variant,
    bool purple_flicker
) {
    size_t stride = (size_t)width * 4;
    int split_x = st->split_x;
    int second_cof_x = split_x + (int)((width - split_x) * 0.48);

    double *col_alpha_offset = (double *)calloc((size_t)width, sizeof(double));
    double *col_tint_r = (double *)calloc((size_t)width, sizeof(double));
    double *col_tint_g = (double *)calloc((size_t)width, sizeof(double));
    double *col_tint_b = (double *)calloc((size_t)width, sizeof(double));
    int *row_delta_a = (int *)calloc((size_t)height, sizeof(int));
    int *row_delta_lum = (int *)calloc((size_t)height, sizeof(int));

    if (!col_alpha_offset || !col_tint_r || !col_tint_g || !col_tint_b || !row_delta_a || !row_delta_lum) {
        free(col_alpha_offset);
        free(col_tint_r);
        free(col_tint_g);
        free(col_tint_b);
        free(row_delta_a);
        free(row_delta_lum);
        return;
    }

    int cur_x = split_x;
    while (cur_x < width) {
        int dist_from_split = cur_x - split_x;
        int dist_from_second = abs(cur_x - second_cof_x);
        bool near_seam = (dist_from_split < 40 || dist_from_second < 14);
        int band_w = near_seam ? rng_next_range(rng, 1, 5) : rng_next_range(rng, 6, 42);

        double a_off = near_seam
            ? (rng_next_double(rng) - 0.35) * (st->opaque_backlight ? 12.0 : 36.0)
            : (rng_next_double(rng) - 0.5) * (st->opaque_backlight ? 5.0 : 14.0);

        if (near_seam && rng_next_double(rng) < 0.24) {
            a_off += (st->opaque_backlight ? 8.0 : 26.0);
        } else if (!near_seam && rng_next_double(rng) < 0.06) {
            a_off += (st->opaque_backlight ? 4.0 : 16.0);
        }

        double r_base = st->base_r + rng_next_double(rng) * st->var_r;
        double g_base = st->base_g + rng_next_double(rng) * st->var_g;
        double b_base = st->base_b + rng_next_double(rng) * st->var_b;
        if (near_seam && rng_next_double(rng) < 0.22) {
            r_base += st->seam_tint_r;
            g_base += st->seam_tint_g;
            b_base += st->seam_tint_b;
        }

        int end_x = sc_min_i(width, cur_x + band_w);
        for (int x = cur_x; x < end_x; x++) {
            double slow_drift = ((double)smooth_noise((float)x * 0.012f, 3.1f, 77) - 0.5) * (st->opaque_backlight ? 6.0 : 18.0);
            double micro = ((double)hash2d(x, 11, 77) - 0.5) * (st->opaque_backlight ? 2.5 : 4.5);
            col_alpha_offset[x] = a_off + slow_drift + micro;
            col_tint_r[x] = r_base;
            col_tint_g[x] = g_base;
            col_tint_b[x] = b_base;
        }
        cur_x += band_w;
    }

    for (int x = second_cof_x; x < width; x++) {
        col_alpha_offset[x] += st->second_cof_step_a;
        if (st->opaque_backlight) {
            col_tint_r[x] += 1.8;
            col_tint_g[x] += 2.0;
            col_tint_b[x] += 1.8;
        }
    }

    int num_h_faults = st->opaque_backlight ? 5 : 8;
    for (int i = 0; i < num_h_faults; i++) {
        int hy = rng_next_range(rng, 0, height);
        int hh = rng_next_range(rng, 1, 3);
        int da = rng_next_range(rng, -6, 12);
        int dl = rng_next_range(rng, -3, 8);
        int end_y = sc_min_i(height, hy + hh);
        for (int y = hy; y < end_y; y++) {
            row_delta_a[y] += da;
            row_delta_lum[y] += dl;
        }
    }

    int glitch_band_y = -1;
    int glitch_band_h = 0;
    double global_flicker_delta_a = 0.0;
    double global_flicker_boost = 0.0;
    if (flicker_variant == 1) {
        glitch_band_y = rng_next_range(f_rng, (int)(height * 0.08), (int)(height * 0.85));
        glitch_band_h = rng_next_range(f_rng, 16, 90);
    } else if (flicker_variant == 2) {
        global_flicker_delta_a = rng_next_double(f_rng) < 0.5 ? -18.0 : 14.0;
        global_flicker_boost = rng_next_double(f_rng) < 0.5 ? 9.0 : -5.0;
    } else if (flicker_variant == 3) {
        glitch_band_y = rng_next_range(f_rng, (int)(height * 0.14), (int)(height * 0.78));
        glitch_band_h = rng_next_range(f_rng, 12, 42);
    }

    double inv_h = 1.0 / (double)sc_max_i(1, height - 1);
    double inv_damaged_w = 1.0 / (double)sc_max_i(1, width - split_x);
    int margin_start = sc_max_i(0, split_x - st->transition_margin_w);

    for (int y = 0; y < height; y++) {
        double y_norm = (double)y * inv_h;
        double bottom_curve = pow(y_norm, 2.0) * st->bottom_extra_alpha;
        bool odd_row = (y & 1) == 1;
        double scan_a = odd_row ? st->scanline_strength : -st->scanline_strength * 0.45;
        double scan_lum = odd_row ? -2.8 : 4.2;

        bool in_glitch_band = (glitch_band_y >= 0 && y >= glitch_band_y && y < glitch_band_y + glitch_band_h);
        double glitch_band_scan = in_glitch_band ? ((y % 2 == 0) ? 20.0 : -20.0) : 0.0;
        double glitch_band_lum = in_glitch_band ? ((y % 3 == 0) ? 22.0 : -5.0) : 0.0;

        size_t row_offset = (size_t)y * stride;

        if (st->transition_margin_w > 0) {
            for (int x = margin_start; x < split_x; x++) {
                double t = (double)(x - margin_start) / (double)st->transition_margin_w;
                double jagged = ((double)smooth_noise((float)x * 0.08f, (float)y * 0.025f, 211) - 0.5) * 0.25;
                double mt = sc_max_d(0.0, sc_min_d(1.0, t * t + jagged * t));
                double ma = mt * 175.0 + (odd_row ? mt * 18.0 : 0.0);
                if (ma > 2.0) {
                    double af = sc_min_d(230.0, ma) / 255.0;
                    size_t idx = row_offset + (size_t)x * 4;
                    buf[idx + 0] = clamp_byte((st->base_b + 2.0) * af);
                    buf[idx + 1] = clamp_byte((st->base_g + 4.0) * af);
                    buf[idx + 2] = clamp_byte((st->base_r + 2.0) * af);
                    buf[idx + 3] = clamp_byte(af * 255.0);
                }
            }
        }

        for (int x = split_x; x < width; x++) {
            double x_norm = (double)(x - split_x) * inv_damaged_w;
            double mura = ((double)smooth_noise((float)x * 0.0032f, (float)y * 0.0032f, 101) - 0.5) * st->mura_amp;
            double seam_dark = (x_norm < 0.035) ? (1.0 - x_norm / 0.035) * 26.0 : 0.0;
            double corner_bias = x_norm * y_norm * 14.0;
            double grain = ((double)hash2d(x, y, 503) - 0.5) * (st->opaque_backlight ? 4.2 : 6.5);

            double a = st->base_alpha
                + bottom_curve
                + col_alpha_offset[x]
                + mura
                + seam_dark
                + corner_bias
                + scan_a
                + (double)row_delta_a[y]
                + grain
                + (st->opaque_backlight ? global_flicker_delta_a * 0.15 : global_flicker_delta_a)
                + (st->opaque_backlight ? glitch_band_scan * 0.25 : glitch_band_scan);

            if (a < st->min_alpha) a = st->min_alpha;
            if (a > st->max_alpha) a = st->max_alpha;

            double backlight_glow = 0.0;
            if (st->opaque_backlight) {
                double edge_r = pow(sc_max_d(0.0, x_norm - 0.55) / 0.45, 2.0) * 6.5;
                double edge_b = pow(sc_max_d(0.0, y_norm - 0.65) / 0.35, 2.0) * 5.0;
                double cloud = ((double)smooth_noise((float)x * 0.0025f, (float)y * 0.0025f, 419) - 0.45) * 9.0;
                backlight_glow = edge_r + edge_b + cloud;
            }

            double r = col_tint_r[x] + backlight_glow + scan_lum + row_delta_lum[y] * 0.4 + grain * 0.3
                + (purple_flicker ? (global_flicker_boost + glitch_band_lum * 1.1) : glitch_band_lum * 0.5);
            double g = col_tint_g[x] + backlight_glow + scan_lum + row_delta_lum[y] * 0.55 + grain * 0.35
                + (purple_flicker ? glitch_band_lum * 0.25 : (global_flicker_boost + glitch_band_lum));
            double b = col_tint_b[x] + backlight_glow + scan_lum + row_delta_lum[y] * 0.4 + grain * 0.3
                + (purple_flicker ? (global_flicker_boost * 1.2 + glitch_band_lum * 1.2) : glitch_band_lum * 0.45);

            uint8_t ba = clamp_byte(a);
            double af = (double)ba / 255.0;
            size_t idx = row_offset + (size_t)x * 4;
            buf[idx + 0] = clamp_byte(b * af);
            buf[idx + 1] = clamp_byte(g * af);
            buf[idx + 2] = clamp_byte(r * af);
            buf[idx + 3] = ba;
        }
    }

    free(col_alpha_offset);
    free(col_tint_r);
    free(col_tint_g);
    free(col_tint_b);
    free(row_delta_a);
    free(row_delta_lum);
}

static void draw_vertical_lines(
    uint8_t *buf, int width, int height,
    const vline_t *lines, int count,
    int flicker_variant, int flicker_seed
) {
    size_t stride = (size_t)width * 4;
    for (int i = 0; i < count; i++) {
        const vline_t *ln = &lines[i];
        if (ln->x < 0 || ln->x >= width) continue;
        int y0 = sc_max_i(0, ln->y_start);
        int y1 = (ln->y_end < 0) ? height : sc_min_i(height, ln->y_end);
        double span = sc_max_d(1.0, (double)(y1 - y0));

        for (int y = y0; y < y1; y++) {
            float t = (float)((double)(y - y0) / span);
            float fade = ln->top_fade + (ln->bottom_fade - ln->top_fade) * t;
            float mod = 0.91f + 0.09f * smooth_noise((float)ln->x * 0.3f, (float)y * 0.035f, 907);
            if (ln->shimmer && flicker_variant != 0) {
                mod *= (0.84f + 0.16f * hash2d(ln->x, y / 6, flicker_seed + 19));
            }
            double src_a = sc_min_d(1.0, ((double)ln->a / 255.0) * (double)fade * (double)mod);
            src_over_pixel(buf, (size_t)y * stride + (size_t)ln->x * 4, ln->r, ln->g, ln->b, src_a);
        }
    }
}

static void draw_horizontal_lines(
    uint8_t *buf, int width, int height,
    const hline_t *lines, int count,
    int flicker_variant, int flicker_seed
) {
    size_t stride = (size_t)width * 4;
    for (int i = 0; i < count; i++) {
        const hline_t *ln = &lines[i];
        if (ln->y < 0 || ln->y >= height) continue;
        int x0 = sc_max_i(0, ln->x_start);
        int x1 = (ln->x_end < 0) ? width : sc_min_i(width, ln->x_end);
        double span = sc_max_d(1.0, (double)(x1 - x0));
        size_t row_off = (size_t)ln->y * stride;

        for (int x = x0; x < x1; x++) {
            float t = (float)((double)(x - x0) / span);
            float fade = ln->left_fade + (ln->right_fade - ln->left_fade) * t;
            float mod = 0.90f + 0.10f * smooth_noise((float)x * 0.03f, (float)ln->y * 0.3f, 823);
            if (ln->shimmer && flicker_variant != 0) {
                mod *= (0.82f + 0.18f * hash2d(x / 8, ln->y, flicker_seed + 41));
            }
            double src_a = sc_min_d(1.0, ((double)ln->a / 255.0) * (double)fade * (double)mod);
            src_over_pixel(buf, row_off + (size_t)x * 4, ln->r, ln->g, ln->b, src_a);
        }
    }
}

static void render_organic_ink_bleed(
    uint8_t *buf, int width, int height,
    double cx, double cy, double rx, double ry,
    double core_r, double core_g, double core_b,
    double halo_r, double halo_g, double halo_b,
    double halo_max_alpha, double core_radius, double max_radius,
    int noise_seed, float noise_scale, double lean_right_factor
) {
    size_t stride = (size_t)width * 4;
    int min_x = sc_max_i(0, (int)(cx - rx * (max_radius + 0.85)));
    int max_x = sc_min_i(width - 1, (int)(cx + rx * (max_radius + 1.05)));
    int min_y = sc_max_i(0, (int)(cy - ry * (max_radius + 0.95)));
    int max_y = sc_min_i(height - 1, (int)(cy + ry * (max_radius + 0.95)));

    for (int y = min_y; y <= max_y; y++) {
        size_t row_off = (size_t)y * stride;
        for (int x = min_x; x <= max_x; x++) {
            double dx = ((double)x - cx) / rx;
            double dy = ((double)y - cy) / ry;
            if (dx > 0.0) dx *= lean_right_factor;
            double dist = sqrt(dx * dx + dy * dy);

            float n1 = fbm((float)x * noise_scale, (float)y * noise_scale, noise_seed);
            float n2 = smooth_noise((float)x * (noise_scale * 3.4f), (float)y * (noise_scale * 3.4f), noise_seed + 286);
            double organic_dist = dist + ((double)n1 - 0.5) * 0.78 + ((double)n2 - 0.5) * 0.16;

            if (organic_dist < max_radius) {
                double core_strength = 0.0;
                if (organic_dist < core_radius) {
                    core_strength = sc_min_d(1.0, (core_radius - organic_dist) / 0.18);
                }
                double halo_strength = sc_max_d(0.0, 1.0 - (organic_dist / max_radius));
                halo_strength = halo_strength * halo_strength * halo_max_alpha;

                double src_a = sc_min_d(0.995, core_strength * 0.995 + halo_strength * (1.0 - core_strength));
                if (src_a > 0.005) {
                    double cr = core_r * core_strength + halo_r * (1.0 - core_strength);
                    double cg = core_g * core_strength + halo_g * (1.0 - core_strength);
                    double cb = core_b * core_strength + halo_b * (1.0 - core_strength);
                    src_over_pixel(buf, row_off + (size_t)x * 4, cr, cg, cb, src_a);
                }
            }
        }
    }
}

static void render_bezel_shadow(uint8_t *buf, int width, int height, int start_x, int bezel_h, double max_a) {
    size_t stride = (size_t)width * 4;
    int bh = sc_min_i(bezel_h, height);
    int sx = sc_max_i(0, start_x);
    for (int y = height - bh; y < height; y++) {
        double t = (double)(y - (height - bh)) / (double)bh;
        double edge_a = t * t * max_a;
        size_t row_off = (size_t)y * stride;
        for (int x = sx; x < width; x++) {
            src_over_pixel(buf, row_off + (size_t)x * 4, 5.0, 7.0, 5.0, edge_a);
        }
    }
}

/* 1 & 2: Subtle + Natural */
static void build_subtle_or_natural(
    uint8_t *buf, int width, int height,
    sc_damage_mode_t mode, dotnet_rng_t *rng, dotnet_rng_t *f_rng,
    int flicker_variant, int flicker_seed
) {
    bool subtle = (mode == SC_MODE_SUBTLE);
    int split_x = (int)rint((double)width * (subtle ? 0.725 : 0.588));
    int second_cof_x = split_x + (int)((width - split_x) * 0.48);

    panel_zone_style_t st = {
        .split_x = split_x,
        .transition_margin_w = 0,
        .base_alpha = subtle ? 112.0 : 186.0,
        .min_alpha = subtle ? 70.0 : 138.0,
        .max_alpha = subtle ? 185.0 : 234.0,
        .bottom_extra_alpha = subtle ? 36.0 : 44.0,
        .scanline_strength = subtle ? 10.0 : 12.0,
        .base_r = 8, .base_g = 10, .base_b = 10,
        .var_r = 5, .var_g = 6, .var_b = 5,
        .seam_tint_r = 0, .seam_tint_g = 10, .seam_tint_b = 0,
        .second_cof_step_a = subtle ? 10.0 : 14.0,
        .mura_amp = 26.0,
        .opaque_backlight = false
    };

    render_dead_panel_base(buf, width, height, &st, rng, f_rng, flicker_variant, false);

    vline_t lines[32];
    int n = 0;
    lines[n++] = (vline_t){ split_x - 2,  0, -1, 32,  240, 68,  24,  0.85f, 1.0f,  false };
    lines[n++] = (vline_t){ split_x - 1,  0, -1, 6,   10,  8,   215, 0.94f, 1.0f,  false };
    lines[n++] = (vline_t){ split_x,      0, -1, 32,  255, 58,  254, 0.96f, 1.0f,  true  };
    lines[n++] = (vline_t){ split_x + 1,  0, -1, 16,  225, 38,  218, 0.92f, 1.0f,  true  };
    lines[n++] = (vline_t){ split_x + 2,  0, -1, 5,   9,   7,   242, 1.0f,  1.0f,  false };
    lines[n++] = (vline_t){ split_x + 4,  0, -1, 42,  220, 135, 148, 0.78f, 1.0f,  false };
    lines[n++] = (vline_t){ split_x + 7,  0, -1, 24,  250, 52,  200, 0.88f, 1.0f,  true  };
    lines[n++] = (vline_t){ split_x + 8,  0, -1, 10,  72,  18,  145, 0.85f, 1.0f,  false };
    lines[n++] = (vline_t){ split_x + 13, 0, -1, 6,   8,   7,   235, 1.0f,  1.0f,  false };
    lines[n++] = (vline_t){ split_x + 21, 0, -1, 215, 95,  205, 128, 0.72f, 0.98f, false };
    lines[n++] = (vline_t){ split_x + 34, 0, -1, 28,  235, 64,  138, 0.65f, 1.0f,  false };

    if (second_cof_x + 5 < width) {
        lines[n++] = (vline_t){ second_cof_x,     0, -1, 26,  242, 58,  (uint8_t)(subtle ? 115 : 185), 0.78f, 1.0f,  true  };
        lines[n++] = (vline_t){ second_cof_x + 1, 0, -1, 6,   9,   8,   225,                           1.0f,  1.0f,  false };
        lines[n++] = (vline_t){ second_cof_x + 4, 0, -1, 150, 240, 180, 88,                            0.58f, 0.92f, false };
    }

    int extra_static = subtle ? 2 : 3;
    for (int i = 0; i < extra_static; i++) {
        int lx = split_x + rng_next_range(rng, 65, sc_max_i(80, width - split_x - 20));
        bool is_g = rng_next_double(rng) < 0.65;
        uint8_t a = (uint8_t)rng_next_range(rng, 65, 118);
        float tf = 0.58f + (float)rng_next_double(rng) * 0.35f;
        float bf = 0.88f + (float)rng_next_double(rng) * 0.12f;
        lines[n++] = (vline_t){
            lx, 0, -1,
            is_g ? (uint8_t)28 : (uint8_t)190,
            is_g ? (uint8_t)230 : (uint8_t)205,
            is_g ? (uint8_t)65 : (uint8_t)210,
            a, tf, bf, false
        };
    }

    if (flicker_variant == 3) {
        int x1 = split_x + rng_next_range(f_rng, 18, sc_max_i(40, (width - split_x) / 2));
        int x2 = split_x + rng_next_range(f_rng, 4, 28);
        lines[n++] = (vline_t){ x1, 0, -1, 40,  255, 75,  195, 0.85f, 1.0f, false };
        lines[n++] = (vline_t){ x2, 0, -1, 210, 255, 225, 145, 0.8f,  1.0f, false };
    }

    draw_vertical_lines(buf, width, height, lines, n, flicker_variant, flicker_seed);

    double bs = subtle ? 0.75 : 1.05;
    render_organic_ink_bleed(buf, width, height, (double)split_x + 18.0 * bs, (double)height - 1.0,
        72.0 * bs, 68.0 * bs, 3, 3, 6, 18, 26, 22, 0.62, 0.74, 1.32, 331, 0.032f, 0.78);
    render_bezel_shadow(buf, width, height, split_x, 18, 0.45);
}

/* 3: Purple — OLED / T-CON Green-Channel Failure & Violet Bleed */
static void build_purple_mode(
    uint8_t *buf, int width, int height,
    dotnet_rng_t *rng, dotnet_rng_t *f_rng,
    int flicker_variant, int flicker_seed
) {
    int split_x = (int)rint((double)width * 0.56);
    int second_cof_x = split_x + (int)((width - split_x) * 0.48);

    panel_zone_style_t st = {
        .split_x = split_x,
        .transition_margin_w = 4,
        .base_alpha = 186.0,
        .min_alpha = 132.0,
        .max_alpha = 242.0,
        .bottom_extra_alpha = 52.0,
        .scanline_strength = 13.0,
        .base_r = 26, .base_g = 6, .base_b = 42,
        .var_r = 14, .var_g = 5, .var_b = 22,
        .seam_tint_r = 26, .seam_tint_g = 0, .seam_tint_b = 34,
        .second_cof_step_a = 16.0,
        .mura_amp = 34.0,
        .opaque_backlight = false
    };

    render_dead_panel_base(buf, width, height, &st, rng, f_rng, flicker_variant, true);

    render_organic_ink_bleed(buf, width, height, (double)split_x + 120.0, (double)height - 25.0,
        210.0, 190.0, 16, 4, 28, 86, 18, 128, 0.78, 0.62, 1.55, 521, 0.020f, 0.68);
    render_organic_ink_bleed(buf, width, height, (double)split_x + 42.0, (double)height - 4.0,
        105.0, 95.0, 5, 1, 10, 56, 10, 88, 0.82, 0.72, 1.38, 743, 0.028f, 0.75);
    render_organic_ink_bleed(buf, width, height, (double)width - 10.0, (double)height * 0.28,
        130.0, 170.0, 22, 5, 38, 78, 16, 118, 0.58, 0.48, 1.45, 919, 0.022f, 1.0);

    vline_t lines[32];
    int n = 0;
    lines[n++] = (vline_t){ split_x - 2,  0, -1, 215, 35,  245, 34,  0.85f, 1.0f,  false };
    lines[n++] = (vline_t){ split_x - 1,  0, -1, 10,  4,   14,  225, 0.94f, 1.0f,  false };
    lines[n++] = (vline_t){ split_x,      0, -1, 250, 34,  235, 254, 0.96f, 1.0f,  true  };
    lines[n++] = (vline_t){ split_x + 1,  0, -1, 205, 20,  245, 222, 0.92f, 1.0f,  true  };
    lines[n++] = (vline_t){ split_x + 2,  0, -1, 8,   3,   12,  242, 1.0f,  1.0f,  false };
    lines[n++] = (vline_t){ split_x + 5,  0, -1, 255, 120, 240, 175, 0.82f, 1.0f,  true  };
    lines[n++] = (vline_t){ split_x + 9,  0, -1, 155, 30,  255, 195, 0.86f, 1.0f,  false };
    lines[n++] = (vline_t){ split_x + 14, 0, -1, 30,  245, 68,  198, 0.78f, 1.0f,  true  };
    lines[n++] = (vline_t){ split_x + 15, 0, -1, 6,   4,   9,   235, 1.0f,  1.0f,  false };
    lines[n++] = (vline_t){ split_x + 26, 0, -1, 240, 60,  215, 148, 0.70f, 1.0f,  false };
    lines[n++] = (vline_t){ split_x + 41, 0, -1, 195, 95,  255, 118, 0.62f, 0.96f, false };

    if (second_cof_x + 5 < width) {
        lines[n++] = (vline_t){ second_cof_x,     0, -1, 242, 42,  228, 200, 0.82f, 1.0f,  true  };
        lines[n++] = (vline_t){ second_cof_x + 1, 0, -1, 10,  4,   14,  230, 1.0f,  1.0f,  false };
        lines[n++] = (vline_t){ second_cof_x + 4, 0, -1, 245, 165, 255, 110, 0.58f, 0.94f, false };
    }

    for (int i = 0; i < 4; i++) {
        int lx = split_x + rng_next_range(rng, 60, sc_max_i(80, width - split_x - 20));
        bool is_pink = rng_next_double(rng) < 0.75;
        uint8_t a = (uint8_t)rng_next_range(rng, 70, 138);
        float tf = 0.55f + (float)rng_next_double(rng) * 0.35f;
        float bf = 0.90f + (float)rng_next_double(rng) * 0.10f;
        lines[n++] = (vline_t){
            lx, 0, -1,
            is_pink ? (uint8_t)230 : (uint8_t)165,
            is_pink ? (uint8_t)45 : (uint8_t)75,
            245, a, tf, bf, false
        };
    }

    if (flicker_variant == 3) {
        int x1 = split_x + rng_next_range(f_rng, 18, sc_max_i(40, (width - split_x) / 2));
        int x2 = split_x + rng_next_range(f_rng, 4, 30);
        lines[n++] = (vline_t){ x1, 0, -1, 255, 55,  245, 215, 0.85f, 1.0f, false };
        lines[n++] = (vline_t){ x2, 0, -1, 255, 190, 255, 165, 0.8f,  1.0f, false };
    }

    draw_vertical_lines(buf, width, height, lines, n, flicker_variant, flicker_seed);
    render_bezel_shadow(buf, width, height, split_x, 20, 0.50);
}

/* 4: Severe — Opaque Half-Blackout */
static void build_severe_opaque_mode(
    uint8_t *buf, int width, int height,
    dotnet_rng_t *rng, dotnet_rng_t *f_rng,
    int flicker_variant, int flicker_seed
) {
    int split_x = (int)rint((double)width * 0.505);
    int second_cof_x = split_x + (int)((width - split_x) * 0.36);
    int third_cof_x = split_x + (int)((width - split_x) * 0.71);

    panel_zone_style_t st = {
        .split_x = split_x,
        .transition_margin_w = 4,
        .base_alpha = 252.0,
        .min_alpha = 248.0,
        .max_alpha = 255.0,
        .bottom_extra_alpha = 6.0,
        .scanline_strength = 4.0,
        .base_r = 9, .base_g = 11, .base_b = 10,
        .var_r = 3, .var_g = 3.5, .var_b = 3,
        .seam_tint_r = 2, .seam_tint_g = 8, .seam_tint_b = 2,
        .second_cof_step_a = 3.0,
        .mura_amp = 8.0,
        .opaque_backlight = true
    };

    render_dead_panel_base(buf, width, height, &st, rng, f_rng, flicker_variant, false);

    vline_t lines[32];
    int n = 0;
    lines[n++] = (vline_t){ split_x - 11, 0, -1, 28,  215, 58,  78,  0.60f, 0.95f, false };
    lines[n++] = (vline_t){ split_x - 4,  0, -1, 10,  14,  12,  185, 0.85f, 1.0f,  false };
    lines[n++] = (vline_t){ split_x - 2,  0, -1, 42,  245, 72,  45,  0.88f, 1.0f,  false };
    lines[n++] = (vline_t){ split_x - 1,  0, -1, 5,   7,   6,   242, 0.96f, 1.0f,  false };

    lines[n++] = (vline_t){ split_x,      0, -1, 36,  255, 64,  255, 0.97f, 1.0f,  true  };
    lines[n++] = (vline_t){ split_x + 1,  0, -1, 20,  235, 45,  238, 0.94f, 1.0f,  true  };
    lines[n++] = (vline_t){ split_x + 2,  0, -1, 4,   6,   5,   255, 1.0f,  1.0f,  false };
    lines[n++] = (vline_t){ split_x + 4,  0, -1, 232, 248, 238, 210, 0.86f, 1.0f,  true  };
    lines[n++] = (vline_t){ split_x + 5,  0, -1, 5,   8,   6,   252, 1.0f,  1.0f,  false };
    lines[n++] = (vline_t){ split_x + 8,  0, -1, 32,  250, 60,  225, 0.90f, 1.0f,  true  };
    lines[n++] = (vline_t){ split_x + 11, 0, -1, 235, 68,  220, 178, 0.78f, 1.0f,  false };
    lines[n++] = (vline_t){ split_x + 18, 0, -1, 38,  225, 148, 132, 0.70f, 0.96f, false };
    lines[n++] = (vline_t){ split_x + 29, 0, -1, 28,  235, 58,  112, 0.62f, 0.96f, false };

    if (second_cof_x + 2 < width) {
        lines[n++] = (vline_t){ second_cof_x,     0, -1, 28, 220, 55, 152, 0.72f, 1.0f, true  };
        lines[n++] = (vline_t){ second_cof_x + 1, 0, -1, 4,  5,   5,  250, 1.0f,  1.0f, false };
    }
    if (third_cof_x + 2 < width) {
        lines[n++] = (vline_t){ third_cof_x,      0, -1, 52, 165, 80, 72,  0.55f, 0.90f, false };
    }

    if (flicker_variant == 3) {
        int x1 = split_x + rng_next_range(f_rng, 22, sc_max_i(45, (width - split_x) / 2));
        int x2 = split_x + rng_next_range(f_rng, 6, 24);
        lines[n++] = (vline_t){ x1, 0, -1, 36,  250, 70,  185, 0.85f, 1.0f, false };
        lines[n++] = (vline_t){ x2, 0, -1, 235, 255, 240, 175, 0.82f, 1.0f, false };
    }

    draw_vertical_lines(buf, width, height, lines, n, flicker_variant, flicker_seed);

    render_organic_ink_bleed(buf, width, height, (double)split_x + 16.0, (double)height - 1.0,
        96.0, 88.0, 2, 2, 4, 16, 22, 18, 0.72, 0.76, 1.38, 331, 0.028f, 0.76);
    render_bezel_shadow(buf, width, height, split_x - 18, 22, 0.55);
}

/* 5: Crushed Corner — Organic Black/Purple Liquid-Crystal Ink Pool + Crosshair Fault Lines */
static void build_crushed_corner_mode(
    uint8_t *buf, int width, int height,
    dotnet_rng_t *rng, dotnet_rng_t *f_rng,
    int flicker_variant, int flicker_seed
) {
    int split_x = (int)rint((double)width * 0.565);
    int impact_x = (int)rint((double)width * 0.755);
    int impact_y = (int)rint((double)height * 0.845);

    panel_zone_style_t st = {
        .split_x = split_x,
        .transition_margin_w = 3,
        .base_alpha = 188.0,
        .min_alpha = 140.0,
        .max_alpha = 242.0,
        .bottom_extra_alpha = 54.0,
        .scanline_strength = 13.0,
        .base_r = 12, .base_g = 9, .base_b = 16,
        .var_r = 6, .var_g = 5, .var_b = 8,
        .seam_tint_r = 12, .seam_tint_g = 8, .seam_tint_b = 16,
        .second_cof_step_a = 16.0,
        .mura_amp = 30.0,
        .opaque_backlight = false
    };

    render_dead_panel_base(buf, width, height, &st, rng, f_rng, flicker_variant, false);

    vline_t vlines[48];
    int vn = 0;
    vlines[vn++] = (vline_t){ split_x - 1, 0, -1, 7,   9,   10,  220, 0.92f, 1.0f, false };
    vlines[vn++] = (vline_t){ split_x,     0, -1, 32,  252, 60,  248, 0.95f, 1.0f, true  };
    vlines[vn++] = (vline_t){ split_x + 1, 0, -1, 16,  215, 40,  205, 0.90f, 1.0f, false };
    vlines[vn++] = (vline_t){ split_x + 5, 0, -1, 230, 58,  220, 145, 0.72f, 1.0f, false };

    static const int impact_offsets[] = {
        -88, -64, -52, -41, -39, -24, -15, -14, -6, -5, 0, 1, 2, 7, 13, 19, 28, 42, 58, 76
    };
    int num_impact = (int)(sizeof(impact_offsets) / sizeof(impact_offsets[0]));
    for (int i = 0; i < num_impact; i++) {
        int lx = impact_x + impact_offsets[i];
        int kind = i % 5;
        uint8_t r, g, b, a;
        if (kind == 0)      { r = 34;  g = 255; b = 62;  a = 242; }
        else if (kind == 1) { r = 242; g = 46;  b = 230; a = 218; }
        else if (kind == 2) { r = 235; g = 245; b = 242; a = 195; }
        else if (kind == 3) { r = 5;   g = 5;   b = 7;   a = 250; }
        else                { r = 70;  g = 235; b = 185; a = 158; }

        float tf = 0.76f + (float)(rng_next_double(rng) * 0.24);
        vlines[vn++] = (vline_t){
            lx, 0, impact_y + 30, r, g, b, a, tf, 1.0f,
            (kind == 0 || kind == 1 || kind == 2)
        };
    }

    if (flicker_variant == 3) {
        int x1 = impact_x + rng_next_range(f_rng, -95, 95);
        int x2 = impact_x + rng_next_range(f_rng, -50, 50);
        vlines[vn++] = (vline_t){ x1, 0, impact_y, 40,  255, 75,  220, 0.85f, 1.0f, false };
        vlines[vn++] = (vline_t){ x2, 0, impact_y, 255, 65,  245, 205, 0.85f, 1.0f, false };
    }

    draw_vertical_lines(buf, width, height, vlines, vn, flicker_variant, flicker_seed);

    hline_t hlines[24];
    int hn = 0;
    static const int row_offsets[] = { -68, -46, -34, -22, -14, -7, -6, 0, 1, 9, 18, 29, 44 };
    int num_rows = (int)(sizeof(row_offsets) / sizeof(row_offsets[0]));
    for (int i = 0; i < num_rows; i++) {
        int ly = impact_y + row_offsets[i];
        int kind = i % 4;
        uint8_t r, g, b, a;
        if (kind == 0)      { r = 34;  g = 250; b = 65;  a = 225; }
        else if (kind == 1) { r = 240; g = 58;  b = 225; a = 195; }
        else if (kind == 2) { r = 230; g = 240; b = 236; a = 175; }
        else                { r = 4;   g = 4;   b = 6;   a = 248; }

        int x_start = (i % 3 == 0) ? split_x : sc_max_i(split_x, impact_x - 140);
        hlines[hn++] = (hline_t){
            ly, x_start, -1, r, g, b, a,
            (x_start == split_x) ? 0.45f : 0.95f, 0.96f,
            (kind != 3)
        };
    }
    draw_horizontal_lines(buf, width, height, hlines, hn, flicker_variant, flicker_seed);

    render_organic_ink_bleed(buf, width, height, (double)impact_x + 18.0, (double)impact_y + 12.0,
        225.0, 175.0, 16, 6, 26, 66, 18, 92, 0.84, 0.68, 1.48, 607, 0.017f, 0.72);
    render_organic_ink_bleed(buf, width, height, (double)impact_x, (double)impact_y,
        168.0, 132.0, 3, 2, 5, 28, 12, 42, 0.92, 0.82, 1.28, 331, 0.022f, 0.78);
    render_organic_ink_bleed(buf, width, height, (double)impact_x + 120.0, (double)height - 10.0,
        155.0, 115.0, 3, 2, 5, 24, 34, 28, 0.85, 0.74, 1.32, 853, 0.025f, 0.70);

    render_bezel_shadow(buf, width, height, split_x, 20, 0.50);
}

/* 6: Wrecked — Opaque ~52% Dead Right Half + Failing Horizontal Bottom Gate-Driver Strip */
static void build_wrecked_mode(
    uint8_t *buf, int width, int height,
    dotnet_rng_t *rng, dotnet_rng_t *f_rng,
    int flicker_variant, int flicker_seed
) {
    int split_x = (int)rint((double)width * 0.48);
    int second_cof_x = split_x + (int)((width - split_x) * 0.38);
    int bottom_strip_h = sc_max_i(68, (int)rint((double)height * 0.076));
    int strip_top_y = height - bottom_strip_h;

    panel_zone_style_t st = {
        .split_x = split_x,
        .transition_margin_w = 4,
        .base_alpha = 252.0,
        .min_alpha = 246.0,
        .max_alpha = 255.0,
        .bottom_extra_alpha = 8.0,
        .scanline_strength = 5.0,
        .base_r = 9, .base_g = 10, .base_b = 11,
        .var_r = 3.5, .var_g = 3.5, .var_b = 4.0,
        .seam_tint_r = 10, .seam_tint_g = 8, .seam_tint_b = 12,
        .second_cof_step_a = 3.0,
        .mura_amp = 9.0,
        .opaque_backlight = true
    };

    render_dead_panel_base(buf, width, height, &st, rng, f_rng, flicker_variant, false);

    size_t stride = (size_t)width * 4;
    bool strip_jitter = (flicker_variant == 1 || flicker_variant == 3);
    for (int y = strip_top_y; y < height; y++) {
        double t = (double)(y - strip_top_y) / (double)bottom_strip_h;
        bool odd = (y & 1) == 1;
        double row_noise = ((double)hash2d(17, y, 401) - 0.5) * 32.0;
        double jitter_a = strip_jitter ? ((y % 3 == 0) ? 28.0 : -24.0) : 0.0;
        double jitter_lum = strip_jitter ? ((y % 2 == 0) ? 22.0 : -6.0) : 0.0;

        size_t row_off = (size_t)y * stride;
        for (int x = 0; x < split_x; x++) {
            double mura = ((double)smooth_noise((float)x * 0.006f, (float)y * 0.03f, 709) - 0.5) * 26.0;
            double a = 178.0 + t * 56.0 + (odd ? 22.0 : -14.0) + row_noise + mura + jitter_a;
            if (a < 115.0) a = 115.0;
            if (a > 246.0) a = 246.0;

            double r = 12.0 + (odd ? -2.0 : 5.0) + jitter_lum * 0.6;
            double g = 14.0 + (odd ? -2.0 : 6.0) + jitter_lum * 0.8;
            double b = 16.0 + (odd ? -2.0 : 5.0) + jitter_lum * 0.7;
            src_over_pixel(buf, row_off + (size_t)x * 4, r, g, b, a / 255.0);
        }
    }

    hline_t hlines[16];
    int hn = 0;
    hlines[hn++] = (hline_t){ strip_top_y - 1,  0, -1, 6,   8,   7,   235, 0.90f, 1.0f,  false };
    hlines[hn++] = (hline_t){ strip_top_y,      0, -1, 32,  252, 60,  248, 0.86f, 1.0f,  true  };
    hlines[hn++] = (hline_t){ strip_top_y + 1,  0, -1, 18,  218, 42,  200, 0.82f, 1.0f,  false };
    hlines[hn++] = (hline_t){ strip_top_y + 3,  0, -1, 242, 52,  228, 172, 0.72f, 1.0f,  true  };
    hlines[hn++] = (hline_t){ strip_top_y + 6,  0, -1, 5,   6,   6,   245, 0.95f, 1.0f,  false };
    hlines[hn++] = (hline_t){ strip_top_y + 12, 0, -1, 210, 248, 228, 118, 0.55f, 0.95f, false };
    hlines[hn++] = (hline_t){ strip_top_y + 26, 0, -1, 36,  235, 68,  135, 0.45f, 0.98f, true  };
    if (strip_jitter) {
        int hy = strip_top_y + rng_next_range(f_rng, 10, bottom_strip_h - 6);
        hlines[hn++] = (hline_t){ hy, 0, -1, 245, 95, 240, 195, 0.75f, 1.0f, false };
    }
    draw_horizontal_lines(buf, width, height, hlines, hn, flicker_variant, flicker_seed);

    vline_t vlines[24];
    int vn = 0;
    vlines[vn++] = (vline_t){ split_x - 14, 0, -1, 240, 58,  225, 92,  0.62f, 0.98f, false };
    vlines[vn++] = (vline_t){ split_x - 5,  0, -1, 28,  240, 58,  148, 0.78f, 1.0f,  false };
    vlines[vn++] = (vline_t){ split_x - 1,  0, -1, 4,   6,   5,   248, 0.96f, 1.0f,  false };

    vlines[vn++] = (vline_t){ split_x,      0, -1, 34,  255, 60,  255, 0.98f, 1.0f,  true  };
    vlines[vn++] = (vline_t){ split_x + 1,  0, -1, 18,  232, 44,  240, 0.94f, 1.0f,  true  };
    vlines[vn++] = (vline_t){ split_x + 2,  0, -1, 4,   5,   5,   255, 1.0f,  1.0f,  false };
    vlines[vn++] = (vline_t){ split_x + 4,  0, -1, 248, 44,  232, 235, 0.92f, 1.0f,  true  };
    vlines[vn++] = (vline_t){ split_x + 5,  0, -1, 205, 32,  238, 195, 0.88f, 1.0f,  false };
    vlines[vn++] = (vline_t){ split_x + 7,  0, -1, 236, 248, 240, 205, 0.85f, 1.0f,  true  };
    vlines[vn++] = (vline_t){ split_x + 11, 0, -1, 28,  248, 58,  212, 0.86f, 1.0f,  true  };
    vlines[vn++] = (vline_t){ split_x + 22, 0, -1, 195, 52,  242, 148, 0.72f, 1.0f,  false };
    vlines[vn++] = (vline_t){ split_x + 35, 0, -1, 36,  225, 135, 115, 0.65f, 0.96f, false };

    if (second_cof_x + 3 < width) {
        vlines[vn++] = (vline_t){ second_cof_x,     0, -1, 238, 48,  225, 175, 0.76f, 1.0f, true  };
        vlines[vn++] = (vline_t){ second_cof_x + 2, 0, -1, 28,  235, 60,  142, 0.70f, 1.0f, false };
    }

    if (flicker_variant == 3) {
        int x1 = split_x + rng_next_range(f_rng, 18, sc_max_i(45, (width - split_x) / 2));
        int x2 = split_x + rng_next_range(f_rng, 5, 26);
        vlines[vn++] = (vline_t){ x1, 0, -1, 38,  255, 70,  195, 0.85f, 1.0f, false };
        vlines[vn++] = (vline_t){ x2, 0, -1, 255, 60,  240, 185, 0.82f, 1.0f, false };
    }

    draw_vertical_lines(buf, width, height, vlines, vn, flicker_variant, flicker_seed);

    render_organic_ink_bleed(buf, width, height, (double)split_x + 28.0, (double)height - 4.0,
        145.0, 125.0, 3, 2, 5, 48, 12, 68, 0.86, 0.74, 1.42, 331, 0.024f, 0.72);
    render_bezel_shadow(buf, width, height, 0, 20, 0.52);
}

void sc_render_panel_damage(
    uint8_t *out_buf,
    int width,
    int height,
    sc_damage_mode_t mode,
    int flicker_variant,
    int flicker_seed
) {
    if (!out_buf || width <= 0 || height <= 0) return;
    memset(out_buf, 0, (size_t)width * (size_t)height * 4);

    dotnet_rng_t rng, f_rng;
    rng_init(&rng, 42079 + (int32_t)mode * 1337);
    rng_init(&f_rng, flicker_seed * 9973 + 17 + (int32_t)mode * 97);

    switch (mode) {
        case SC_MODE_SUBTLE:
        case SC_MODE_NATURAL:
            build_subtle_or_natural(out_buf, width, height, mode, &rng, &f_rng, flicker_variant, flicker_seed);
            break;
        case SC_MODE_PURPLE:
            build_purple_mode(out_buf, width, height, &rng, &f_rng, flicker_variant, flicker_seed);
            break;
        case SC_MODE_SEVERE:
            build_severe_opaque_mode(out_buf, width, height, &rng, &f_rng, flicker_variant, flicker_seed);
            break;
        case SC_MODE_CRUSHED_CORNER:
            build_crushed_corner_mode(out_buf, width, height, &rng, &f_rng, flicker_variant, flicker_seed);
            break;
        case SC_MODE_WRECKED:
            build_wrecked_mode(out_buf, width, height, &rng, &f_rng, flicker_variant, flicker_seed);
            break;
        default:
            build_subtle_or_natural(out_buf, width, height, SC_MODE_NATURAL, &rng, &f_rng, flicker_variant, flicker_seed);
            break;
    }
}

/* ============================================================================
 * Preview Composite Generator (matches Program.cs ExportPreviewComposite)
 * ============================================================================ */

static void fill_rect_bgra(uint8_t *buf, int w, int h, int rx, int ry, int rw, int rh, uint8_t r, uint8_t g, uint8_t b, uint8_t a) {
    int x0 = sc_max_i(0, rx);
    int y0 = sc_max_i(0, ry);
    int x1 = sc_min_i(w, rx + rw);
    int y1 = sc_min_i(h, ry + rh);
    double sa = (double)a / 255.0;
    for (int y = y0; y < y1; y++) {
        size_t row = (size_t)y * (size_t)w * 4;
        for (int x = x0; x < x1; x++) {
            src_over_pixel(buf, row + (size_t)x * 4, r, g, b, sa);
        }
    }
}

void sc_render_preview_composite(uint8_t *out_bgra, int width, int height, sc_damage_mode_t mode) {
    if (!out_bgra || width <= 0 || height <= 0) return;

    /* 45-degree linear gradient background: RGB(24,48,86) -> RGB(14,24,44) */
    double denom = (double)(width + height);
    for (int y = 0; y < height; y++) {
        size_t row = (size_t)y * (size_t)width * 4;
        for (int x = 0; x < width; x++) {
            double t = (double)(x + y) / denom;
            uint8_t r = clamp_byte(24.0 + (14.0 - 24.0) * t);
            uint8_t g = clamp_byte(48.0 + (24.0 - 48.0) * t);
            uint8_t b = clamp_byte(86.0 + (44.0 - 86.0) * t);
            size_t idx = row + (size_t)x * 4;
            out_bgra[idx + 0] = b;
            out_bgra[idx + 1] = g;
            out_bgra[idx + 2] = r;
            out_bgra[idx + 3] = 255;
        }
    }

    /* Scale mockup layout proportionally if not 1920x1080 */
    double sx = (double)width / 1920.0;
    double sy = (double)height / 1080.0;

    fill_rect_bgra(out_bgra, width, height, (int)(180 * sx), (int)(90 * sy), (int)(1560 * sx), (int)(860 * sy), 242, 244, 248, 255);
    fill_rect_bgra(out_bgra, width, height, (int)(180 * sx), (int)(90 * sy), (int)(1560 * sx), (int)(44 * sy),  224, 228, 236, 255);
    fill_rect_bgra(out_bgra, width, height, (int)(230 * sx), (int)(175 * sy), (int)(1460 * sx), (int)(160 * sy), 46, 114, 210, 255);
    for (int i = 0; i < 3; i++) {
        fill_rect_bgra(out_bgra, width, height, (int)((230 + i * 500) * sx), (int)(370 * sy), (int)(460 * sx), (int)(260 * sy), 255, 255, 255, 255);
    }
    fill_rect_bgra(out_bgra, width, height, 0, height - (int)(48 * sy), width, (int)(48 * sy), 22, 26, 34, 235);

    /* Composite premultiplied damage layer over scene */
    size_t nbytes = (size_t)width * (size_t)height * 4;
    uint8_t *overlay = (uint8_t *)malloc(nbytes);
    if (!overlay) return;

    sc_render_panel_damage(overlay, width, height, mode, 0, 0);

    for (size_t i = 0; i < nbytes; i += 4) {
        uint8_t src_a = overlay[i + 3];
        if (src_a == 0) continue;
        int inv_a = 255 - src_a;
        int b = overlay[i + 0] + ((out_bgra[i + 0] * inv_a + 127) / 255);
        int g = overlay[i + 1] + ((out_bgra[i + 1] * inv_a + 127) / 255);
        int r = overlay[i + 2] + ((out_bgra[i + 2] * inv_a + 127) / 255);
        out_bgra[i + 0] = (uint8_t)(b > 255 ? 255 : b);
        out_bgra[i + 1] = (uint8_t)(g > 255 ? 255 : g);
        out_bgra[i + 2] = (uint8_t)(r > 255 ? 255 : r);
        out_bgra[i + 3] = 255;
    }

    free(overlay);
}
