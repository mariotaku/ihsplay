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

/* The mouse and touch input the host got, in order */
typedef enum input_kind_t {
    MOUSE_MOTION,
    MOUSE_RELATIVE,
    MOUSE_DOWN,
    MOUSE_UP,
    TOUCH_DOWN,
    TOUCH_MOTION,
    TOUCH_UP,
    TOUCH_CANCEL,
} input_kind_t;

typedef struct input_t {
    input_kind_t kind;
    /* The finger, or the mouse button */
    uint64_t id;
    float x, y;
    int dx, dy;
} input_t;

static input_t inputs[32];
static int input_count;
static bool host_takes_touch, host_refuses_touch;

static void add_input(const IHS_Session *session, uint32_t timestamp, input_t input) {
    assert(session == (const IHS_Session *) &session_placeholder);
    assert(timestamp == TIMESTAMP);
    assert(input_count < (int) SDL_arraysize(inputs));
    inputs[input_count++] = input;
}

static bool input_is(int index, input_kind_t kind, uint64_t id, float x, float y, int dx, int dy) {
    const input_t *input = &inputs[index];
    return index < input_count && input->kind == kind && input->id == id && input->x == x && input->y == y &&
           input->dx == dx && input->dy == dy;
}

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
    assert(input_count == 1);
    assert(input_is(0, MOUSE_MOTION, 0, 0.25f, 0.75f, 0, 0));
}

/* The finger SDL makes mouse events from, 0 if there is none */
static SDL_FingerID mouse_finger;

static void push_emulated_mouse(Uint32 type) {
    SDL_Event event;
    SDL_zero(event);
    event.type = type;
    /* In relative mode, the position is not where the finger is, and stays there */
    if (type == SDL_MOUSEMOTION) {
        event.motion.which = SDL_TOUCH_MOUSEID;
        event.motion.x = 640;
        event.motion.y = 360;
    } else {
        event.button.which = SDL_TOUCH_MOUSEID;
        event.button.button = SDL_BUTTON_LEFT;
        event.button.state = type == SDL_MOUSEBUTTONDOWN ? SDL_PRESSED : SDL_RELEASED;
        event.button.x = 640;
        event.button.y = 360;
    }
    assert(SDL_PushEvent(&event) == 1);
}

/** Push what SDL makes for a finger, and handle it. */
static void finger(Uint32 type, SDL_FingerID id, float x, float y) {
    if (type == SDL_FINGERDOWN && mouse_finger == 0) {
        mouse_finger = id;
        push_emulated_mouse(SDL_MOUSEMOTION);
        push_emulated_mouse(SDL_MOUSEBUTTONDOWN);
    } else if (id == mouse_finger && type == SDL_FINGERMOTION) {
        push_emulated_mouse(SDL_MOUSEMOTION);
    } else if (id == mouse_finger && type == SDL_FINGERUP) {
        push_emulated_mouse(SDL_MOUSEBUTTONUP);
        mouse_finger = 0;
    }
    SDL_Event event;
    SDL_zero(event);
    event.tfinger.type = type;
    event.tfinger.fingerId = id;
    event.tfinger.x = x;
    event.tfinger.y = y;
    assert(SDL_PushEvent(&event) == 1);
    app_process_events(app);
}

/** A tap and a drag become the left button, at the place of the finger. */
static void test_touch_as_mouse(bool relmouse) {
    host_takes_touch = false;
    app->settings->relmouse = relmouse;
    stream_manager_set_viewport_size(app->stream_manager, 1280, 720);

    input_count = 0;
    finger(SDL_FINGERDOWN, 1, 0.25f, 0.5f);
    finger(SDL_FINGERUP, 1, 0.25f, 0.5f);
    assert(input_count == 3);
    assert(input_is(0, MOUSE_MOTION, 0, 0.25f, 0.5f, 0, 0));
    assert(input_is(1, MOUSE_DOWN, IHS_MOUSE_BUTTON_LEFT, 0, 0, 0, 0));
    assert(input_is(2, MOUSE_UP, IHS_MOUSE_BUTTON_LEFT, 0, 0, 0, 0));

    input_count = 0;
    finger(SDL_FINGERDOWN, 1, 0.25f, 0.5f);
    /* Only one finger can be the mouse */
    finger(SDL_FINGERDOWN, 2, 0.75f, 0.75f);
    finger(SDL_FINGERMOTION, 1, 0.5f, 0.25f);
    finger(SDL_FINGERMOTION, 2, 0.125f, 0.125f);
    finger(SDL_FINGERMOTION, 1, 0.25f, 0.5f);
    /* 1.25 pixels each: the deltas must add up to the 3 pixels the position moves */
    finger(SDL_FINGERMOTION, 1, 0.25f + 1.0f / 1024, 0.5f);
    finger(SDL_FINGERMOTION, 1, 0.25f + 2.0f / 1024, 0.5f);
    finger(SDL_FINGERUP, 1, 0.25f + 2.0f / 1024, 0.5f);
    /* The other finger doesn't take over */
    finger(SDL_FINGERMOTION, 2, 0.5f, 0.5f);
    finger(SDL_FINGERUP, 2, 0.5f, 0.5f);
    assert(input_count == 7);
    assert(input_is(0, MOUSE_MOTION, 0, 0.25f, 0.5f, 0, 0));
    assert(input_is(1, MOUSE_DOWN, IHS_MOUSE_BUTTON_LEFT, 0, 0, 0, 0));
    assert(input_is(2, MOUSE_MOTION, 0, 0.5f, 0.25f, 320, -180));
    assert(input_is(3, MOUSE_MOTION, 0, 0.25f, 0.5f, -320, 180));
    assert(input_is(4, MOUSE_MOTION, 0, 0.25f + 1.0f / 1024, 0.5f, 1, 0));
    assert(input_is(5, MOUSE_MOTION, 0, 0.25f + 2.0f / 1024, 0.5f, 2, 0));
    assert(input_is(6, MOUSE_UP, IHS_MOUSE_BUTTON_LEFT, 0, 0, 0, 0));
    app->settings->relmouse = false;
}

