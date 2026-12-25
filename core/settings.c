#include "settings.h"

#include <ctype.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

static void mkdir_p(const char *path) {
    char tmp[512];
    snprintf(tmp, sizeof(tmp), "%s", path);
    size_t len = strlen(tmp);
    if (len == 0) return;
    if (tmp[len - 1] == '/') tmp[len - 1] = '\0';
    for (char *p = tmp + 1; *p; p++) {
        if (*p == '/') {
            *p = '\0';
            mkdir(tmp, 0755);
            *p = '/';
        }
    }
    mkdir(tmp, 0755);
}

static char *trim_ws(char *s) {
    while (*s && isspace((unsigned char)*s)) s++;
    size_t len = strlen(s);
    while (len > 0 && isspace((unsigned char)s[len - 1])) {
        s[--len] = '\0';
    }
    return s;
}

static bool streq_ci_local(const char *a, const char *b) {
    while (*a && *b) {
        if (tolower((unsigned char)*a) != tolower((unsigned char)*b)) return false;
        a++;
        b++;
    }
    return *a == '\0' && *b == '\0';
}

void sc_settings_default(sc_settings_t *s) {
    if (!s) return;
    s->mode = SC_MODE_NATURAL;
    s->flicker_enabled = true;
    s->cursor_under_enabled = true;
    s->monitor_override[0] = '\0';
}

void sc_settings_get_path(char *out_path, size_t out_len) {
    if (!out_path || out_len == 0) return;
#ifdef __APPLE__
    const char *home = getenv("HOME");
    if (home && *home) {
        snprintf(out_path, out_len, "%s/Library/Application Support/ScreenCrag/settings.ini", home);
        return;
    }
#else
    const char *xdg = getenv("XDG_CONFIG_HOME");
    if (xdg && *xdg) {
        snprintf(out_path, out_len, "%s/screencrag/settings.ini", xdg);
        return;
    }
    const char *home = getenv("HOME");
    if (home && *home) {
        snprintf(out_path, out_len, "%s/.config/screencrag/settings.ini", home);
        return;
    }
#endif
    snprintf(out_path, out_len, "settings.ini");
}

void sc_settings_load(sc_settings_t *s) {
    sc_settings_default(s);
    char path[512];
    sc_settings_get_path(path, sizeof(path));

    FILE *f = fopen(path, "r");
    if (!f) {
        /* Fallback to local ./settings.ini if present */
        f = fopen("settings.ini", "r");
        if (!f) return;
    }

    char line[256];
    while (fgets(line, sizeof(line), f)) {
        char *p = trim_ws(line);
        if (*p == '\0' || *p == '#') continue;
        char *eq = strchr(p, '=');
        if (!eq) continue;
        *eq = '\0';
        char *key = trim_ws(p);
        char *val = trim_ws(eq + 1);

        if (streq_ci_local(key, "Mode")) {
            sc_damage_mode_t m;
            if (sc_mode_parse(val, &m)) s->mode = m;
        } else if (streq_ci_local(key, "Flicker")) {
            if (streq_ci_local(val, "true") || strcmp(val, "1") == 0) s->flicker_enabled = true;
            else if (streq_ci_local(val, "false") || strcmp(val, "0") == 0) s->flicker_enabled = false;
        } else if (streq_ci_local(key, "CursorUnder")) {
            if (streq_ci_local(val, "true") || strcmp(val, "1") == 0) s->cursor_under_enabled = true;
            else if (streq_ci_local(val, "false") || strcmp(val, "0") == 0) s->cursor_under_enabled = false;
        } else if (streq_ci_local(key, "Monitor")) {
            snprintf(s->monitor_override, sizeof(s->monitor_override), "%s", val);
        }
    }
    fclose(f);
}

void sc_settings_save(const sc_settings_t *s) {
    if (!s) return;
    char path[512];
    sc_settings_get_path(path, sizeof(path));

    char dir[512];
    snprintf(dir, sizeof(dir), "%s", path);
    char *slash = strrchr(dir, '/');
    if (slash) {
        *slash = '\0';
        mkdir_p(dir);
    }

    FILE *f = fopen(path, "w");
    if (!f) return;
    fprintf(f, "# ScreenCrag user preferences\n");
    fprintf(f, "Mode=%s\n", sc_mode_key_name(s->mode));
    fprintf(f, "Flicker=%s\n", s->flicker_enabled ? "True" : "False");
    fprintf(f, "CursorUnder=%s\n", s->cursor_under_enabled ? "True" : "False");
    if (s->monitor_override[0] != '\0') {
        fprintf(f, "Monitor=%s\n", s->monitor_override);
    }
    fclose(f);
}
