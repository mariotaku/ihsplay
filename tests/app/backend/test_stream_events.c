/* The checks are asserts, keep them in release builds */
#undef NDEBUG

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>

#include "app.h"
#include "backend/host_manager.h"
#include "backend/input_manager.h"
#include "backend/stream_manager.h"
#include "backend/stream/stream_manager_internal.h"
#include "backend/stream/stream_media.h"
#include "lvgl/keypad.h"
#include "ui/app_ui.h"
#include "util/client_info.h"

/* How ihsplay_add_test marks a skipped test */
#define SKIPPED 127

#define TIMESTAMP 1234

static app_t *app;
static int session_placeholder, media_placeholder, display_placeholder;

static const IHS_StreamSessionCallbacks *callbacks;
static void *callbacks_context;
static const IHS_StreamInputCallbacks *input_callbacks;
static void *input_callbacks_context;
static SDL_Thread *session_thread;

static const IHS_HIDProviderSDLDeviceList *device_list;
static void *device_list_context;
/* What the host knows: the number of controllers in the last list it got */
static int host_controllers = -1;
static SDL_sem *list_sent;
static bool plugged_in, no_virtual_controller;

static IHS_StreamInputMouseWheelDirection wheel[8];
static int wheel_count;

static float motion_x, motion_y;
static int motion_count;

/** Handle events like the main loop, until the session's thread is done with its callback. */
static void run_until(const SDL_atomic_t *done) {
    for (Uint32 start = SDL_GetTicks(); !SDL_AtomicGet((SDL_atomic_t *) done);) {
        assert(SDL_GetTicks() - start < 10000);
        app_process_events(app);
        SDL_Delay(1);
    }
    /* What came with the last events */
    app_process_events(app);
    app_process_events(app);
}

static SDL_atomic_t connected, disconnected;

/** A controller is plugged in while the first list for the host is made. */
static void test_controller_while_connecting() {
    IHS_SessionInfo info;
    SDL_zero(info);
    assert(stream_manager_start_session(app->stream_manager, &info));
    run_until(&connected);
    if (no_virtual_controller) {
        return;
    }
    assert(plugged_in);
    assert(input_manager_sdl_gamepad_count(app->input_manager) > 0);
    assert(host_controllers == (int) input_manager_sdl_gamepad_count(app->input_manager));
}

static void push_wheel(int x, int y) {
    SDL_Event event;
    SDL_zero(event);
    event.wheel.type = SDL_MOUSEWHEEL;
    event.wheel.x = x;
    event.wheel.y = y;
    assert(SDL_PushEvent(&event) == 1);
}

static void test_wheel() {
    push_wheel(0, 1);
    push_wheel(0, -1);
    push_wheel(1, 0);
    push_wheel(-1, 0);
    app_process_events(app);
    assert(wheel_count == 4);
    assert(wheel[0] == IHS_MOUSE_WHEEL_UP);
    assert(wheel[1] == IHS_MOUSE_WHEEL_DOWN);
    assert(wheel[2] == IHS_MOUSE_WHEEL_RIGHT);
    assert(wheel[3] == IHS_MOUSE_WHEEL_LEFT);

    /* evmouse sends the wheel by itself */
    stream_evmouse_t evmouse;
    SDL_zero(evmouse);
    app->stream_manager->evmouse = &evmouse;
    push_wheel(0, 1);
    app_process_events(app);
    app->stream_manager->evmouse = NULL;
    assert(wheel_count == 4);
}

/** The host tells where its cursor is after each click. The next movement must reach it all the same. */
static void test_motion_after_cursor() {
    stream_manager_set_viewport_size(app->stream_manager, 1280, 720);
    stream_manager_set_capture_size(app->stream_manager, 1920, 1080);
    if (input_callbacks != NULL && input_callbacks->showCursor != NULL) {
        input_callbacks->showCursor((IHS_Session *) &session_placeholder, 0.5f, 0.5f, input_callbacks_context);
    }
    app_process_events(app);

    SDL_Event event;
    SDL_zero(event);
    event.motion.type = SDL_MOUSEMOTION;
    event.motion.x = 320;
    event.motion.y = 540;
    assert(SDL_PushEvent(&event) == 1);
    app_process_events(app);
    assert(motion_count == 1);
    assert(motion_x == 0.25f);
    assert(motion_y == 0.75f);
}

static Uint32 give_up(Uint32 interval, void *what) {
    (void) interval;
    fprintf(stderr, "Still not done: %s\n", (const char *) what);
    abort();
}

/** Close the app like main() does. */
static void quit_app(const char *when) {
    SDL_TimerID timer = SDL_AddTimer(10000, give_up, (void *) when);
    app_quit(app);
    app_process_events(app);
    app_destroy(app);
    SDL_RemoveTimer(timer);
    assert(SDL_AtomicGet(&disconnected));
    assert(session_thread == NULL);
}

