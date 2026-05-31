#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "array_list.h"

typedef struct os_info_t os_info_t;

typedef struct app_settings_t {
    bool enable_input;
    bool relmouse;
    /** Read raw mouse input from /dev/input (webOS only). Off by default. */
    bool evmouse;
    /** The pointer references to modules */
    const char *audio_driver;
    /** The pointer references to modules */
    const char *video_driver;
    /**
     * Maximum video resolution the client requests from the host when starting
     * a session. The host honors this as an upper bound — it may stream lower
     * if its own capture/encode pipeline can't keep up. Defaults to 1920x1080.
     */
    int requested_width;
    int requested_height;
    array_list_t modules;
    uint64_t selected_client_id;

    /**
     * Path to the directory holding the ini file. Owned by app_settings_t,
     * freed in app_settings_deinit. Set by app_settings_init to whatever
     * conf_dir the caller passed (typically SDL_GetPrefPath); NULL means no
     * persistence (read/save become no-ops).
     */
    char *conf_dir;
    /** Owned. Computed from conf_dir + IHSPLAY_INI_NAME. */
    char *ini_path;
} app_settings_t;

#define IHSPLAY_INI_NAME "ihsplay.ini"

/**
 * Initialize `settings` to defaults. `conf_dir` is duplicated; the caller
 * may free its own copy. Pass NULL to skip persistence wiring entirely.
 */
void app_settings_init(app_settings_t *settings, const os_info_t *os_info, const char *conf_dir);

void app_settings_deinit(app_settings_t *settings);

/**
 * Read `settings` from the ini file at `settings->ini_path`. No-op if the
 * file is missing or conf_dir wasn't supplied at init. Fields not present in
 * the file keep their pre-call values (typically the defaults from
 * app_settings_init). Returns true if the file was found and parsed; false
 * on missing/unreadable file.
 */
bool app_settings_load(app_settings_t *settings);

/**
 * Write `settings` to the ini file at `settings->ini_path`. No-op if no
 * conf_dir. Returns true on a clean fclose; false otherwise (caller can
 * decide whether to surface the error).
 */
bool app_settings_save(const app_settings_t *settings);