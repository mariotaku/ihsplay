#include "app.h"

#include "stream_input.h"
#include "stream_manager_internal.h"

bool stream_input_handle_key_event(stream_manager_t *manager, const SDL_KeyboardEvent *event) {
#ifdef __WEBOS__
    SDL_Keysym keysym = event->keysym;
    switch ((int) keysym.scancode) {
        case SDL_SCANCODE_WEBOS_EXIT: {
            if (event->state == SDL_RELEASED) {
                stream_manager_set_overlay_opened(manager, true);
            }
            return true;
        }
        case SDL_SCANCODE_WEBOS_BACK: {
            // TODO: Send ESC key
            return true;
        }
    }
#endif
    if (event->keysym.sym == SDLK_ESCAPE) {
        if (event->state == SDL_RELEASED) {
            stream_manager_set_overlay_opened(manager, true);
        }
        return true;
    }
    if (!manager->app->settings->enable_input) {
        return true;
    }
    if (event->state == SDL_PRESSED) {
        IHS_SessionSendKeyDown(manager->session, IHS_InputTimestampNow(), event->keysym.scancode);
    } else {
        IHS_SessionSendKeyUp(manager->session, IHS_InputTimestampNow(), event->keysym.scancode);
    }
    return true;
}

bool stream_input_handle_mouse_event(stream_manager_t *manager, const SDL_Event *event) {
    if (!manager->app->settings->enable_input) {
        return true;
    }
    switch (event->type) {
        case SDL_MOUSEMOTION: {
            uint32_t timestamp = IHS_InputTimestampNow();
            if (manager->app->settings->relmouse) {
                IHS_SessionSendMouseMotionRelative(manager->session, timestamp, event->motion.xrel,
                                                   event->motion.yrel);
            } else {
                /* Use cached viewport size rather than SDL_GetWindowSize so this
                 * handler is safe to call from the evmouse worker thread. */
                int w = manager->viewport_width, h = manager->viewport_height;
                if (w <= 0 || h <= 0) {
                    return true;
                }
                /* Steam's client always ships the delta alongside the absolute position
                 * (CStreamClient::SendMouseMotion 0x1f910c); only the relative-capture path
                 * omits the position. SDL gives us both, so send both. */
                IHS_SessionSendMouseMotion(manager->session, timestamp,
                                           (float) event->motion.x / (float) w,
                                           (float) event->motion.y / (float) h,
                                           event->motion.xrel, event->motion.yrel);
            }
            return true;
        }
        case SDL_MOUSEBUTTONDOWN:
        case SDL_MOUSEBUTTONUP: {
            IHS_StreamInputMouseButton button = 0;
            switch (event->button.button) {
                case SDL_BUTTON_LEFT:
                    button = IHS_MOUSE_BUTTON_LEFT;
                    break;
                case SDL_BUTTON_RIGHT:
                    button = IHS_MOUSE_BUTTON_RIGHT;
                    break;
                case SDL_BUTTON_MIDDLE:
                    button = IHS_MOUSE_BUTTON_MIDDLE;
                    break;
                case SDL_BUTTON_X1:
                    button = IHS_MOUSE_BUTTON_X1;
                    break;
                case SDL_BUTTON_X2:
                    button = IHS_MOUSE_BUTTON_X2;
                    break;
            }
            if (button != 0) {
                if (event->button.state == SDL_RELEASED) {
                    IHS_SessionSendMouseUp(manager->session, IHS_InputTimestampNow(), button);
                } else {
                    IHS_SessionSendMouseDown(manager->session, IHS_InputTimestampNow(), button);
                }
            }
            return true;
        }
        case SDL_MOUSEWHEEL: {
            uint32_t timestamp = IHS_InputTimestampNow();
            Sint32 x = event->wheel.x, y = event->wheel.y;
            if (event->wheel.direction == SDL_MOUSEWHEEL_FLIPPED) {
                x *= -1;
                y *= -1;
            }
            if (x != 0) {
                IHS_SessionSendMouseWheel(manager->session, timestamp,
                                          x < 0 ? IHS_MOUSE_WHEEL_LEFT : IHS_MOUSE_WHEEL_RIGHT);
            }
            if (y != 0) {
                IHS_SessionSendMouseWheel(manager->session, timestamp,
                                          y > 0 ? IHS_MOUSE_WHEEL_UP : IHS_MOUSE_WHEEL_DOWN);
            }
            return true;
        }
    }
    return false;
}

