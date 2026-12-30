#include "stream_evmouse.h"
#include "evmouse.h"
#include "stream_input.h"
#include "stream_manager_internal.h"
#include "app.h"
#include <errno.h>

#include "logging.h"

static void mouse_listener(const evmouse_event_t *event, void *userdata);

static int mouse_worker(stream_evmouse_t *mouse);

stream_evmouse_t *session_evmouse_create(stream_manager_t *manager) {
    stream_evmouse_t *mouse = calloc(1, sizeof(stream_evmouse_t));
    if (mouse == NULL) {
        return NULL;
    }
    mouse->manager = manager;
    mouse->lock = SDL_CreateMutex();
    if (mouse->lock == NULL) {
        commons_log_error("Session", "SDL_CreateMutex failed: %s", SDL_GetError());
        free(mouse);
        return NULL;
    }
    mouse->thread = SDL_CreateThread((SDL_ThreadFunction) mouse_worker, "sessinput", mouse);
    if (mouse->thread == NULL) {
        commons_log_error("Session", "SDL_CreateThread failed: %s", SDL_GetError());
        SDL_DestroyMutex(mouse->lock);
        free(mouse);
        return NULL;
    }
    return mouse;
}

void session_evmouse_destroy(stream_evmouse_t *mouse) {
    if (mouse->thread != NULL) {
        SDL_WaitThread(mouse->thread, NULL);
        mouse->thread = NULL;
    }
    SDL_DestroyMutex(mouse->lock);
    free(mouse);
}

void session_evmouse_interrupt(stream_evmouse_t *mouse) {
    SDL_LockMutex(mouse->lock);
    mouse->interrupted = true;
    if (mouse->dev != NULL) {
        evmouse_interrupt(mouse->dev);
    }
    SDL_UnlockMutex(mouse->lock);
}

static int mouse_worker(stream_evmouse_t *mouse) {
    evmouse_t *dev = evmouse_open_default();
    if (dev == NULL) {
        commons_log_warn("Session", "No mouse device available");
        return ENODEV;
    }
    bool skip_listen;
    SDL_LockMutex(mouse->lock);
    mouse->dev = dev;
    skip_listen = mouse->interrupted;
    SDL_UnlockMutex(mouse->lock);
    commons_log_info("Session", "EvMouse opened");
    if (!skip_listen) {
        evmouse_listen(dev, mouse_listener, mouse);
    }
    SDL_LockMutex(mouse->lock);
    mouse->dev = NULL;
    SDL_UnlockMutex(mouse->lock);
    evmouse_close(dev);
    commons_log_info("Session", "EvMouse closed");
    return 0;
}

static void mouse_listener(const evmouse_event_t *event, void *userdata) {
    stream_evmouse_t *mouse = userdata;
    stream_manager_t *manager = mouse->manager;
    /* Motion events from /dev/input carry xrel/yrel only — event.motion.x/y
     * are zero. The shared SDL handler's absolute-positioning branch would
     * report (0,0) every frame in that case, so send relative motion directly
     * here and only route non-motion events through the shared handler. */
    if (event->type == SDL_MOUSEMOTION) {
        if (!manager->app->settings->enable_input) {
            return;
        }
        IHS_Session *session = manager->session;
        if (session == NULL) {
            return;
        }
        IHS_SessionSendMouseMotionRelative(session, IHS_InputTimestampNow(), event->motion.xrel,
                                           event->motion.yrel);
    } else {
        stream_input_handle_mouse_event(manager, (const SDL_Event *) event);
    }
}