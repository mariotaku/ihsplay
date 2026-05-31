#include "mouse.h"
#include "logging.h"
#include "app.h"
#include "ui/app_ui.h"

#include <SDL.h>

typedef struct keyboard_state_t {
    app_t *app;
    bool ignore_input;
    /**
     * Key code of last pressed key event, will be 0 if released
     */
    uint32_t key;
    /**
     * Key code of last key event, no matter its released or not
     */
    uint32_t ev_key;
    lv_indev_state_t state;
    bool changed;
    /**
     * Snapshot taken in handle_esc on PRESS, consumed on RELEASE.
     * `esc_press_focused` is the object focused at press time; on release we
     * use it to detect whether a dropdown was open then and is now closed —
     * i.e., the focused widget consumed the ESC. In that case we must NOT
     * fire NAV_BACK or we'd both close the dropdown AND pop the screen on a
     * single keypress.
     */
    lv_obj_t *esc_press_focused;
    bool esc_press_dropdown_open;
} keyboard_state_t;

static void read_cb(lv_indev_drv_t *drv, lv_indev_data_t *data);

static void handle_esc(keyboard_state_t *state);

static uint32_t key_from_keysym(const SDL_Keysym *keysym);

static uint32_t key_from_cbutton(uint8_t button);

lv_indev_t *app_indev_keypad_init(app_t *app) {
    lv_indev_drv_t *driver = malloc(sizeof(lv_indev_drv_t));
    lv_indev_drv_init(driver);
    driver->type = LV_INDEV_TYPE_KEYPAD;
    driver->read_cb = read_cb;
    keyboard_state_t *state = calloc(1, sizeof(keyboard_state_t));
    state->app = app;
    driver->user_data = state;
    lv_indev_t *indev = lv_indev_drv_register(driver);
    lv_indev_set_group(indev, lv_group_get_default());
    return indev;
}

void app_indev_keypad_deinit(lv_indev_t *indev) {
    lv_indev_drv_t *driver = indev->driver;
    lv_indev_delete(indev);
    free(driver->user_data);
    free(driver);
}

void app_indev_keypad_set_ignore(lv_indev_t *indev, bool ignore) {
    keyboard_state_t *state = indev->driver->user_data;
    state->ignore_input = ignore;
}

void app_indev_keypad_sdl_key_event(lv_indev_t *indev, const SDL_KeyboardEvent *event) {
    keyboard_state_t *state = indev->driver->user_data;
    uint32_t key = key_from_keysym(&event->keysym);
    if (key == 0) {
#ifdef SDL_WEBOS_SCANCODE_EXIT
        if (event->state == SDL_RELEASED && event->keysym.scancode == SDL_WEBOS_SCANCODE_EXIT) {
            app_post_event(state->app, APP_UI_NAV_QUIT, NULL, NULL);
        }
#endif
        return;
    }
    if (event->state == SDL_PRESSED) {
        if (state->key == 0) {
            state->key = state->ev_key = key;
            state->state = LV_INDEV_STATE_PRESSED;
            state->changed = true;
        }
    } else if (event->state == SDL_RELEASED) {
        if (state->key == key) {
            state->ev_key = key;
            state->key = 0;
            state->state = LV_INDEV_STATE_RELEASED;
            state->changed = true;
        }
    }
}

void app_indev_keypad_sdl_cbutton_event(lv_indev_t *indev, const SDL_ControllerButtonEvent *event) {
    uint32_t key = key_from_cbutton(event->button);
    if (key == 0) {
        return;
    }
    keyboard_state_t *state = indev->driver->user_data;
    if (event->state == SDL_PRESSED) {
        if (state->key == 0) {
            state->key = state->ev_key = key;
            state->state = LV_INDEV_STATE_PRESSED;
            state->changed = true;
        }
    } else if (event->state == SDL_RELEASED) {
        if (state->key == key) {
            state->ev_key = key;
            state->key = 0;
            state->state = LV_INDEV_STATE_RELEASED;
            state->changed = true;
        }
    }
}

void app_indev_keypad_inject_key(lv_indev_t *indev, lv_key_t key, bool pressed) {
    keyboard_state_t *state = indev->driver->user_data;
    if (pressed) {
        if (state->key == 0) {
            state->key = state->ev_key = key;
            state->state = LV_INDEV_STATE_PRESSED;
            state->changed = true;
        }
    } else {
        if (state->key == key) {
            state->ev_key = key;
            state->key = 0;
            state->state = LV_INDEV_STATE_RELEASED;
            state->changed = true;
        }
    }
}

