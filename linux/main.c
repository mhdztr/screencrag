/*
 * ScreenCrag — Linux Native Port (Wayland wlr-layer-shell + X11)
 *
 * Targets ONLY the built-in internal laptop display (eDP / LVDS / DSI) by default,
 * renders pixel-exact procedural broken-LCD damage via core/damage_renderer.c,
 * provides click-through overlay, subtle hardware flicker, StatusNotifierItem tray,
 * X11 global hotkeys, Unix domain socket IPC, and XDG autostart.
 */

#define _GNU_SOURCE

#include "../core/damage_renderer.h"
#include "../core/settings.h"

#include <cairo.h>
#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <gtk/gtk.h>
#include <signal.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <time.h>
#include <unistd.h>

#ifdef HAVE_GTK_LAYER_SHELL
#include <gtk-layer-shell.h>
#endif

#ifdef HAVE_WAYLAND
#include <gdk/gdkwayland.h>
#include <wayland-client.h>
#endif

#ifdef HAVE_X11
#include <gdk/gdkx.h>
#include <X11/Xlib.h>
#include <X11/keysym.h>
#include <X11/extensions/Xrandr.h>
#endif

#ifdef HAVE_AYATANA_APPINDICATOR
#include <libayatana-appindicator/app-indicator.h>
#elif defined(HAVE_APPINDICATOR)
#include <libappindicator/app-indicator.h>
#endif

/* ============================================================================
 * App State
 * ============================================================================ */

#define NUM_FLICKER_FRAMES 4

typedef struct {
    GtkWidget *window;
    GdkMonitor *target_monitor;
    char target_name[128];
    GdkRectangle target_geom;
    int target_scale;
    bool using_layer_shell;
    bool is_x11;

    /* Pre-rendered premultiplied BGRA32 buffers + Cairo surfaces */
    int buf_w;
    int buf_h;
    uint8_t *base_buf;
    uint8_t *flicker_buf[NUM_FLICKER_FRAMES];
    cairo_surface_t *base_surface;
    cairo_surface_t *flicker_surface[NUM_FLICKER_FRAMES];
    cairo_surface_t *active_surface;

    /* Settings & runtime state */
    sc_settings_t settings;
    bool effect_enabled;
    bool in_flicker_pulse;
    int flicker_steps_remaining;
    guint flicker_timer_id;
    guint topmost_timer_id;

    /* Tray */
#if defined(HAVE_AYATANA_APPINDICATOR) || defined(HAVE_APPINDICATOR)
    AppIndicator *indicator;
    char icon_dir[256];
#endif
    GtkWidget *tray_menu;
    GtkWidget *mi_toggle;
    GtkWidget *mi_modes[SC_MODE_COUNT];
    GtkWidget *mi_flicker;
    GtkWidget *mi_startup;
    bool updating_menu;

    /* IPC Unix socket */
    int ipc_fd;
    guint ipc_watch_id;
    char sock_path[108];

    /* X11 hotkeys */
#ifdef HAVE_X11
    bool x11_hotkeys_active;
    KeyCode kc_b, kc_m, kc_q;
#endif
} sc_app_t;

static sc_app_t g_app;

/* Forward declarations */
static void refresh_display_and_render(bool force_rebuild);
static void toggle_effect(void);
static void set_effect(bool enabled);
static void set_mode(sc_damage_mode_t mode);
static void cycle_mode(void);
static void set_flicker(bool enabled);
static void schedule_next_flicker(void);
static void quit_app(void);
static void update_tray_ui(void);

/* ============================================================================
 * Helpers
 * ============================================================================ */

static int rand_range(int lo, int hi) {
    if (hi <= lo) return lo;
    return lo + (rand() % (hi - lo));
}

static bool is_internal_connector_name(const char *name) {
    if (!name || !*name) return false;
    return strncasecmp(name, "eDP", 3) == 0 ||
           strncasecmp(name, "LVDS", 4) == 0 ||
           strncasecmp(name, "DSI", 3) == 0 ||
           strncasecmp(name, "PANEL", 5) == 0 ||
           strncasecmp(name, "LCD", 3) == 0;
}

static void get_socket_path(char *out, size_t len) {
    const char *xdg = getenv("XDG_RUNTIME_DIR");
    if (xdg && *xdg) {
        snprintf(out, len, "%s/screencrag.sock", xdg);
    } else {
        snprintf(out, len, "/tmp/screencrag-%u.sock", (unsigned)getuid());
    }
}

static void get_autostart_path(char *out, size_t len) {
    const char *xdg = getenv("XDG_CONFIG_HOME");
    if (xdg && *xdg) {
        snprintf(out, len, "%s/autostart/screencrag.desktop", xdg);
    } else {
        const char *home = getenv("HOME");
        snprintf(out, len, "%s/.config/autostart/screencrag.desktop", home ? home : ".");
    }
}

static bool autostart_is_enabled(void) {
    char path[512];
    get_autostart_path(path, sizeof(path));
    return access(path, F_OK) == 0;
}

static void autostart_set_enabled(bool enable) {
    char path[512];
    get_autostart_path(path, sizeof(path));
    if (!enable) {
        unlink(path);
        return;
    }

    char dir[512];
    snprintf(dir, sizeof(dir), "%s", path);
    char *slash = strrchr(dir, '/');
    if (slash) {
        *slash = '\0';
        g_mkdir_with_parents(dir, 0755);
    }

    char exe[512];
    ssize_t n = readlink("/proc/self/exe", exe, sizeof(exe) - 1);
    if (n <= 0) {
        snprintf(exe, sizeof(exe), "screencrag");
    } else {
        exe[n] = '\0';
    }

    FILE *f = fopen(path, "w");
    if (!f) return;
    fprintf(f,
        "[Desktop Entry]\n"
        "Type=Application\n"
        "Name=ScreenCrag\n"
        "Comment=Realistic broken laptop LCD overlay simulator\n"
        "Exec=%s\n"
        "Terminal=false\n"
        "Categories=Utility;\n"
        "X-GNOME-Autostart-enabled=true\n",
        exe);
    fclose(f);
}

/* ============================================================================
 * Internal Laptop Display Detection (Wayland wl_output v4 + DRM + X11 RandR)
 * ============================================================================ */

#ifdef HAVE_WAYLAND

#define MAX_WL_OUTPUTS 16

typedef struct {
    struct wl_output *output;
    uint32_t global_name;
    char name[64];
    char make[128];
    char model[128];
    int x, y;
    int phys_w, phys_h;
    int mode_w, mode_h;
} wl_out_info_t;

typedef struct {
    wl_out_info_t items[MAX_WL_OUTPUTS];
    int count;
} wl_probe_ctx_t;

static void wl_out_geometry(void *data, struct wl_output *o,
    int32_t x, int32_t y, int32_t pw, int32_t ph, int32_t subpixel,
    const char *make, const char *model, int32_t transform)
{
    (void)o; (void)subpixel; (void)transform;
    wl_out_info_t *info = (wl_out_info_t *)data;
    info->x = x;
    info->y = y;
    info->phys_w = pw;
    info->phys_h = ph;
    if (make) snprintf(info->make, sizeof(info->make), "%s", make);
    if (model) snprintf(info->model, sizeof(info->model), "%s", model);
}

static void wl_out_mode(void *data, struct wl_output *o,
    uint32_t flags, int32_t w, int32_t h, int32_t refresh)
{
    (void)o; (void)refresh;
    wl_out_info_t *info = (wl_out_info_t *)data;
    if (flags & WL_OUTPUT_MODE_CURRENT) {
        info->mode_w = w;
        info->mode_h = h;
    }
}

