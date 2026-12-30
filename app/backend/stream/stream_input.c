#include "app.h"

#include "stream_input.h"
#include "stream_manager_internal.h"
#include "backend/input_manager.h"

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
            if (input_manager_get_and_reset_mouse_movement(manager->app->input_manager)) {
                break;
            }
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