static void test_quit_while_streaming() {
    assert(stream_manager_is_active(app->stream_manager));
    quit_app("quit while streaming");
}

static void test_quit_while_connecting(app_settings_t *settings) {
    SDL_AtomicSet(&connected, 0);
    SDL_AtomicSet(&disconnected, 0);
    app = app_create(settings, &display_placeholder);
    IHS_SessionInfo info;
    SDL_zero(info);
    assert(stream_manager_start_session(app->stream_manager, &info));
    quit_app("quit while connecting");
}

int main() {
    SDL_setenv("SDL_VIDEODRIVER", "dummy", 1);
    assert(SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMECONTROLLER) == 0);
    list_sent = SDL_CreateSemaphore(0);

    app_settings_t settings;
    SDL_zero(settings);
    settings.enable_input = true;
    app = app_create(&settings, &display_placeholder);

    test_controller_while_connecting();
    test_wheel();
    test_motion_after_cursor();
    test_quit_while_streaming();
    test_quit_while_connecting(&settings);

    SDL_DestroySemaphore(list_sent);
    SDL_Quit();
    return no_virtual_controller ? SKIPPED : 0;
}

/* Stand-in for ihslib. It calls back in a thread of its own, as a session does. */

IHS_Session *IHS_SessionCreate(const IHS_ClientConfig *clientConfig, const IHS_SessionInfo *sessionInfo) {
    (void) clientConfig;
    (void) sessionInfo;
    return (IHS_Session *) &session_placeholder;
}

void IHS_SessionSetSessionCallbacks(IHS_Session *session, const IHS_StreamSessionCallbacks *value, void *context) {
    (void) session;
    callbacks = value;
    callbacks_context = context;
}

void IHS_SessionSetInputCallbacks(IHS_Session *session, const IHS_StreamInputCallbacks *value, void *context) {
    (void) session;
    input_callbacks = value;
    input_callbacks_context = context;
}

static int connect_thread(void *session) {
    callbacks->connected(session, callbacks_context);
    SDL_AtomicSet(&connected, 1);
    return 0;
}

bool IHS_SessionConnect(IHS_Session *session) {
    session_thread = SDL_CreateThread(connect_thread, "connect", session);
    return session_thread != NULL;
}

static int disconnect_thread(void *connecting) {
    SDL_WaitThread(connecting, NULL);
    /* The host takes a while to answer */
    SDL_Delay(100);
    callbacks->disconnected((IHS_Session *) &session_placeholder, callbacks_context);
    callbacks->finalized((IHS_Session *) &session_placeholder, callbacks_context);
    SDL_AtomicSet(&disconnected, 1);
    return 0;
}

void IHS_SessionDisconnect(IHS_Session *session) {
    (void) session;
    session_thread = SDL_CreateThread(disconnect_thread, "disconnect", session_thread);
}

void IHS_SessionThreadedJoin(IHS_Session *session) {
    (void) session;
    SDL_WaitThread(session_thread, NULL);
    session_thread = NULL;
}

IHS_HIDProvider *IHS_HIDProviderSDLCreateUnmanaged(const IHS_HIDProviderSDLDeviceList *list, void *listContext) {
    device_list = list;
    device_list_context = listContext;
    return NULL;
}

bool IHS_SessionHIDNotifyDeviceChange(IHS_Session *session) {
    (void) session;
    int count = device_list->count(device_list_context);
    if (!plugged_in) {
        plugged_in = true;
        if (SDL_JoystickAttachVirtual(SDL_JOYSTICK_TYPE_GAMECONTROLLER, 6, 15, 0) < 0) {
            no_virtual_controller = true;
        } else if (SDL_ThreadID() != app->main_thread_id) {
            /* The main thread is quicker, and tells the host about the new controller first */
            SDL_SemWaitTimeout(list_sent, 5000);
        }
    }
    host_controllers = count;
    SDL_SemPost(list_sent);
    return true;
}

bool IHS_HIDHandleSDLEvent(IHS_Session *session, const SDL_Event *event) {
    if (event->type == SDL_CONTROLLERDEVICEADDED || event->type == SDL_CONTROLLERDEVICEREMOVED) {
        return IHS_SessionHIDNotifyDeviceChange(session);
    }
    return false;
}

uint32_t IHS_InputTimestampNow() {
    return TIMESTAMP;
}

bool IHS_SessionSendMouseWheel(IHS_Session *session, uint32_t timestamp,
                               IHS_StreamInputMouseWheelDirection direction) {
    assert(session == (IHS_Session *) &session_placeholder);
    assert(timestamp == TIMESTAMP);
    assert(wheel_count < 8);
    wheel[wheel_count++] = direction;
    return true;
}

bool IHS_SessionSendMouseMotion(IHS_Session *session, uint32_t timestamp, float x, float y, int dx, int dy) {
    assert(session == (IHS_Session *) &session_placeholder);
    assert(timestamp == TIMESTAMP);
    (void) dx;
    (void) dy;
    motion_x = x;
    motion_y = y;
    motion_count++;
    return true;
}