static int to_pixel(float position, int size) {
    return (int) (position * (float) size + 0.5f);
}

/** Move the mouse to where a finger is. That's absolute even with relmouse set, which is about mice. */
static void move_mouse_to_finger(stream_manager_t *manager, float from_x, float from_y, float x, float y) {
    /* Difference of rounded positions, so that rounding errors don't add up */
    int w = manager->viewport_width, h = manager->viewport_height;
    IHS_SessionSendMouseMotion(manager->session, IHS_InputTimestampNow(), x, y,
                               to_pixel(x, w) - to_pixel(from_x, w), to_pixel(y, h) - to_pixel(from_y, h));
}

void stream_input_handle_touch_event(stream_manager_t *manager, const SDL_TouchFingerEvent *event) {
    IHS_Session *session = manager->session;
    bool touch = IHS_SessionIsTouchSupported(session);
    stream_finger_t *finger = NULL;
    for (int i = 0; i < manager->finger_count; i++) {
        if (manager->fingers[i].id == event->fingerId) {
            finger = &manager->fingers[i];
        }
    }
    switch (event->type) {
        case SDL_FINGERDOWN: {
            /* There is only one mouse, so only one finger can be it */
            int limit = touch ? STREAM_MANAGER_MAX_FINGERS : 1;
            if (!manager->app->settings->enable_input || manager->finger_count >= limit) {
                return;
            }
            if (touch) {
                if (!IHS_SessionSendTouchDown(session, IHS_InputTimestampNow(), event->fingerId, event->x, event->y)) {
                    return;
                }
            } else {
                move_mouse_to_finger(manager, event->x, event->y, event->x, event->y);
                IHS_SessionSendMouseDown(session, IHS_InputTimestampNow(), IHS_MOUSE_BUTTON_LEFT);
            }
            manager->fingers[manager->finger_count++] = (stream_finger_t) {event->fingerId, event->x, event->y};
            break;
        }
        case SDL_FINGERMOTION: {
            if (finger == NULL) {
                return;
            }
            if (touch) {
                IHS_SessionSendTouchMotion(session, IHS_InputTimestampNow(), event->fingerId, event->x, event->y);
            } else {
                move_mouse_to_finger(manager, finger->x, finger->y, event->x, event->y);
            }
            finger->x = event->x;
            finger->y = event->y;
            break;
        }
        case SDL_FINGERUP: {
            if (finger == NULL) {
                return;
            }
            if (touch) {
                IHS_SessionSendTouchUp(session, IHS_InputTimestampNow(), event->fingerId, event->x, event->y);
            } else {
                IHS_SessionSendMouseUp(session, IHS_InputTimestampNow(), IHS_MOUSE_BUTTON_LEFT);
            }
            *finger = manager->fingers[--manager->finger_count];
            break;
        }
    }
}

void stream_input_cancel_touches(stream_manager_t *manager) {
    IHS_Session *session = manager->session;
    bool touch = IHS_SessionIsTouchSupported(session);
    for (int i = 0; i < manager->finger_count; i++) {
        const stream_finger_t *finger = &manager->fingers[i];
        if (touch) {
            IHS_SessionSendTouchCancel(session, IHS_InputTimestampNow(), finger->id, finger->x, finger->y);
        } else {
            IHS_SessionSendMouseUp(session, IHS_InputTimestampNow(), IHS_MOUSE_BUTTON_LEFT);
        }
    }
    manager->finger_count = 0;
}