static void wl_out_done(void *data, struct wl_output *o) { (void)data; (void)o; }
static void wl_out_scale(void *data, struct wl_output *o, int32_t factor) { (void)data; (void)o; (void)factor; }

static void wl_out_name(void *data, struct wl_output *o, const char *name) {
    (void)o;
    wl_out_info_t *info = (wl_out_info_t *)data;
    if (name) snprintf(info->name, sizeof(info->name), "%s", name);
}

static void wl_out_description(void *data, struct wl_output *o, const char *desc) {
    (void)data; (void)o; (void)desc;
}

static const struct wl_output_listener g_wl_out_listener = {
    .geometry = wl_out_geometry,
    .mode = wl_out_mode,
    .done = wl_out_done,
    .scale = wl_out_scale,
    .name = wl_out_name,
    .description = wl_out_description,
};

static void wl_reg_global(void *data, struct wl_registry *reg,
    uint32_t name, const char *interface, uint32_t version)
{
    wl_probe_ctx_t *ctx = (wl_probe_ctx_t *)data;
    if (strcmp(interface, "wl_output") == 0 && ctx->count < MAX_WL_OUTPUTS) {
        wl_out_info_t *info = &ctx->items[ctx->count++];
        memset(info, 0, sizeof(*info));
        info->global_name = name;
        uint32_t bind_ver = version < 4 ? version : 4;
        info->output = (struct wl_output *)wl_registry_bind(reg, name, &wl_output_interface, bind_ver);
        if (info->output) {
            wl_output_add_listener(info->output, &g_wl_out_listener, info);
        }
    }
}

static void wl_reg_global_remove(void *data, struct wl_registry *reg, uint32_t name) {
    (void)data; (void)reg; (void)name;
}

static const struct wl_registry_listener g_wl_reg_listener = {
    .global = wl_reg_global,
    .global_remove = wl_reg_global_remove,
};

static GdkMonitor *find_wayland_monitor(GdkDisplay *display, const char *override_name, char *out_name, size_t out_len) {
    struct wl_display *wld = wl_display_connect(NULL);
    if (!wld) return NULL;

    wl_probe_ctx_t ctx;
    memset(&ctx, 0, sizeof(ctx));

    struct wl_registry *reg = wl_display_get_registry(wld);
    wl_registry_add_listener(reg, &g_wl_reg_listener, &ctx);
    wl_display_roundtrip(wld);
    wl_display_roundtrip(wld);

    int chosen_idx = -1;
    bool has_override = (override_name && *override_name && strcasecmp(override_name, "auto") != 0);

    for (int i = 0; i < ctx.count; i++) {
        if (has_override) {
            if (strcasecmp(ctx.items[i].name, override_name) == 0 ||
                strcasecmp(ctx.items[i].model, override_name) == 0) {
                chosen_idx = i;
                break;
            }
        } else {
            if (is_internal_connector_name(ctx.items[i].name)) {
                chosen_idx = i;
                break;
            }
        }
    }

    GdkMonitor *matched = NULL;
    if (chosen_idx >= 0) {
        const wl_out_info_t *target = &ctx.items[chosen_idx];
        int n_mon = gdk_display_get_n_monitors(display);

        /* Pass 1: match by manufacturer + model + physical dimensions */
        int best_score = -1;
        for (int i = 0; i < n_mon; i++) {
            GdkMonitor *m = gdk_display_get_monitor(display, i);
            const char *mfg = gdk_monitor_get_manufacturer(m);
            const char *mdl = gdk_monitor_get_model(m);
            GdkRectangle g;
            gdk_monitor_get_geometry(m, &g);
            int mw = gdk_monitor_get_width_mm(m);
            int mh = gdk_monitor_get_height_mm(m);

            int score = 0;
            if (mdl && target->model[0] && strcmp(mdl, target->model) == 0) score += 8;
            if (mfg && target->make[0] && strcmp(mfg, target->make) == 0) score += 6;
            if (mw > 0 && mw == target->phys_w && mh > 0 && mh == target->phys_h) score += 5;
            if (g.x == target->x && g.y == target->y) score += 4;
            if (i == chosen_idx) score += 1;

            if (score > best_score) {
                best_score = score;
                matched = m;
            }
        }
        if (matched && out_name) {
            snprintf(out_name, out_len, "%s", target->name[0] ? target->name : target->model);
        }
    }

    for (int i = 0; i < ctx.count; i++) {
        if (ctx.items[i].output) wl_output_destroy(ctx.items[i].output);
    }
    wl_registry_destroy(reg);
    wl_display_disconnect(wld);
    return matched;
}
#endif

#ifdef HAVE_X11
static GdkMonitor *find_x11_monitor(GdkDisplay *display, const char *override_name, char *out_name, size_t out_len) {
    Display *xdisp = GDK_DISPLAY_XDISPLAY(display);
    Window root = DefaultRootWindow(xdisp);
    XRRScreenResources *res = XRRGetScreenResourcesCurrent(xdisp, root);
    if (!res) return NULL;

    bool has_override = (override_name && *override_name && strcasecmp(override_name, "auto") != 0);
    int found_x = 0, found_y = 0, found_w = 0, found_h = 0;
    char found_name[64] = {0};
    bool found = false;

    for (int i = 0; i < res->noutput && !found; i++) {
        XRROutputInfo *oi = XRRGetOutputInfo(xdisp, res, res->outputs[i]);
        if (!oi) continue;
        if (oi->connection == RR_Connected && oi->crtc != None) {
            bool match = has_override
                ? (strcasecmp(oi->name, override_name) == 0)
                : is_internal_connector_name(oi->name);
            if (match) {
                XRRCrtcInfo *ci = XRRGetCrtcInfo(xdisp, res, oi->crtc);
                if (ci && ci->width > 0 && ci->height > 0) {
                    found = true;
                    found_x = ci->x;
                    found_y = ci->y;
                    found_w = (int)ci->width;
                    found_h = (int)ci->height;
                    snprintf(found_name, sizeof(found_name), "%s", oi->name);
                }
                if (ci) XRRFreeCrtcInfo(ci);
            }
        }
        XRRFreeOutputInfo(oi);
    }
    XRRFreeScreenResources(res);

    if (!found) return NULL;

    int n_mon = gdk_display_get_n_monitors(display);
    for (int i = 0; i < n_mon; i++) {
        GdkMonitor *m = gdk_display_get_monitor(display, i);
        GdkRectangle g;
        gdk_monitor_get_geometry(m, &g);
        int scale = gdk_monitor_get_scale_factor(m);
        if ((g.x == found_x && g.y == found_y) ||
            (g.x * scale == found_x && g.y * scale == found_y && g.width * scale == found_w && g.height * scale == found_h)) {
            if (out_name) snprintf(out_name, out_len, "%s", found_name);
            return m;
        }
    }
    return NULL;
}
#endif