static void read_cb(lv_indev_drv_t *drv, lv_indev_data_t *data) {
    keyboard_state_t *state = drv->user_data;
    if (state->changed && state->ev_key == LV_KEY_ESC) {
        handle_esc(state);
    }
    state->changed = false;
    data->key = state->key;
    if (state->ignore_input) {
        data->state = false;
    } else {
        data->state = state->state;
    }
    data->continue_reading = false;
}

/**
 * ESC / B-button / webOS-back is a dual-purpose key: focused widgets that
 * have a "cancel" affordance (currently just dropdowns) consume the press,
 * while otherwise it should pop the fragment stack. The strategy:
 *
 *   - on PRESS, snapshot which widget is focused and whether (if it's a
 *     dropdown) its popup is open;
 *   - on RELEASE, fire APP_UI_NAV_BACK UNLESS the focused widget was the
 *     same dropdown and the popup was open at press and is now closed —
 *     in that case LVGL already handled the press internally and we must
 *     not also pop the screen.
 *
 * Posting on release rather than press avoids the user seeing a flash of
 * the previous screen while still holding the key.
 */
static void handle_esc(keyboard_state_t *state) {
    lv_group_t *group = app_ui_get_input_group(state->app->ui);
    lv_obj_t *focused = lv_group_get_focused(group);

    if (state->state == LV_INDEV_STATE_PRESSED) {
        state->esc_press_focused = focused;
        state->esc_press_dropdown_open = focused != NULL
                                         && lv_obj_has_class(focused, &lv_dropdown_class)
                                         && lv_dropdown_is_open(focused);
        return;
    }

    /* RELEASED. */
    bool widget_consumed = false;
    if (state->esc_press_focused != NULL
        && state->esc_press_focused == focused
        && state->esc_press_dropdown_open
        && lv_obj_has_class(focused, &lv_dropdown_class)
        && !lv_dropdown_is_open(focused)) {
        widget_consumed = true;
    }
    state->esc_press_focused = NULL;
    state->esc_press_dropdown_open = false;

    if (!widget_consumed) {
        app_post_event(state->app, APP_UI_NAV_BACK, NULL, NULL);
    }
}

static uint32_t key_from_keysym(const SDL_Keysym *keysym) {
    switch (keysym->sym) {
        case SDLK_UP:
            return LV_KEY_UP;
        case SDLK_DOWN:
            return LV_KEY_DOWN;
        case SDLK_LEFT:
            return LV_KEY_LEFT;
        case SDLK_RIGHT:
            return LV_KEY_RIGHT;
        case SDLK_RETURN:
        case SDLK_RETURN2:
        case SDLK_KP_ENTER:
            return LV_KEY_ENTER;
        case SDLK_ESCAPE:
            return LV_KEY_ESC;
        case SDLK_TAB:
            return keysym->mod & KMOD_SHIFT ? LV_KEY_PREV : LV_KEY_NEXT;
        default:
#ifdef SDL_WEBOS_SCANCODE_BACK
            switch ((int) keysym->scancode) {
                case SDL_WEBOS_SCANCODE_BACK:
                    return LV_KEY_ESC;
                case SDL_WEBOS_SCANCODE_CH_UP:
                    return LV_KEY_PREV;
                case SDL_WEBOS_SCANCODE_CH_DOWN:
                    return LV_KEY_NEXT;
                default:
                    break;
            }
#endif
            return 0;
    }
}

static uint32_t key_from_cbutton(uint8_t button) {
    switch (button) {
        case SDL_CONTROLLER_BUTTON_DPAD_UP:
            return LV_KEY_UP;
        case SDL_CONTROLLER_BUTTON_DPAD_DOWN:
            return LV_KEY_DOWN;
        case SDL_CONTROLLER_BUTTON_DPAD_LEFT:
            return LV_KEY_LEFT;
        case SDL_CONTROLLER_BUTTON_DPAD_RIGHT:
            return LV_KEY_RIGHT;
        case SDL_CONTROLLER_BUTTON_A:
            return LV_KEY_ENTER;
        case SDL_CONTROLLER_BUTTON_B:
            return LV_KEY_ESC;
        case SDL_CONTROLLER_BUTTON_BACK:
            return LV_KEY_NEXT;
        default:
            return 0;
    }
}