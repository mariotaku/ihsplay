#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <errno.h>

#include <ini.h>
#include "ini_writer.h"

#include "app_settings.h"

#include "ss4s_modules.h"

#include "array_list.h"
#include "os_info.h"
#include "logging.h"

#define INI_FULL_MATCH(s, n) (strcmp(section, (s)) == 0 && strcmp(name, (n)) == 0)
#define INI_NAME_MATCH(n) (strcmp(name, (n)) == 0)
#define INI_IS_TRUE(v) (strcmp("true", (v)) == 0)

static char *path_join(const char *dir, const char *file);

static void apply_module_preferences(app_settings_t *settings,
                                     const char *audio_pref, const char *video_pref);

void app_settings_init(app_settings_t *settings, const os_info_t *os_info, const char *conf_dir) {
    memset(settings, 0, sizeof(app_settings_t));
    int err;
    if ((err = SS4S_ModulesList(&settings->modules, os_info)) != 0) {
        commons_log_error("SS4S", "Can't load modules list: %s", strerror(err));
    }
    settings->enable_input = true;
    settings->relmouse = true;
    settings->evmouse = false;
    settings->requested_width = 1920;
    settings->requested_height = 1080;

    /* Initial driver selection — auto-pick the highest-weighted modules. The
     * load step below may override this with whatever ID the user picked last
     * time, falling back here if the saved ID is no longer available. */
    apply_module_preferences(settings, NULL, NULL);

    if (conf_dir != NULL) {
        settings->conf_dir = strdup(conf_dir);
        settings->ini_path = path_join(conf_dir, IHSPLAY_INI_NAME);
    }
}

void app_settings_deinit(app_settings_t *settings) {
    free(settings->conf_dir);
    free(settings->ini_path);
    SS4S_ModulesListClear(&settings->modules);
}

/* INI parser state: collects raw driver ID strings while reading so we can
 * resolve them against `settings->modules` once after parsing. The strdup'd
 * strings are freed in app_settings_load before returning. */
typedef struct ini_load_state_t {
    app_settings_t *settings;
    char *audio_driver;
    char *video_driver;
} ini_load_state_t;

static int load_handler(void *user, const char *section, const char *name, const char *value) {
    ini_load_state_t *state = user;
    app_settings_t *s = state->settings;
    if (INI_NAME_MATCH("enable_input")) {
        s->enable_input = INI_IS_TRUE(value);
    } else if (INI_NAME_MATCH("relmouse")) {
        s->relmouse = INI_IS_TRUE(value);
    } else if (INI_NAME_MATCH("evmouse")) {
        s->evmouse = INI_IS_TRUE(value);
    } else if (INI_FULL_MATCH("streaming", "width")) {
        s->requested_width = (int) strtol(value, NULL, 10);
    } else if (INI_FULL_MATCH("streaming", "height")) {
        s->requested_height = (int) strtol(value, NULL, 10);
    } else if (INI_FULL_MATCH("video", "decoder")) {
        free(state->video_driver);
        state->video_driver = strdup(value);
    } else if (INI_FULL_MATCH("audio", "backend")) {
        free(state->audio_driver);
        state->audio_driver = strdup(value);
    } else if (INI_FULL_MATCH("client", "selected_id")) {
        /* Hex-formatted by app_settings_save; strtoull tolerates a 0x prefix
         * and the empty string (returns 0, which is the "no selection"
         * sentinel — same as the calloc default). */
        s->selected_client_id = (uint64_t) strtoull(value, NULL, 16);
    }
    return 1;
}

bool app_settings_load(app_settings_t *settings) {
    if (settings->ini_path == NULL) {
        return false;
    }
    ini_load_state_t state = {.settings = settings, .audio_driver = NULL, .video_driver = NULL};
    int rc = ini_parse(settings->ini_path, load_handler, &state);
    if (state.audio_driver != NULL || state.video_driver != NULL) {
        /* Re-run module selection with the saved IDs as preferences. If a
         * saved ID no longer matches any module (e.g., the user uninstalled
         * a driver), SS4S_ModulesSelect falls back to the auto-pick. */
        apply_module_preferences(settings, state.audio_driver, state.video_driver);
    }
    free(state.audio_driver);
    free(state.video_driver);
    if (rc < 0) {
        /* -1 from inih means the file could not be opened (missing or
         * unreadable). That's not an error on first run — defaults stand. */
        return false;
    }
    return true;
}

bool app_settings_save(const app_settings_t *settings) {
    if (settings->ini_path == NULL) {
        return false;
    }
    FILE *fp = fopen(settings->ini_path, "w");
    if (fp == NULL) {
        commons_log_warn("Settings", "Can't open %s for write: %s", settings->ini_path, strerror(errno));
        return false;
    }
    ini_write_section(fp, "streaming");
    ini_write_int(fp, "width", settings->requested_width);
    ini_write_int(fp, "height", settings->requested_height);

    ini_write_section(fp, "video");
    if (settings->video_driver != NULL) {
        ini_write_string(fp, "decoder", settings->video_driver);
    }

    ini_write_section(fp, "audio");
    if (settings->audio_driver != NULL) {
        ini_write_string(fp, "backend", settings->audio_driver);
    }

    ini_write_section(fp, "input");
    ini_write_bool(fp, "enable_input", settings->enable_input);
    ini_write_bool(fp, "relmouse", settings->relmouse);
    ini_write_bool(fp, "evmouse", settings->evmouse);

    /* Skip the [client] section when no host has been picked yet — keeps a
     * fresh-install ini tidy. The loader's strtoull default of 0 round-trips
     * with the calloc'd default, so this is a pure cosmetic. */
    if (settings->selected_client_id != 0) {
        char buf[32];
        snprintf(buf, sizeof(buf), "%016llx", (unsigned long long) settings->selected_client_id);
        ini_write_section(fp, "client");
        ini_write_string(fp, "selected_id", buf);
    }

    return fclose(fp) == 0;
}

static void apply_module_preferences(app_settings_t *settings,
                                     const char *audio_pref, const char *video_pref) {
    SS4S_ModulePreferences preferences = {.audio_module = audio_pref, .video_module = video_pref};
    SS4S_ModuleSelection selection = {.audio_module = NULL, .video_module = NULL};
    SS4S_ModulesSelect(&settings->modules, &preferences, &selection, true);
    settings->video_driver = SS4S_ModuleInfoGetId(selection.video_module);
    settings->audio_driver = SS4S_ModuleInfoGetId(selection.audio_module);
}

/* Tiny portable join — moonlight uses commons util/path which ihsplay doesn't
 * link. POSIX path semantics are enough here (Windows is not a target). */
static char *path_join(const char *dir, const char *file) {
    size_t dlen = strlen(dir);
    bool needs_sep = dlen > 0 && dir[dlen - 1] != '/';
    size_t total = dlen + (needs_sep ? 1 : 0) + strlen(file) + 1;
    char *out = malloc(total);
    if (out == NULL) {
        return NULL;
    }
    if (needs_sep) {
        snprintf(out, total, "%s/%s", dir, file);
    } else {
        snprintf(out, total, "%s%s", dir, file);
    }
    return out;
}

