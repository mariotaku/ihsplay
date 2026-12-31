#pragma once

#include "stream_manager.h"
#include "stream_media.h"
#include "stream_evmouse.h"

#include "array_list.h"

typedef enum stream_manager_state_t {
    STREAM_MANAGER_STATE_IDLE,
    STREAM_MANAGER_STATE_CONNECTING,
    STREAM_MANAGER_STATE_STREAMING,
    STREAM_MANAGER_STATE_DISCONNECTING,
} stream_manager_state_t;

#define STREAM_MANAGER_MAX_FINGERS 10

/* A finger the host knows is down */
typedef struct stream_finger_t {
    SDL_FingerID id;
    float x, y;
} stream_finger_t;

struct stream_manager_t {
    app_t *app;
    array_list_t *listeners;

    /* Changed in the session's thread, too */
    _Atomic stream_manager_state_t state;

    stream_media_session_t *media;
    stream_evmouse_t *evmouse;
    IHS_Session *session;
    SDL_TimerID back_timer;
    int back_counter;
    bool overlay_opened;
    bool requested_disconnect;

    int viewport_width, viewport_height;
    int capture_width, capture_height;
    int overlay_height;

    /* Only used in the main thread */
    stream_finger_t fingers[STREAM_MANAGER_MAX_FINGERS];
    int finger_count;
};