/** A host that takes touches gets the fingers, and nothing from the mouse SDL makes of them. */
static void test_touch() {
    host_takes_touch = true;
    input_count = 0;
    finger(SDL_FINGERDOWN, 1, 0.25f, 0.5f);
    finger(SDL_FINGERDOWN, 2, 0.75f, 0.75f);
    finger(SDL_FINGERMOTION, 1, 0.5f, 0.25f);
    finger(SDL_FINGERMOTION, 2, 0.125f, 0.125f);
    finger(SDL_FINGERMOTION, 1, 0.625f, 0.25f);
    finger(SDL_FINGERUP, 1, 0.625f, 0.25f);
    finger(SDL_FINGERMOTION, 2, 0.375f, 0.125f);
    finger(SDL_FINGERUP, 2, 0.375f, 0.125f);
    assert(input_count == 8);
    assert(input_is(0, TOUCH_DOWN, 1, 0.25f, 0.5f, 0, 0));
    assert(input_is(1, TOUCH_DOWN, 2, 0.75f, 0.75f, 0, 0));
    assert(input_is(2, TOUCH_MOTION, 1, 0.5f, 0.25f, 0, 0));
    assert(input_is(3, TOUCH_MOTION, 2, 0.125f, 0.125f, 0, 0));
    assert(input_is(4, TOUCH_MOTION, 1, 0.625f, 0.25f, 0, 0));
    assert(input_is(5, TOUCH_UP, 1, 0.625f, 0.25f, 0, 0));
    assert(input_is(6, TOUCH_MOTION, 2, 0.375f, 0.125f, 0, 0));
    assert(input_is(7, TOUCH_UP, 2, 0.375f, 0.125f, 0, 0));

    /* A real mouse is still a mouse */
    input_count = 0;
    SDL_Event event;
    SDL_zero(event);
    event.motion.type = SDL_MOUSEMOTION;
    event.motion.x = 320;
    event.motion.y = 540;
    assert(SDL_PushEvent(&event) == 1);
    SDL_zero(event);
    event.button.type = SDL_MOUSEBUTTONDOWN;
    event.button.button = SDL_BUTTON_LEFT;
    event.button.state = SDL_PRESSED;
    assert(SDL_PushEvent(&event) == 1);
    app_process_events(app);
    assert(input_count == 2);
    assert(input_is(0, MOUSE_MOTION, 0, 0.25f, 0.75f, 0, 0));
    assert(input_is(1, MOUSE_DOWN, IHS_MOUSE_BUTTON_LEFT, 0, 0, 0, 0));

    /* A finger the host didn't get is not followed */
    input_count = 0;
    host_refuses_touch = true;
    finger(SDL_FINGERDOWN, 1, 0.25f, 0.5f);
    host_refuses_touch = false;
    finger(SDL_FINGERMOTION, 1, 0.5f, 0.5f);
    finger(SDL_FINGERUP, 1, 0.5f, 0.5f);
    assert(input_count == 0);

    /* No more fingers than the app can keep track of */
    for (int i = 1; i <= STREAM_MANAGER_MAX_FINGERS + 1; i++) {
        finger(SDL_FINGERDOWN, i, 0.5f, 0.5f);
    }
    assert(input_count == STREAM_MANAGER_MAX_FINGERS);
    input_count = 0;
    for (int i = 1; i <= STREAM_MANAGER_MAX_FINGERS + 1; i++) {
        finger(SDL_FINGERUP, i, 0.5f, 0.5f);
    }
    assert(input_count == STREAM_MANAGER_MAX_FINGERS);
}