/* Fallback DRM sysfs EDID physical-size match for older Wayland compositors without wl_output v4 */
static GdkMonitor *find_drm_fallback_monitor(GdkDisplay *display, char *out_name, size_t out_len) {
    DIR *dir = opendir("/sys/class/drm");
    if (!dir) return NULL;

    int edid_w_mm = 0, edid_h_mm = 0;
    char conn_name[64] = {0};
    struct dirent *ent;
    while ((ent = readdir(dir)) != NULL) {
        const char *dash = strchr(ent->d_name, '-');
        if (!dash) continue;
        const char *cname = dash + 1;
        if (!is_internal_connector_name(cname)) continue;

        char status_path[320];
        snprintf(status_path, sizeof(status_path), "/sys/class/drm/%s/status", ent->d_name);
        FILE *sf = fopen(status_path, "r");
        if (!sf) continue;
        char st[32] = {0};
        if (fgets(st, sizeof(st), sf) && strncmp(st, "connected", 9) == 0) {
            snprintf(conn_name, sizeof(conn_name), "%s", cname);
            char edid_path[320];
            snprintf(edid_path, sizeof(edid_path), "/sys/class/drm/%s/edid", ent->d_name);
            FILE *ef = fopen(edid_path, "rb");
            if (ef) {
                uint8_t edid[128];
                if (fread(edid, 1, sizeof(edid), ef) >= 23) {
                    edid_w_mm = (int)edid[21] * 10;
                    edid_h_mm = (int)edid[22] * 10;
                }
                fclose(ef);
            }
            fclose(sf);
            break;
        }
        fclose(sf);
    }
    closedir(dir);

    if (!conn_name[0]) return NULL;

    int n_mon = gdk_display_get_n_monitors(display);
    for (int i = 0; i < n_mon; i++) {
        GdkMonitor *m = gdk_display_get_monitor(display, i);
        int mw = gdk_monitor_get_width_mm(m);
        int mh = gdk_monitor_get_height_mm(m);
        if (edid_w_mm > 0 && abs(mw - edid_w_mm) <= 15 && abs(mh - edid_h_mm) <= 15) {
            if (out_name) snprintf(out_name, out_len, "%s", conn_name);
            return m;
        }
    }
    return NULL;
}

static GdkMonitor *detect_target_monitor(GdkDisplay *display, char *out_name, size_t out_len) {
    const char *ovr = g_app.settings.monitor_override;
    if (out_name && out_len > 0) out_name[0] = '\0';

    /* Numeric monitor index override (e.g. --monitor 0) or "primary" */
    if (ovr && *ovr) {
        if (strcasecmp(ovr, "primary") == 0) {
            GdkMonitor *pm = gdk_display_get_primary_monitor(display);
            if (!pm && gdk_display_get_n_monitors(display) > 0) pm = gdk_display_get_monitor(display, 0);
            if (pm && out_name) snprintf(out_name, out_len, "%s", gdk_monitor_get_model(pm) ? gdk_monitor_get_model(pm) : "primary");
            return pm;
        }
        char *endp = NULL;
        long idx = strtol(ovr, &endp, 10);
        if (endp && *endp == '\0' && idx >= 0 && idx < gdk_display_get_n_monitors(display)) {
            GdkMonitor *m = gdk_display_get_monitor(display, (int)idx);
            if (m && out_name) snprintf(out_name, out_len, "monitor-%ld", idx);
            return m;
        }
    }

    GdkMonitor *mon = NULL;
#ifdef HAVE_WAYLAND
    if (GDK_IS_WAYLAND_DISPLAY(display)) {
        mon = find_wayland_monitor(display, ovr, out_name, out_len);
    }
#endif
#ifdef HAVE_X11
    if (!mon && GDK_IS_X11_DISPLAY(display)) {
        mon = find_x11_monitor(display, ovr, out_name, out_len);
    }
#endif
    if (!mon && (!ovr || !*ovr || strcasecmp(ovr, "auto") == 0)) {
        mon = find_drm_fallback_monitor(display, out_name, out_len);
    }
    return mon;
}

/* ============================================================================
 * Frame Buffer Management
 * ============================================================================ */

static void free_damage_frames(void) {
    if (g_app.base_surface) { cairo_surface_destroy(g_app.base_surface); g_app.base_surface = NULL; }
    free(g_app.base_buf); g_app.base_buf = NULL;
    for (int i = 0; i < NUM_FLICKER_FRAMES; i++) {
        if (g_app.flicker_surface[i]) { cairo_surface_destroy(g_app.flicker_surface[i]); g_app.flicker_surface[i] = NULL; }
        free(g_app.flicker_buf[i]); g_app.flicker_buf[i] = NULL;
    }
    g_app.active_surface = NULL;
    g_app.buf_w = 0;
    g_app.buf_h = 0;
}

static cairo_surface_t *wrap_bgra_surface(uint8_t *buf, int w, int h, int scale) {
    cairo_surface_t *s = cairo_image_surface_create_for_data(
        buf, CAIRO_FORMAT_ARGB32, w, h, w * 4);
    if (scale > 1) {
        cairo_surface_set_device_scale(s, (double)scale, (double)scale);
    }
    return s;
}

static void rebuild_damage_frames(int phys_w, int phys_h, int scale) {
    free_damage_frames();
    if (phys_w <= 0 || phys_h <= 0) return;

    size_t nbytes = (size_t)phys_w * (size_t)phys_h * 4;
    g_app.base_buf = (uint8_t *)malloc(nbytes);
    if (!g_app.base_buf) return;

    sc_render_panel_damage(g_app.base_buf, phys_w, phys_h, g_app.settings.mode, 0, 0);
    g_app.base_surface = wrap_bgra_surface(g_app.base_buf, phys_w, phys_h, scale);

    static const int variants[NUM_FLICKER_FRAMES] = { 1, 2, 3, 1 };
    static const int seeds[NUM_FLICKER_FRAMES]    = { 11, 23, 37, 59 };
    for (int i = 0; i < NUM_FLICKER_FRAMES; i++) {
        g_app.flicker_buf[i] = (uint8_t *)malloc(nbytes);
        if (g_app.flicker_buf[i]) {
            sc_render_panel_damage(g_app.flicker_buf[i], phys_w, phys_h, g_app.settings.mode, variants[i], seeds[i]);
            g_app.flicker_surface[i] = wrap_bgra_surface(g_app.flicker_buf[i], phys_w, phys_h, scale);
        }
    }

    g_app.buf_w = phys_w;
    g_app.buf_h = phys_h;
    g_app.active_surface = g_app.base_surface;
}

static void set_active_surface(cairo_surface_t *surf) {
    g_app.active_surface = surf;
    if (g_app.window && gtk_widget_get_visible(g_app.window)) {
        gtk_widget_queue_draw(g_app.window);
    }
}

/* ============================================================================
 * Overlay Window
 * ============================================================================ */

static void apply_click_through(GtkWidget *w) {
    cairo_region_t *empty = cairo_region_create();
    gtk_widget_input_shape_combine_region(w, empty);
    GdkWindow *gw = gtk_widget_get_window(w);
    if (gw) {
        gdk_window_input_shape_combine_region(gw, empty, 0, 0);
    }
    cairo_region_destroy(empty);
}

static gboolean on_overlay_draw(GtkWidget *widget, cairo_t *cr, gpointer user_data) {
    (void)widget; (void)user_data;
    cairo_set_operator(cr, CAIRO_OPERATOR_SOURCE);
    if (g_app.effect_enabled && g_app.active_surface) {
        cairo_set_source_surface(cr, g_app.active_surface, 0, 0);
    } else {
        cairo_set_source_rgba(cr, 0.0, 0.0, 0.0, 0.0);
    }
    cairo_paint(cr);
    return FALSE;
}

static void on_overlay_realize(GtkWidget *widget, gpointer user_data) {
    (void)user_data;
    GdkWindow *gw = gtk_widget_get_window(widget);
    if (gw) {
        gdk_window_set_pass_through(gw, TRUE);
#ifdef HAVE_X11
        if (g_app.is_x11) {
            gdk_window_set_override_redirect(gw, TRUE);
        }
#endif
    }
    apply_click_through(widget);
}

