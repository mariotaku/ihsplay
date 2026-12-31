#pragma once

#include "stream_manager.h"

bool stream_input_handle_key_event(stream_manager_t *manager, const SDL_KeyboardEvent *event);

bool stream_input_handle_mouse_event(stream_manager_t *manager, const SDL_Event *event);

/** Touches for a host that takes them, mouse input for one that doesn't. */
void stream_input_handle_touch_event(stream_manager_t *manager, const SDL_TouchFingerEvent *event);

/** Take away all fingers the host knows are down. */
void stream_input_cancel_touches(stream_manager_t *manager);