/** The host hears nothing of fingers while the overlay is open, so it must not think they are still down. */
static void test_touch_and_overlay(bool touch) {
    host_takes_touch = touch;
    stream_manager_set_viewport_size(app->stream_manager, 1280, 720);
    input_count = 0;
    finger(SDL_FINGERDOWN, 1, 0.25f, 0.5f);
    finger(SDL_FINGERMOTION, 1, 0.5f, 0.25f);

    input_count = 0;
    assert(stream_manager_set_overlay_opened(app->stream_manager, true));
    assert(input_count == 1);
    if (touch) {
        assert(input_is(0, TOUCH_CANCEL, 1, 0.5f, 0.25f, 0, 0));
    } else {
        assert(input_is(0, MOUSE_UP, IHS_MOUSE_BUTTON_LEFT, 0, 0, 0, 0));
    }

    input_count = 0;
    finger(SDL_FINGERMOTION, 1, 0.75f, 0.25f);
    finger(SDL_FINGERUP, 1, 0.75f, 0.25f);
    finger(SDL_FINGERDOWN, 2, 0.25f, 0.25f);
    assert(stream_manager_set_overlay_opened(app->stream_manager, false));
    finger(SDL_FINGERMOTION, 2, 0.5f, 0.5f);
    finger(SDL_FINGERUP, 2, 0.5f, 0.5f);
    assert(input_count == 0);

    /* Canceled by the overlay, and still down when it closes */
    finger(SDL_FINGERDOWN, 1, 0.25f, 0.5f);
    assert(stream_manager_set_overlay_opened(app->stream_manager, true));
    assert(stream_manager_set_overlay_opened(app->stream_manager, false));
    input_count = 0;
    finger(SDL_FINGERMOTION, 1, 0.75f, 0.25f);
    finger(SDL_FINGERUP, 1, 0.75f, 0.25f);
    assert(input_count == 0);

    finger(SDL_FINGERDOWN, 3, 0.25f, 0.5f);
    finger(SDL_FINGERUP, 3, 0.25f, 0.5f);
    if (touch) {
        assert(input_count == 2);
        assert(input_is(0, TOUCH_DOWN, 3, 0.25f, 0.5f, 0, 0));
        assert(input_is(1, TOUCH_UP, 3, 0.25f, 0.5f, 0, 0));
    } else {
        assert(input_count == 3);
        assert(input_is(0, MOUSE_MOTION, 0, 0.25f, 0.5f, 0, 0));
        assert(input_is(1, MOUSE_DOWN, IHS_MOUSE_BUTTON_LEFT, 0, 0, 0, 0));
        assert(input_is(2, MOUSE_UP, IHS_MOUSE_BUTTON_LEFT, 0, 0, 0, 0));
    }
}

static void test_touch_with_input_disabled(bool touch) {
    host_takes_touch = touch;
    app->settings->enable_input = false;
    input_count = 0;
    finger(SDL_FINGERDOWN, 1, 0.25f, 0.5f);
    finger(SDL_FINGERMOTION, 1, 0.5f, 0.5f);
    finger(SDL_FINGERUP, 1, 0.5f, 0.5f);
    assert(input_count == 0);
    app->settings->enable_input = true;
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
    test_touch_as_mouse(false);
    test_touch_as_mouse(true);
    test_touch();
    test_touch_and_overlay(false);
    test_touch_and_overlay(true);
    test_touch_with_input_disabled(false);
    test_touch_with_input_disabled(true);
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
    add_input(session, timestamp, (input_t) {MOUSE_MOTION, 0, x, y, dx, dy});
    return true;
}

bool IHS_SessionSendMouseMotionRelative(IHS_Session *session, uint32_t timestamp, int dx, int dy) {
    add_input(session, timestamp, (input_t) {MOUSE_RELATIVE, 0, 0, 0, dx, dy});
    return true;
}

bool IHS_SessionSendMouseDown(IHS_Session *session, uint32_t timestamp, IHS_StreamInputMouseButton button) {
    add_input(session, timestamp, (input_t) {MOUSE_DOWN, button, 0, 0, 0, 0});
    return true;
}

bool IHS_SessionSendMouseUp(IHS_Session *session, uint32_t timestamp, IHS_StreamInputMouseButton button) {
    add_input(session, timestamp, (input_t) {MOUSE_UP, button, 0, 0, 0, 0});
    return true;
}

bool IHS_SessionIsTouchSupported(IHS_Session *session) {
    assert(session == (IHS_Session *) &session_placeholder);
    return host_takes_touch;
}

static bool add_touch(IHS_Session *session, uint32_t timestamp, input_kind_t kind, uint64_t id, float x, float y) {
    if (!host_takes_touch || host_refuses_touch) {
        return false;
    }
    add_input(session, timestamp, (input_t) {kind, id, x, y, 0, 0});
    return true;
}

bool IHS_SessionSendTouchDown(IHS_Session *session, uint32_t timestamp, uint64_t fingerId, float x, float y) {
    return add_touch(session, timestamp, TOUCH_DOWN, fingerId, x, y);
}

bool IHS_SessionSendTouchMotion(IHS_Session *session, uint32_t timestamp, uint64_t fingerId, float x, float y) {
    return add_touch(session, timestamp, TOUCH_MOTION, fingerId, x, y);
}

bool IHS_SessionSendTouchUp(IHS_Session *session, uint32_t timestamp, uint64_t fingerId, float x, float y) {
    return add_touch(session, timestamp, TOUCH_UP, fingerId, x, y);
}

bool IHS_SessionSendTouchCancel(IHS_Session *session, uint32_t timestamp, uint64_t fingerId, float x, float y) {
    return add_touch(session, timestamp, TOUCH_CANCEL, fingerId, x, y);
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