/* Needed to link, but of no interest here */

void IHS_SessionDestroy(IHS_Session *session) {
    (void) session;
}

const IHS_SessionInfo *IHS_SessionGetInfo(const IHS_Session *session) {
    (void) session;
    return NULL;
}

void IHS_SessionSetLogFunction(IHS_Session *session, IHS_LogFunction *logFunction) {
    (void) session;
    (void) logFunction;
}

void IHS_SessionSetAudioCallbacks(IHS_Session *session, const IHS_StreamAudioCallbacks *value, void *context) {
    (void) session;
    (void) value;
    (void) context;
}

void IHS_SessionSetVideoCallbacks(IHS_Session *session, const IHS_StreamVideoCallbacks *value, void *context) {
    (void) session;
    (void) value;
    (void) context;
}

void IHS_SessionHIDAddProvider(IHS_Session *session, IHS_HIDProvider *provider) {
    (void) session;
    (void) provider;
}

void IHS_HIDProviderSDLDestroy(IHS_HIDProvider *provider) {
    (void) provider;
}

bool IHS_HIDResetSDLGameControllers(IHS_Session *session) {
    (void) session;
    return true;
}

bool IHS_SessionSendKeyDown(IHS_Session *session, uint32_t timestamp, uint32_t scancode) {
    (void) session;
    (void) timestamp;
    (void) scancode;
    return true;
}

bool IHS_SessionSendKeyUp(IHS_Session *session, uint32_t timestamp, uint32_t scancode) {
    (void) session;
    (void) timestamp;
    (void) scancode;
    return true;
}

bool IHS_SessionSendMouseDown(IHS_Session *session, uint32_t timestamp, IHS_StreamInputMouseButton button) {
    (void) session;
    (void) timestamp;
    (void) button;
    return true;
}

bool IHS_SessionSendMouseUp(IHS_Session *session, uint32_t timestamp, IHS_StreamInputMouseButton button) {
    (void) session;
    (void) timestamp;
    (void) button;
    return true;
}

bool IHS_SessionSendMouseMotionRelative(IHS_Session *session, uint32_t timestamp, int dx, int dy) {
    (void) session;
    (void) timestamp;
    (void) dx;
    (void) dy;
    return true;
}

stream_media_session_t *stream_media_create(stream_manager_t *manager) {
    (void) manager;
    return (stream_media_session_t *) &media_placeholder;
}

void stream_media_destroy(stream_media_session_t *media) {
    (void) media;
}

void stream_media_set_viewport_size(stream_media_session_t *media_session, int width, int height) {
    (void) media_session;
    (void) width;
    (void) height;
}

void stream_media_set_overlay_height(stream_media_session_t *media_session, int height) {
    (void) media_session;
    (void) height;
}

void stream_media_set_overlay_shown(stream_media_session_t *media_session, bool overlay) {
    (void) media_session;
    (void) overlay;
}

bool stream_media_supports_hevc(stream_media_session_t *media_session) {
    (void) media_session;
    return false;
}

const IHS_StreamAudioCallbacks *stream_media_audio_callbacks() {
    return NULL;
}

const IHS_StreamVideoCallbacks *stream_media_video_callbacks() {
    return NULL;
}

stream_evmouse_t *session_evmouse_create(stream_manager_t *manager) {
    (void) manager;
    return NULL;
}

void session_evmouse_destroy(stream_evmouse_t *mouse) {
    (void) mouse;
}

void session_evmouse_interrupt(stream_evmouse_t *mouse) {
    (void) mouse;
}

bool client_info_load(client_info_t *value) {
    (void) value;
    return true;
}

void client_info_clear(client_info_t *value) {
    (void) value;
}

host_manager_t *host_manager_create(app_t *value) {
    (void) value;
    return NULL;
}

void host_manager_destroy(host_manager_t *manager) {
    (void) manager;
}

app_ui_t *app_ui_create(app_t *value, lv_disp_t *disp) {
    (void) value;
    (void) disp;
    return NULL;
}

void app_ui_created(app_ui_t *ui) {
    (void) ui;
}

void app_ui_destroy(app_ui_t *ui) {
    (void) ui;
}

void app_ihs_log(IHS_LogLevel level, const char *tag, const char *message) {
    (void) level;
    (void) tag;
    (void) message;
}

bool app_ui_dispatch_event(app_ui_t *ui, app_event_type_t type, app_ui_event_data_t *data) {
    (void) ui;
    (void) type;
    (void) data;
    return true;
}

void app_indev_keypad_sdl_key_event(lv_indev_t *indev, const SDL_KeyboardEvent *event) {
    (void) indev;
    (void) event;
}

void app_indev_keypad_sdl_cbutton_event(lv_indev_t *indev, const SDL_ControllerButtonEvent *event) {
    (void) indev;
    (void) event;
}
