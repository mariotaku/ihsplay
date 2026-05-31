#pragma once

#include <stdbool.h>
#include <lvgl.h>

lv_obj_t *settings_select_create(lv_obj_t *parent, const char *name);

/**
 * Create a checkbox row bound to a `bool *`. The checkbox is added as a
 * direct child of `parent` (typically a flex container) and carries the
 * label text itself — there is no wrapping label widget.
 *
 * Pattern adapted from moonlight-tv's pref_checkbox: write-back fires on
 * LV_EVENT_CLICKED (not VALUE_CHANGED, which can fire from programmatic
 * state writes), and an LV_EVENT_KEY handler restores the checked state if
 * arrow-key navigation desyncs the indicator visual from `*value`. attrs
 * are freed automatically via LV_EVENT_DELETE.
 *
 * `reverse=true` inverts the visual: the indicator shows checked when
 * `*value` is false. Use for "Disable foo" toggles bound to "enable_foo".
 *
 * Mutation is session-only — there is no on-disk persistence for
 * app_settings_t today.
 */
lv_obj_t *settings_checkbox_create(lv_obj_t *parent, const char *title, bool *value, bool reverse);