static void on_overlay_size_allocate(GtkWidget *widget, GtkAllocation *alloc, gpointer user_data) {
    (void)alloc; (void)user_data;
    apply_click_through(widget);
}

static void destroy_overlay_window(void) {
    if (g_app.window) {
        gtk_widget_destroy(g_app.window);
        g_app.window = NULL;
    }
}

static void create_overlay_window(GdkMonitor *monitor) {
    destroy_overlay_window();
    if (!monitor) return;

    GdkScreen *screen = gdk_screen_get_default();
    GdkDisplay *display = gdk_display_get_default();

    g_app.using_layer_shell = false;
    g_app.is_x11 = false;
#ifdef HAVE_X11
    if (GDK_IS_X11_DISPLAY(display)) g_app.is_x11 = true;
#endif

    GtkWidget *win = gtk_window_new(g_app.is_x11 ? GTK_WINDOW_POPUP : GTK_WINDOW_TOPLEVEL);
    gtk_window_set_title(GTK_WINDOW(win), "ScreenCrag");
    gtk_window_set_decorated(GTK_WINDOW(win), FALSE);
    gtk_window_set_skip_taskbar_hint(GTK_WINDOW(win), TRUE);
    gtk_window_set_skip_pager_hint(GTK_WINDOW(win), TRUE);
    gtk_window_set_accept_focus(GTK_WINDOW(win), FALSE);
    gtk_window_set_focus_on_map(GTK_WINDOW(win), FALSE);
    gtk_window_set_resizable(GTK_WINDOW(win), FALSE);
    gtk_widget_set_app_paintable(win, TRUE);

    GdkVisual *visual = gdk_screen_get_rgba_visual(screen);
    if (visual) {
        gtk_widget_set_visual(win, visual);
    }

    GdkRectangle geom;
    gdk_monitor_get_geometry(monitor, &geom);

#ifdef HAVE_GTK_LAYER_SHELL
    if (!g_app.is_x11 && gtk_layer_is_supported()) {
        g_app.using_layer_shell = true;
        gtk_layer_init_for_window(GTK_WINDOW(win));
        gtk_layer_set_namespace(GTK_WINDOW(win), "screencrag");
        gtk_layer_set_layer(GTK_WINDOW(win), GTK_LAYER_SHELL_LAYER_OVERLAY);
        gtk_layer_set_monitor(GTK_WINDOW(win), monitor);
        gtk_layer_set_anchor(GTK_WINDOW(win), GTK_LAYER_SHELL_EDGE_TOP, TRUE);
        gtk_layer_set_anchor(GTK_WINDOW(win), GTK_LAYER_SHELL_EDGE_BOTTOM, TRUE);
        gtk_layer_set_anchor(GTK_WINDOW(win), GTK_LAYER_SHELL_EDGE_LEFT, TRUE);
        gtk_layer_set_anchor(GTK_WINDOW(win), GTK_LAYER_SHELL_EDGE_RIGHT, TRUE);
        gtk_layer_set_exclusive_zone(GTK_WINDOW(win), -1);
        gtk_layer_set_keyboard_mode(GTK_WINDOW(win), GTK_LAYER_SHELL_KEYBOARD_MODE_NONE);
    }
#endif

    if (!g_app.using_layer_shell) {
        gtk_window_set_keep_above(GTK_WINDOW(win), TRUE);
        gtk_window_stick(GTK_WINDOW(win));
        gtk_window_set_default_size(GTK_WINDOW(win), geom.width, geom.height);
        gtk_widget_set_size_request(win, geom.width, geom.height);
        gtk_window_move(GTK_WINDOW(win), geom.x, geom.y);
    }

    g_signal_connect(win, "draw", G_CALLBACK(on_overlay_draw), NULL);
    g_signal_connect(win, "realize", G_CALLBACK(on_overlay_realize), NULL);
    g_signal_connect(win, "size-allocate", G_CALLBACK(on_overlay_size_allocate), NULL);

    g_app.window = win;
}

static gboolean on_topmost_tick(gpointer user_data) {
    (void)user_data;
    if (g_app.effect_enabled && g_app.window && !g_app.using_layer_shell && gtk_widget_get_visible(g_app.window)) {
        GdkWindow *gw = gtk_widget_get_window(g_app.window);
        if (gw) gdk_window_raise(gw);
    }
    return G_SOURCE_CONTINUE;
}

/* ============================================================================
 * Flicker Animation State Machine (identical timing to Windows)
 * ============================================================================ */

static gboolean on_flicker_tick(gpointer user_data);

static void stop_flicker_timer(void) {
    if (g_app.flicker_timer_id != 0) {
        g_source_remove(g_app.flicker_timer_id);
        g_app.flicker_timer_id = 0;
    }
    g_app.in_flicker_pulse = false;
    g_app.flicker_steps_remaining = 0;
}

static void schedule_next_flicker(void) {
    stop_flicker_timer();
    if (!g_app.effect_enabled || !g_app.settings.flicker_enabled) return;
    int ms = rand_range(2800, 9500);
    g_app.flicker_timer_id = g_timeout_add((guint)ms, on_flicker_tick, NULL);
}

static gboolean on_flicker_tick(gpointer user_data) {
    (void)user_data;
    g_app.flicker_timer_id = 0;
    if (!g_app.effect_enabled || !g_app.settings.flicker_enabled || !g_app.base_surface) {
        return G_SOURCE_REMOVE;
    }

    if (!g_app.in_flicker_pulse) {
        g_app.in_flicker_pulse = true;
        g_app.flicker_steps_remaining = rand_range(1, 3);
        int pick = rand_range(0, NUM_FLICKER_FRAMES);
        if (g_app.flicker_surface[pick]) set_active_surface(g_app.flicker_surface[pick]);
        g_app.flicker_timer_id = g_timeout_add((guint)rand_range(45, 115), on_flicker_tick, NULL);
    } else if (g_app.flicker_steps_remaining > 1) {
        g_app.flicker_steps_remaining--;
        if (((double)rand() / (double)RAND_MAX) < 0.45) {
            set_active_surface(g_app.base_surface);
        } else {
            int pick = rand_range(0, NUM_FLICKER_FRAMES);
            if (g_app.flicker_surface[pick]) set_active_surface(g_app.flicker_surface[pick]);
        }
        g_app.flicker_timer_id = g_timeout_add((guint)rand_range(40, 85), on_flicker_tick, NULL);
    } else {
        set_active_surface(g_app.base_surface);
        schedule_next_flicker();
    }
    return G_SOURCE_REMOVE;
}

/* ============================================================================
 * Display Refresh & State Transitions
 * ============================================================================ */

