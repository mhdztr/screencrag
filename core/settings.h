#ifndef SCREENCRAG_SETTINGS_H
#define SCREENCRAG_SETTINGS_H

#include "damage_renderer.h"
#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    sc_damage_mode_t mode;
    bool flicker_enabled;
    bool cursor_under_enabled;
    char monitor_override[64];
} sc_settings_t;

void sc_settings_default(sc_settings_t *s);
void sc_settings_get_path(char *out_path, size_t out_len);
void sc_settings_load(sc_settings_t *s);
void sc_settings_save(const sc_settings_t *s);

#ifdef __cplusplus
}
#endif

#endif /* SCREENCRAG_SETTINGS_H */
