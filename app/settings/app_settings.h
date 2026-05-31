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
} app_settings_t;

void app_settings_init(app_settings_t *settings, const os_info_t *os_info);

void app_settings_deinit(app_settings_t *settings);