static void refresh_display_and_render(bool force_rebuild) {
    GdkDisplay *display = gdk_display_get_default();
    char name_buf[128] = {0};
    GdkMonitor *mon = detect_target_monitor(display, name_buf, sizeof(name_buf));

    if (!mon) {
        g_app.target_monitor = NULL;
        g_app.target_name[0] = '\0';
        memset(&g_app.target_geom, 0, sizeof(g_app.target_geom));
        destroy_overlay_window();
        update_tray_ui();
        return;
    }

    GdkRectangle geom;
    gdk_monitor_get_geometry(mon, &geom);
    int scale = gdk_monitor_get_scale_factor(mon);
    if (scale < 1) scale = 1;
    int phys_w = geom.width * scale;
    int phys_h = geom.height * scale;

    bool monitor_changed = (mon != g_app.target_monitor);
    bool geom_changed = (geom.x != g_app.target_geom.x || geom.y != g_app.target_geom.y ||
                         geom.width != g_app.target_geom.width || geom.height != g_app.target_geom.height ||
                         scale != g_app.target_scale);
    bool size_changed = (phys_w != g_app.buf_w || phys_h != g_app.buf_h);

    g_app.target_monitor = mon;
    g_app.target_geom = geom;
    g_app.target_scale = scale;
    snprintf(g_app.target_name, sizeof(g_app.target_name), "%s", name_buf[0] ? name_buf : "internal");

    if (force_rebuild || size_changed || !g_app.base_surface) {
        rebuild_damage_frames(phys_w, phys_h, scale);
    }

    if (g_app.effect_enabled && g_app.base_surface) {
        if (!g_app.window || monitor_changed || (geom_changed && !g_app.using_layer_shell)) {
            create_overlay_window(mon);
        }
        if (g_app.window) {
            gtk_widget_show_all(g_app.window);
            apply_click_through(g_app.window);
            if (!g_app.using_layer_shell) {
                gtk_window_move(GTK_WINDOW(g_app.window), geom.x, geom.y);
                gtk_window_resize(GTK_WINDOW(g_app.window), geom.width, geom.height);
            }
            set_active_surface(g_app.base_surface);
        }
    } else {
        if (g_app.window) gtk_widget_hide(g_app.window);
    }

    update_tray_ui();
}

static void set_effect(bool enabled) {
    g_app.effect_enabled = enabled;
    if (enabled) {
        refresh_display_and_render(g_app.base_surface == NULL);
        schedule_next_flicker();
    } else {
        stop_flicker_timer();
        if (g_app.window) gtk_widget_hide(g_app.window);
        update_tray_ui();
    }
}

static void toggle_effect(void) {
    set_effect(!g_app.effect_enabled);
}

static void set_mode(sc_damage_mode_t mode) {
    if (mode < 0 || mode >= SC_MODE_COUNT) return;
    g_app.settings.mode = mode;
    sc_settings_save(&g_app.settings);
    refresh_display_and_render(true);
    if (g_app.effect_enabled && g_app.settings.flicker_enabled) {
        schedule_next_flicker();
    }
}

static void cycle_mode(void) {
    sc_damage_mode_t next = (sc_damage_mode_t)(((int)g_app.settings.mode + 1) % SC_MODE_COUNT);
    set_mode(next);
}

static void set_flicker(bool enabled) {
    g_app.settings.flicker_enabled = enabled;
    sc_settings_save(&g_app.settings);
    if (enabled && g_app.effect_enabled) {
        schedule_next_flicker();
    } else {
        stop_flicker_timer();
        if (g_app.effect_enabled && g_app.base_surface) {
            set_active_surface(g_app.base_surface);
        }
    }
    update_tray_ui();
}

/* ============================================================================
 * Tray Icon (StatusNotifierItem via Ayatana AppIndicator)
 * ============================================================================ */

#if defined(HAVE_AYATANA_APPINDICATOR) || defined(HAVE_APPINDICATOR)
static void write_tray_icon_png(const char *path, bool active, bool purple) {
    const int sz = 24;
    uint8_t buf[24 * 24 * 4];
    memset(buf, 0, sizeof(buf));

    uint8_t ar = purple ? 235 : 45;
    uint8_t ag = purple ? 55  : 245;
    uint8_t ab = purple ? 230 : 75;
    uint8_t br = active ? ar : 130;
    uint8_t bg = active ? ag : 140;
    uint8_t bb = active ? ab : 150;

    for (int y = 3; y <= 19; y++) {
        for (int x = 1; x <= 22; x++) {
            int idx = (y * sz + x) * 4;
            bool border = (x == 1 || x == 22 || y == 3 || y == 19);
            if (border) {
                buf[idx + 0] = bb; buf[idx + 1] = bg; buf[idx + 2] = br; buf[idx + 3] = 255;
            } else if (active && x == 13) {
                buf[idx + 0] = ab; buf[idx + 1] = ag; buf[idx + 2] = ar; buf[idx + 3] = 255;
            } else if (active && x > 13) {
                buf[idx + 0] = 12; buf[idx + 1] = 14; buf[idx + 2] = 10; buf[idx + 3] = 235;
            } else if (!active && x >= 4 && x <= 19 && y >= 6 && y <= 16) {
                buf[idx + 0] = 110; buf[idx + 1] = 100; buf[idx + 2] = 95; buf[idx + 3] = 200;
            } else {
                buf[idx + 0] = 36; buf[idx + 1] = 32; buf[idx + 2] = 28; buf[idx + 3] = 240;
            }
        }
    }
    sc_write_bgra_png(path, buf, sz, sz);
}

static void prepare_tray_icons(void) {
    const char *xdg = getenv("XDG_RUNTIME_DIR");
    snprintf(g_app.icon_dir, sizeof(g_app.icon_dir), "%s/screencrag-icons", (xdg && *xdg) ? xdg : "/tmp");
    g_mkdir_with_parents(g_app.icon_dir, 0700);

    char p[320];
    snprintf(p, sizeof(p), "%s/screencrag-on-green.png", g_app.icon_dir);
    write_tray_icon_png(p, true, false);
    snprintf(p, sizeof(p), "%s/screencrag-on-purple.png", g_app.icon_dir);
    write_tray_icon_png(p, true, true);
    snprintf(p, sizeof(p), "%s/screencrag-off.png", g_app.icon_dir);
    write_tray_icon_png(p, false, false);
}
#endif

static void on_mi_toggle(GtkCheckMenuItem *item, gpointer user_data) {
    (void)user_data;
    if (g_app.updating_menu) return;
    set_effect(gtk_check_menu_item_get_active(item));
}

static void on_mi_mode(GtkCheckMenuItem *item, gpointer user_data) {
    if (g_app.updating_menu) return;
    if (!gtk_check_menu_item_get_active(item)) return;
    sc_damage_mode_t mode = (sc_damage_mode_t)(intptr_t)user_data;
    set_mode(mode);
}

static void on_mi_flicker(GtkCheckMenuItem *item, gpointer user_data) {
    (void)user_data;
    if (g_app.updating_menu) return;
    set_flicker(gtk_check_menu_item_get_active(item));
}

static void on_mi_startup(GtkCheckMenuItem *item, gpointer user_data) {
    (void)user_data;
    if (g_app.updating_menu) return;
    autostart_set_enabled(gtk_check_menu_item_get_active(item));
    update_tray_ui();
}

static void on_mi_redetect(GtkMenuItem *item, gpointer user_data) {
    (void)item; (void)user_data;
    refresh_display_and_render(true);
}

static void on_mi_quit(GtkMenuItem *item, gpointer user_data) {
    (void)item; (void)user_data;
    quit_app();
}

