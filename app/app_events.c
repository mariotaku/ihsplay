#include "app.h"

#include <lvgl.h>

#include "config.h"

#include "ui/app_ui.h"

#include "backend/stream_manager.h"

#include "logging.h"

typedef struct bus_blocking_action_t {
    app_run_action_fn action;

    void *data;
    SDL_mutex *mutex;
    SDL_cond *cond;
    bool done;
} bus_action_sync_t;

static void invoke_action_sync(app_t *app, void *data);

void app_process_events(app_t *app) {
    SDL_Event event;
    while (SDL_PollEvent(&event)) {
        switch (event.type) {
            case SDL_KEYUP:
            case SDL_KEYDOWN:
            case SDL_MOUSEMOTION:
            case SDL_MOUSEBUTTONDOWN:
            case SDL_MOUSEBUTTONUP:
            case SDL_MOUSEWHEEL:
            case SDL_FINGERDOWN:
            case SDL_FINGERUP:
            case SDL_FINGERMOTION:
            case SDL_CONTROLLERAXISMOTION:
            case SDL_CONTROLLERBUTTONDOWN:
            case SDL_CONTROLLERBUTTONUP:
            case SDL_CONTROLLERDEVICEADDED:
            case SDL_CONTROLLERDEVICEREMOVED: {
                bool intercept_by_stream = stream_manager_intercept_event(app->stream_manager, &event);
                if (!intercept_by_stream) {
                    app_sdl_input_event(app, &event);
                }
                stream_manager_handle_event(app->stream_manager, &event);
                break;
            }
            case SDL_APP_WILLENTERBACKGROUND: {
#if IHSPLAY_FEATURE_FORCE_FULLSCREEN
                stream_manager_stop_active(app->stream_manager);
#endif
                break;
            }
            case SDL_APP_DIDENTERFOREGROUND: {
                lv_obj_invalidate(lv_scr_act());
                break;
            }
            case SDL_QUIT: {
                app_quit(app);
                break;
            }
            case APP_RUN_ON_MAIN: {
                void (*action)(app_t *, void *) = event.user.data1;
                void *data = event.user.data2;
                action(app, data);
                break;
            }
            default: {
                if (event.type > APP_UI_EVENT_BEGIN && event.type < APP_UI_EVENT_LAST) {
                    app_ui_event_data_t data = {.data1 = event.user.data1, .data2 = event.user.data2};
                    if (!app_ui_dispatch_event(app->ui, event.type, &data)) {
                        commons_log_debug("UI", "Unhandled UI event 0x%x", event.type);
                    }
                }
                break;
            }
        }
    }
}

void app_post_event(app_t *app, app_event_type_t type, void *data1, void *data2) {
    (void) app;
    SDL_Event event;
    event.user.type = type;
    event.user.data1 = data1;
    event.user.data2 = data2;
    SDL_PushEvent(&event);
}

void app_run_on_main(app_t *app, app_run_action_fn action, void *data) {
    (void) app;
    app_post_event(app, APP_RUN_ON_MAIN, action, data);
}

void app_run_on_main_sync(app_t *app, app_run_action_fn action, void *data) {
    bus_action_sync_t sync = {
            .action = action,
            .data = data,
            .mutex = SDL_CreateMutex(),
            .cond = SDL_CreateCond(),
            .done = false,
    };
    app_run_on_main(app, invoke_action_sync, &sync);
    SDL_LockMutex(sync.mutex);
    while (!sync.done) {
        SDL_CondWait(sync.cond, sync.mutex);
    }
    SDL_UnlockMutex(sync.mutex);
    SDL_DestroyMutex(sync.mutex);
    SDL_DestroyCond(sync.cond);
}

static void invoke_action_sync(app_t *app, void *data) {
    (void) app;
    bus_action_sync_t *sync = data;
    SDL_LockMutex(sync->mutex);
    sync->action(app, sync->data);
    sync->done = true;
    SDL_CondSignal(sync->cond);
    SDL_UnlockMutex(sync->mutex);
}