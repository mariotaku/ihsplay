#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <lvgl.h>

lv_obj_t *settings_select_create(lv_obj_t *parent, const char *name);

/**
 * One option in a string-valued dropdown — the user sees `name`, the bound
 * `const char **` is updated to `value` (a stable pointer, typically owned
 * by an external list like SS4S_ModuleInfo's id strings).
 */
typedef struct settings_dropdown_string_entry_t {
    const char *name;
    const char *value;
} settings_dropdown_string_entry_t;

/**
 * Label + dropdown row for choosing a string ID from a fixed list. Reuses
 * settings_select_create's layout (label spans the row, dropdown aligned
 * right). The dropdown is pre-selected to whichever entry matches `*value`;
 * if none match the first entry is selected and `*value` is updated to it
 * so the visible state never lies. On user change `*value` is overwritten
 * with the chosen entry's `value` pointer.
 *
 * Returns the wrapping row label (not the dropdown), matching
 * settings_select_create's convention.
 */
lv_obj_t *settings_select_string_create(lv_obj_t *parent, const char *name,
                                        const settings_dropdown_string_entry_t *entries, size_t num_entries,
                                        const char **value);

/**
 * One option in an int-pair dropdown — typically used for paired settings
 * like (width, height) where the two ints must change together.
 */
typedef struct settings_dropdown_int_pair_entry_t {
    const char *name;
    int value_a;
    int value_b;
} settings_dropdown_int_pair_entry_t;

/**
 * Label + dropdown row for choosing a (value_a, value_b) pair from a fixed
 * list. Selection matches on both ints together; on user change both
 * `*value_a` and `*value_b` are written atomically (from the LVGL event
 * thread's perspective — there is no lock).
 */
lv_obj_t *settings_select_int_pair_create(lv_obj_t *parent, const char *name,
                                          const settings_dropdown_int_pair_entry_t *entries, size_t num_entries,
                                          int *value_a, int *value_b);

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