static void setup_tray(void) {
#if defined(HAVE_AYATANA_APPINDICATOR) || defined(HAVE_APPINDICATOR)
    prepare_tray_icons();
    g_app.tray_menu = gtk_menu_new();

    g_app.mi_toggle = gtk_check_menu_item_new_with_label("Busted Screen Active (Ctrl+Alt+Shift+B)");
    g_signal_connect(g_app.mi_toggle, "toggled", G_CALLBACK(on_mi_toggle), NULL);
    gtk_menu_shell_append(GTK_MENU_SHELL(g_app.tray_menu), g_app.mi_toggle);
    gtk_menu_shell_append(GTK_MENU_SHELL(g_app.tray_menu), gtk_separator_menu_item_new());

    GSList *group = NULL;
    for (int i = 0; i < SC_MODE_COUNT; i++) {
        GtkWidget *mi = gtk_radio_menu_item_new_with_label(group, sc_mode_display_name((sc_damage_mode_t)i));
        group = gtk_radio_menu_item_get_group(GTK_RADIO_MENU_ITEM(mi));
        g_signal_connect(mi, "toggled", G_CALLBACK(on_mi_mode), (gpointer)(intptr_t)i);
        g_app.mi_modes[i] = mi;
        gtk_menu_shell_append(GTK_MENU_SHELL(g_app.tray_menu), mi);
    }

    gtk_menu_shell_append(GTK_MENU_SHELL(g_app.tray_menu), gtk_separator_menu_item_new());

    g_app.mi_flicker = gtk_check_menu_item_new_with_label("Subtle Hardware Flicker");
    g_signal_connect(g_app.mi_flicker, "toggled", G_CALLBACK(on_mi_flicker), NULL);
    gtk_menu_shell_append(GTK_MENU_SHELL(g_app.tray_menu), g_app.mi_flicker);

    g_app.mi_startup = gtk_check_menu_item_new_with_label("Run at Login (XDG Autostart)");
    g_signal_connect(g_app.mi_startup, "toggled", G_CALLBACK(on_mi_startup), NULL);
    gtk_menu_shell_append(GTK_MENU_SHELL(g_app.tray_menu), g_app.mi_startup);

    GtkWidget *mi_refresh = gtk_menu_item_new_with_label("Re-detect Laptop Screen");
    g_signal_connect(mi_refresh, "activate", G_CALLBACK(on_mi_redetect), NULL);
    gtk_menu_shell_append(GTK_MENU_SHELL(g_app.tray_menu), mi_refresh);

    gtk_menu_shell_append(GTK_MENU_SHELL(g_app.tray_menu), gtk_separator_menu_item_new());

    GtkWidget *mi_quit = gtk_menu_item_new_with_label("Exit (Ctrl+Alt+Shift+Q)");
    g_signal_connect(mi_quit, "activate", G_CALLBACK(on_mi_quit), NULL);
    gtk_menu_shell_append(GTK_MENU_SHELL(g_app.tray_menu), mi_quit);

    gtk_widget_show_all(g_app.tray_menu);

    G_GNUC_BEGIN_IGNORE_DEPRECATIONS
    g_app.indicator = app_indicator_new(
        "screencrag", "screencrag-on-green", APP_INDICATOR_CATEGORY_APPLICATION_STATUS);
    app_indicator_set_icon_theme_path(g_app.indicator, g_app.icon_dir);
    G_GNUC_END_IGNORE_DEPRECATIONS
    app_indicator_set_status(g_app.indicator, APP_INDICATOR_STATUS_ACTIVE);
    app_indicator_set_title(g_app.indicator, "ScreenCrag");
    app_indicator_set_menu(g_app.indicator, GTK_MENU(g_app.tray_menu));
    update_tray_ui();
#endif
}

static void update_tray_ui(void) {
#if defined(HAVE_AYATANA_APPINDICATOR) || defined(HAVE_APPINDICATOR)
    if (!g_app.indicator) return;
    g_app.updating_menu = true;
    gtk_check_menu_item_set_active(GTK_CHECK_MENU_ITEM(g_app.mi_toggle), g_app.effect_enabled);
    for (int i = 0; i < SC_MODE_COUNT; i++) {
        gtk_check_menu_item_set_active(GTK_CHECK_MENU_ITEM(g_app.mi_modes[i]), (int)g_app.settings.mode == i);
    }
    gtk_check_menu_item_set_active(GTK_CHECK_MENU_ITEM(g_app.mi_flicker), g_app.settings.flicker_enabled);
    gtk_check_menu_item_set_active(GTK_CHECK_MENU_ITEM(g_app.mi_startup), autostart_is_enabled());
    g_app.updating_menu = false;

    const char *icon_name = !g_app.effect_enabled
        ? "screencrag-off"
        : (g_app.settings.mode == SC_MODE_PURPLE ? "screencrag-on-purple" : "screencrag-on-green");
    app_indicator_set_icon_full(g_app.indicator, icon_name, "ScreenCrag");

    char title[256];
    snprintf(title, sizeof(title), "ScreenCrag [%s | %s] %s",
        g_app.effect_enabled ? "ON" : "OFF",
        sc_mode_key_name(g_app.settings.mode),
        g_app.target_name[0] ? g_app.target_name : "No internal panel");
    app_indicator_set_title(g_app.indicator, title);
#endif
}

/* ============================================================================
 * X11 Global Hotkeys (Ctrl+Alt+Shift+B / M / Q)
 * ============================================================================ */

#ifdef HAVE_X11
static GdkFilterReturn x11_event_filter(GdkXEvent *xevent, GdkEvent *event, gpointer data) {
    (void)event; (void)data;
    XEvent *xe = (XEvent *)xevent;
    if (xe->type == KeyPress) {
        unsigned int state = xe->xkey.state & (ControlMask | Mod1Mask | ShiftMask);
        if (state == (ControlMask | Mod1Mask | ShiftMask)) {
            if (xe->xkey.keycode == g_app.kc_b) { toggle_effect(); return GDK_FILTER_REMOVE; }
            if (xe->xkey.keycode == g_app.kc_m) { cycle_mode();    return GDK_FILTER_REMOVE; }
            if (xe->xkey.keycode == g_app.kc_q) { quit_app();      return GDK_FILTER_REMOVE; }
        }
    }
    return GDK_FILTER_CONTINUE;
}

static void setup_x11_hotkeys(void) {
    GdkDisplay *display = gdk_display_get_default();
    if (!GDK_IS_X11_DISPLAY(display)) return;

    Display *xdisp = GDK_DISPLAY_XDISPLAY(display);
    Window root = DefaultRootWindow(xdisp);
    g_app.kc_b = XKeysymToKeycode(xdisp, XK_b);
    g_app.kc_m = XKeysymToKeycode(xdisp, XK_m);
    g_app.kc_q = XKeysymToKeycode(xdisp, XK_q);

    unsigned int base_mod = ControlMask | Mod1Mask | ShiftMask;
    unsigned int lock_masks[4] = { 0, LockMask, Mod2Mask, LockMask | Mod2Mask };
    KeyCode keys[3] = { g_app.kc_b, g_app.kc_m, g_app.kc_q };

    gdk_x11_display_error_trap_push(display);
    for (int k = 0; k < 3; k++) {
        if (keys[k] == 0) continue;
        for (int m = 0; m < 4; m++) {
            XGrabKey(xdisp, keys[k], base_mod | lock_masks[m], root, True, GrabModeAsync, GrabModeAsync);
        }
    }
    XSync(xdisp, False);
    gdk_x11_display_error_trap_pop_ignored(display);

    gdk_window_add_filter(NULL, x11_event_filter, NULL);
    g_app.x11_hotkeys_active = true;
}

