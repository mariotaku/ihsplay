#pragma once

#include <stdbool.h>

#include <SDL_thread.h>
#include "stream_manager.h"

typedef struct session_evmouse_t {
    stream_manager_t *manager;
    SDL_mutex *lock;
    SDL_Thread *thread;
    struct evmouse_t *dev;
    /* Set by session_evmouse_interrupt under lock. Bridges the gap where
     * interrupt is raised before the worker has even opened a commons evmouse_t
     * instance — there is no `dev` yet to call evmouse_interrupt on. The worker
     * snapshots this flag immediately after publishing `dev` and, if raised,
     * skips evmouse_listen so it does not block on a device that is about to
     * be torn down. */
    bool interrupted;
} stream_evmouse_t;

stream_evmouse_t *session_evmouse_create(stream_manager_t *manager);

void session_evmouse_destroy(stream_evmouse_t *mouse);

void session_evmouse_interrupt(stream_evmouse_t *mouse);