static void teardown_x11_hotkeys(void) {
    if (!g_app.x11_hotkeys_active) return;
    GdkDisplay *display = gdk_display_get_default();
    if (GDK_IS_X11_DISPLAY(display)) {
        Display *xdisp = GDK_DISPLAY_XDISPLAY(display);
        Window root = DefaultRootWindow(xdisp);
        gdk_window_remove_filter(NULL, x11_event_filter, NULL);
        gdk_x11_display_error_trap_push(display);
        XUngrabKey(xdisp, g_app.kc_b, AnyModifier, root);
        XUngrabKey(xdisp, g_app.kc_m, AnyModifier, root);
        XUngrabKey(xdisp, g_app.kc_q, AnyModifier, root);
        XSync(xdisp, False);
        gdk_x11_display_error_trap_pop_ignored(display);
    }
    g_app.x11_hotkeys_active = false;
}
#endif

/* ============================================================================
 * Unix Domain Socket IPC (Single-Instance + CLI Control)
 * ============================================================================ */

static int send_ipc_command(const char *cmd, char *resp_buf, size_t resp_len) {
    char sock_path[108];
    get_socket_path(sock_path, sizeof(sock_path));

    int fd = socket(AF_UNIX, SOCK_STREAM, 0);
    if (fd < 0) return -1;

    struct sockaddr_un addr;
    memset(&addr, 0, sizeof(addr));
    addr.sun_family = AF_UNIX;
    snprintf(addr.sun_path, sizeof(addr.sun_path), "%s", sock_path);

    if (connect(fd, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
        close(fd);
        return -1;
    }

    size_t clen = strlen(cmd);
    if (write(fd, cmd, clen) < 0) {
        close(fd);
        return -1;
    }
    shutdown(fd, SHUT_WR);

    if (resp_buf && resp_len > 0) {
        ssize_t n = read(fd, resp_buf, resp_len - 1);
        resp_buf[n > 0 ? n : 0] = '\0';
    }
    close(fd);
    return 0;
}

static void handle_ipc_line(const char *cmd, int client_fd) {
    char reply[256];
    reply[0] = '\0';

    if (strcmp(cmd, "toggle") == 0) {
        toggle_effect();
        snprintf(reply, sizeof(reply), "OK %s\n", g_app.effect_enabled ? "ON" : "OFF");
    } else if (strcmp(cmd, "on") == 0) {
        set_effect(true);
        snprintf(reply, sizeof(reply), "OK ON\n");
    } else if (strcmp(cmd, "off") == 0) {
        set_effect(false);
        snprintf(reply, sizeof(reply), "OK OFF\n");
    } else if (strcmp(cmd, "next-mode") == 0) {
        cycle_mode();
        snprintf(reply, sizeof(reply), "OK %s\n", sc_mode_key_name(g_app.settings.mode));
    } else if (strncmp(cmd, "mode ", 5) == 0) {
        sc_damage_mode_t m;
        if (sc_mode_parse(cmd + 5, &m)) {
            set_mode(m);
            snprintf(reply, sizeof(reply), "OK %s\n", sc_mode_key_name(m));
        } else {
            snprintf(reply, sizeof(reply), "ERR unknown mode\n");
        }
    } else if (strncmp(cmd, "flicker ", 8) == 0) {
        const char *arg = cmd + 8;
        if (strcasecmp(arg, "on") == 0) set_flicker(true);
        else if (strcasecmp(arg, "off") == 0) set_flicker(false);
        else set_flicker(!g_app.settings.flicker_enabled);
        snprintf(reply, sizeof(reply), "OK Flicker=%s\n", g_app.settings.flicker_enabled ? "True" : "False");
    } else if (strcmp(cmd, "redetect") == 0) {
        refresh_display_and_render(true);
        snprintf(reply, sizeof(reply), "OK %s\n", g_app.target_name[0] ? g_app.target_name : "none");
    } else if (strcmp(cmd, "status") == 0) {
        snprintf(reply, sizeof(reply), "State=%s Mode=%s Flicker=%s Display=%s (%dx%d@%dx) Backend=%s\n",
            g_app.effect_enabled ? "ON" : "OFF",
            sc_mode_key_name(g_app.settings.mode),
            g_app.settings.flicker_enabled ? "True" : "False",
            g_app.target_name[0] ? g_app.target_name : "none",
            g_app.target_geom.width, g_app.target_geom.height, g_app.target_scale,
            g_app.using_layer_shell ? "wayland-layer-shell" : (g_app.is_x11 ? "x11" : "wayland-fallback"));
    } else if (strcmp(cmd, "stop") == 0) {
        snprintf(reply, sizeof(reply), "OK stopping\n");
        (void)write(client_fd, reply, strlen(reply));
        quit_app();
        return;
    } else {
        snprintf(reply, sizeof(reply), "ERR unknown command\n");
    }

    if (reply[0]) (void)write(client_fd, reply, strlen(reply));
}

static gboolean on_ipc_readable(GIOChannel *src, GIOCondition cond, gpointer data) {
    (void)src; (void)cond; (void)data;
    int cfd = accept(g_app.ipc_fd, NULL, NULL);
    if (cfd < 0) return G_SOURCE_CONTINUE;

    char buf[256];
    ssize_t n = read(cfd, buf, sizeof(buf) - 1);
    if (n > 0) {
        buf[n] = '\0';
        while (n > 0 && (buf[n - 1] == '\n' || buf[n - 1] == '\r')) buf[--n] = '\0';
        handle_ipc_line(buf, cfd);
    }
    close(cfd);
    return G_SOURCE_CONTINUE;
}

static bool start_ipc_server(void) {
    get_socket_path(g_app.sock_path, sizeof(g_app.sock_path));
    unlink(g_app.sock_path);

    int fd = socket(AF_UNIX, SOCK_STREAM, 0);
    if (fd < 0) return false;

    int flags = fcntl(fd, F_GETFL, 0);
    if (flags >= 0) fcntl(fd, F_SETFL, flags | O_NONBLOCK);

    struct sockaddr_un addr;
    memset(&addr, 0, sizeof(addr));
    addr.sun_family = AF_UNIX;
    snprintf(addr.sun_path, sizeof(addr.sun_path), "%s", g_app.sock_path);

    if (bind(fd, (struct sockaddr *)&addr, sizeof(addr)) < 0 || listen(fd, 8) < 0) {
        close(fd);
        return false;
    }

    g_app.ipc_fd = fd;
    GIOChannel *ch = g_io_channel_unix_new(fd);
    g_app.ipc_watch_id = g_io_add_watch(ch, G_IO_IN, on_ipc_readable, NULL);
    g_io_channel_unref(ch);
    return true;
}

static void stop_ipc_server(void) {
    if (g_app.ipc_watch_id) {
        g_source_remove(g_app.ipc_watch_id);
        g_app.ipc_watch_id = 0;
    }
    if (g_app.ipc_fd >= 0) {
        close(g_app.ipc_fd);
        g_app.ipc_fd = -1;
    }
    if (g_app.sock_path[0]) {
        unlink(g_app.sock_path);
    }
}

/* ============================================================================
 * Hotplug & Signals
 * ============================================================================ */

static void on_monitors_changed(GdkDisplay *display, GdkMonitor *monitor, gpointer user_data) {
    (void)display; (void)monitor; (void)user_data;
    refresh_display_and_render(false);
}

static void on_signal(int sig) {
    (void)sig;
    g_idle_add((GSourceFunc)quit_app, NULL);
}

static void quit_app(void) {
    stop_flicker_timer();
    if (g_app.topmost_timer_id) {
        g_source_remove(g_app.topmost_timer_id);
        g_app.topmost_timer_id = 0;
    }
#ifdef HAVE_X11
    teardown_x11_hotkeys();
#endif
    destroy_overlay_window();
    free_damage_frames();
    stop_ipc_server();
    gtk_main_quit();
}

/* ============================================================================
 * CLI & Entry Point
 * ============================================================================ */

static void print_usage(void) {
    printf(
        "ScreenCrag — Realistic broken laptop LCD overlay simulator (Linux)\n\n"
        "Usage:\n"
        "  screencrag                        Start overlay (or toggle ON/OFF if running)\n"
        "  screencrag --toggle               Toggle overlay ON/OFF (starts if not running)\n"
        "  screencrag --on | --off           Explicitly turn overlay ON or OFF\n"
        "  screencrag --mode <preset>        Set preset (Subtle, Natural, Purple, Severe, CrushedCorner, Wrecked, 0-5)\n"
        "  screencrag --next-mode            Cycle to the next severity preset\n"
        "  screencrag --flicker <on|off|toggle>  Control subtle hardware flicker\n"
        "  screencrag --monitor <name|auto>  Target specific display (default: auto internal laptop panel only)\n"
        "  screencrag --status               Query running daemon status\n"
        "  screencrag --stop                 Stop background ScreenCrag process\n"
        "  screencrag --preview <out.png> [mode]  Render 1920x1080 preview PNG and exit\n"
        "  screencrag --help                 Show this help\n"
    );
}

int main(int argc, char **argv) {
    memset(&g_app, 0, sizeof(g_app));
    g_app.ipc_fd = -1;
    srand((unsigned)time(NULL) ^ (unsigned)getpid());

    /* Parse CLI arguments before GTK init so --preview and IPC commands work headless */
    bool arg_toggle = false;
    bool arg_stop = false;
    bool arg_on = false;
    bool arg_off = false;
    bool arg_next_mode = false;
    bool arg_status = false;
    const char *arg_mode = NULL;
    const char *arg_flicker = NULL;
    const char *arg_monitor = NULL;

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--help") == 0 || strcmp(argv[i], "-h") == 0) {
            print_usage();
            return 0;
        } else if (strcmp(argv[i], "--preview") == 0) {
            if (i + 1 >= argc) {
                fprintf(stderr, "Usage: screencrag --preview <out.png> [mode]\n");
                return 1;
            }
            const char *out_path = argv[++i];
            sc_damage_mode_t mode = SC_MODE_NATURAL;
            if (i + 1 < argc && argv[i + 1][0] != '-') {
                sc_mode_parse(argv[++i], &mode);
            }
            const int w = 1920, h = 1080;
            uint8_t *img = (uint8_t *)malloc((size_t)w * (size_t)h * 4);
            if (!img) return 1;
            sc_render_preview_composite(img, w, h, mode);
            int rc = sc_write_bgra_png(out_path, img, w, h);
            free(img);
            if (rc != 0) {
                fprintf(stderr, "Failed to write preview PNG: %s\n", out_path);
                return 1;
            }
            printf("Wrote %s (%s)\n", out_path, sc_mode_display_name(mode));
            return 0;
        } else if (strcmp(argv[i], "--toggle") == 0) {
            arg_toggle = true;
        } else if (strcmp(argv[i], "--stop") == 0) {
            arg_stop = true;
        } else if (strcmp(argv[i], "--on") == 0) {
            arg_on = true;
        } else if (strcmp(argv[i], "--off") == 0) {
            arg_off = true;
        } else if (strcmp(argv[i], "--next-mode") == 0) {
            arg_next_mode = true;
        } else if (strcmp(argv[i], "--status") == 0) {
            arg_status = true;
        } else if (strcmp(argv[i], "--mode") == 0 && i + 1 < argc) {
            arg_mode = argv[++i];
        } else if (strcmp(argv[i], "--flicker") == 0 && i + 1 < argc) {
            arg_flicker = argv[++i];
        } else if (strcmp(argv[i], "--monitor") == 0 && i + 1 < argc) {
            arg_monitor = argv[++i];
        }
    }

    /* Check if an instance is already running via IPC */
    char resp[256] = {0};
    if (arg_stop) {
        if (send_ipc_command("stop", resp, sizeof(resp)) == 0) {
            fputs(resp, stdout);
        }
        return 0;
    }
    if (arg_status) {
        if (send_ipc_command("status", resp, sizeof(resp)) == 0) {
            fputs(resp, stdout);
            return 0;
        }
        printf("State=STOPPED\n");
        return 1;
    }
    if (arg_next_mode && send_ipc_command("next-mode", resp, sizeof(resp)) == 0) {
        fputs(resp, stdout);
        return 0;
    }
    if (arg_mode) {
        char cmd[128];
        snprintf(cmd, sizeof(cmd), "mode %s", arg_mode);
        if (send_ipc_command(cmd, resp, sizeof(resp)) == 0) {
            fputs(resp, stdout);
            return 0;
        }
    }
    if (arg_flicker) {
        char cmd[128];
        snprintf(cmd, sizeof(cmd), "flicker %s", arg_flicker);
        if (send_ipc_command(cmd, resp, sizeof(resp)) == 0) {
            fputs(resp, stdout);
            return 0;
        }
    }
    if (arg_on && send_ipc_command("on", resp, sizeof(resp)) == 0) {
        fputs(resp, stdout);
        return 0;
    }
    if (arg_off && send_ipc_command("off", resp, sizeof(resp)) == 0) {
        fputs(resp, stdout);
        return 0;
    }
    if ((arg_toggle || argc == 1) && send_ipc_command("toggle", resp, sizeof(resp)) == 0) {
        fputs(resp, stdout);
        return 0;
    }

    /* Load persisted settings and apply startup CLI overrides */
    sc_settings_load(&g_app.settings);
    if (arg_mode) {
        sc_damage_mode_t m;
        if (sc_mode_parse(arg_mode, &m)) {
            g_app.settings.mode = m;
            sc_settings_save(&g_app.settings);
        }
    }
    if (arg_flicker) {
        if (strcasecmp(arg_flicker, "on") == 0) g_app.settings.flicker_enabled = true;
        else if (strcasecmp(arg_flicker, "off") == 0) g_app.settings.flicker_enabled = false;
        sc_settings_save(&g_app.settings);
    }
    if (arg_monitor) {
        if (strcasecmp(arg_monitor, "auto") == 0) g_app.settings.monitor_override[0] = '\0';
        else snprintf(g_app.settings.monitor_override, sizeof(g_app.settings.monitor_override), "%s", arg_monitor);
    }

    g_app.effect_enabled = !arg_off;

    gtk_init(&argc, &argv);

    if (!start_ipc_server()) {
        fprintf(stderr, "ScreenCrag: warning: could not bind IPC socket %s\n", g_app.sock_path);
    }

    signal(SIGINT, on_signal);
    signal(SIGTERM, on_signal);

    setup_tray();
#ifdef HAVE_X11
    setup_x11_hotkeys();
#endif

    GdkDisplay *display = gdk_display_get_default();
    g_signal_connect(display, "monitor-added", G_CALLBACK(on_monitors_changed), NULL);
    g_signal_connect(display, "monitor-removed", G_CALLBACK(on_monitors_changed), NULL);

    refresh_display_and_render(true);
    if (g_app.effect_enabled) {
        schedule_next_flicker();
    }
    g_app.topmost_timer_id = g_timeout_add(2500, on_topmost_tick, NULL);

    if (!g_app.target_monitor) {
        fprintf(stderr, "ScreenCrag: no internal laptop panel (eDP/LVDS/DSI) detected. Use --monitor <name|0|primary> to target a specific display.\n");
    }

    gtk_main();
    return 0;
}
