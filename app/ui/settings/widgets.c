#include <stdlib.h>
#include <string.h>

#include "widgets.h"

lv_obj_t *settings_select_create(lv_obj_t *parent, const char *name) {
    lv_obj_t *item = lv_label_create(parent);
    lv_label_set_text(item, name);
    lv_obj_set_width(item, LV_PCT(100));

    lv_obj_t *dropdown = lv_dropdown_create(item);
    lv_obj_set_width(dropdown, LV_PCT(50));
    lv_obj_align(dropdown, LV_ALIGN_RIGHT_MID, 0, 0);

    return item;
}

/* Lifetime + write-back state for the string + int-pair dropdowns. Heap-
 * allocated per widget, freed on LV_EVENT_DELETE. Same pattern as the
 * checkbox attrs above. */
typedef struct dropdown_string_attrs_t {
    const settings_dropdown_string_entry_t *entries;
    size_t num_entries;
    const char **value;
} dropdown_string_attrs_t;

typedef struct dropdown_int_pair_attrs_t {
    const settings_dropdown_int_pair_entry_t *entries;
    size_t num_entries;
    int *value_a;
    int *value_b;
} dropdown_int_pair_attrs_t;

static void dropdown_attrs_free(lv_event_t *e) {
    free(lv_event_get_user_data(e));
}

static void dropdown_string_value_changed(lv_event_t *e) {
    dropdown_string_attrs_t *attrs = lv_event_get_user_data(e);
    uint16_t idx = lv_dropdown_get_selected(lv_event_get_current_target(e));
    if (idx >= attrs->num_entries) {
        return;
    }
    *attrs->value = attrs->entries[idx].value;
}

static void dropdown_int_pair_value_changed(lv_event_t *e) {
    dropdown_int_pair_attrs_t *attrs = lv_event_get_user_data(e);
    uint16_t idx = lv_dropdown_get_selected(lv_event_get_current_target(e));
    if (idx >= attrs->num_entries) {
        return;
    }
    *attrs->value_a = attrs->entries[idx].value_a;
    *attrs->value_b = attrs->entries[idx].value_b;
}

/* Build a label-row + right-aligned dropdown, append `entries` as options,
 * and return both pieces. The dropdown is what callers want for event
 * binding; the row is what the parent flex container wants for layout. */
static lv_obj_t *make_select_row(lv_obj_t *parent, const char *name, lv_obj_t **out_dropdown) {
    lv_obj_t *item = lv_label_create(parent);
    lv_label_set_text(item, name);
    lv_obj_set_width(item, LV_PCT(100));

    lv_obj_t *dropdown = lv_dropdown_create(item);
    lv_obj_set_width(dropdown, LV_PCT(50));
    lv_obj_align(dropdown, LV_ALIGN_RIGHT_MID, 0, 0);
    lv_dropdown_clear_options(dropdown);
    *out_dropdown = dropdown;
    return item;
}

lv_obj_t *settings_select_string_create(lv_obj_t *parent, const char *name,
                                        const settings_dropdown_string_entry_t *entries, size_t num_entries,
                                        const char **value) {
    lv_obj_t *dropdown;
    lv_obj_t *item = make_select_row(parent, name, &dropdown);

    /* Empty list — leave the dropdown disabled so the user doesn't see an
     * interactive control bound to nothing. */
    if (num_entries == 0) {
        lv_obj_add_state(dropdown, LV_STATE_DISABLED);
        return item;
    }

    int match = -1;
    for (size_t i = 0; i < num_entries; i++) {
        lv_dropdown_add_option(dropdown, entries[i].name, LV_DROPDOWN_POS_LAST);
        if (match < 0 && *value != NULL && entries[i].value != NULL
            && strcmp(*value, entries[i].value) == 0) {
            match = (int) i;
        }
    }
    if (match < 0) {
        match = 0;
        /* Keep the bound value consistent with the selected index so the
         * dropdown's label and *value never disagree. */
        *value = entries[0].value;
    }
    lv_dropdown_set_selected(dropdown, (uint16_t) match);

    dropdown_string_attrs_t *attrs = malloc(sizeof(*attrs));
    attrs->entries = entries;
    attrs->num_entries = num_entries;
    attrs->value = value;
    lv_obj_add_event_cb(dropdown, dropdown_string_value_changed, LV_EVENT_VALUE_CHANGED, attrs);
    lv_obj_add_event_cb(dropdown, dropdown_attrs_free, LV_EVENT_DELETE, attrs);
    return item;
}

lv_obj_t *settings_select_int_pair_create(lv_obj_t *parent, const char *name,
                                          const settings_dropdown_int_pair_entry_t *entries, size_t num_entries,
                                          int *value_a, int *value_b) {
    lv_obj_t *dropdown;
    lv_obj_t *item = make_select_row(parent, name, &dropdown);

    if (num_entries == 0) {
        lv_obj_add_state(dropdown, LV_STATE_DISABLED);
        return item;
    }

    int match = -1;
    for (size_t i = 0; i < num_entries; i++) {
        lv_dropdown_add_option(dropdown, entries[i].name, LV_DROPDOWN_POS_LAST);
        if (match < 0 && entries[i].value_a == *value_a && entries[i].value_b == *value_b) {
            match = (int) i;
        }
    }
    if (match < 0) {
        match = 0;
        *value_a = entries[0].value_a;
        *value_b = entries[0].value_b;
    }
    lv_dropdown_set_selected(dropdown, (uint16_t) match);

    dropdown_int_pair_attrs_t *attrs = malloc(sizeof(*attrs));
    attrs->entries = entries;
    attrs->num_entries = num_entries;
    attrs->value_a = value_a;
    attrs->value_b = value_b;
    lv_obj_add_event_cb(dropdown, dropdown_int_pair_value_changed, LV_EVENT_VALUE_CHANGED, attrs);
    lv_obj_add_event_cb(dropdown, dropdown_attrs_free, LV_EVENT_DELETE, attrs);
    return item;
}

/* Heap state captured by the three checkbox handlers; freed via LV_EVENT_DELETE
 * so the lifetime is bound to the widget. Pattern lifted from moonlight-tv's
 * pref_obj.c — keeps the row helper's signature small and avoids passing the
 * bool* through a separate ownership channel. */
typedef struct checkbox_attrs_t {
    bool *value;
    bool reverse;
} checkbox_attrs_t;

static void checkbox_attrs_free(lv_event_t *e) {
    free(lv_event_get_user_data(e));
}

static void checkbox_value_write_back(lv_event_t *e) {
    checkbox_attrs_t *attrs = lv_event_get_user_data(e);
    bool checked = lv_obj_has_state(lv_event_get_current_target(e), LV_STATE_CHECKED);
    *attrs->value = checked ^ attrs->reverse;
}

/* LVGL's gamepad nav can momentarily desync the checkbox visual from the
 * bound value when the user dpads off and back. Restore the visual to match
 * `*value ^ reverse` on every dpad key event. Mirrors moonlight-tv's
 * pref_checkable_dpad_check_restore. */
static void checkbox_dpad_restore(lv_event_t *e) {
    uint32_t key = lv_event_get_key(e);
    if (key != LV_KEY_UP && key != LV_KEY_DOWN && key != LV_KEY_LEFT && key != LV_KEY_RIGHT) {
        return;
    }
    checkbox_attrs_t *attrs = lv_event_get_user_data(e);
    lv_obj_t *target = lv_event_get_current_target(e);
    if (*attrs->value ^ attrs->reverse) {
        lv_obj_add_state(target, LV_STATE_CHECKED);
    } else {
        lv_obj_clear_state(target, LV_STATE_CHECKED);
    }
}

lv_obj_t *settings_checkbox_create(lv_obj_t *parent, const char *title, bool *value, bool reverse) {
    lv_obj_t *checkbox = lv_checkbox_create(parent);
    lv_checkbox_set_text(checkbox, title);
    lv_obj_set_size(checkbox, LV_PCT(100), LV_SIZE_CONTENT);
    lv_obj_set_style_pad_all(checkbox, LV_DPX(10), 0);
    lv_obj_set_style_radius(checkbox, LV_DPX(4), 0);

    /* ihsplay's theme (app/lvgl/theme.c apply_cb) has no clause for
     * lv_checkbox_class, so the indicator would otherwise render as a 0-size
     * invisible square (moonlight-tv's theme handles this; ours doesn't yet).
     * Apply visible geometry + a fill that toggles with LV_STATE_CHECKED. */
    lv_obj_set_style_pad_all(checkbox, LV_DPX(4), LV_PART_INDICATOR);
    lv_obj_set_style_radius(checkbox, LV_DPX(3), LV_PART_INDICATOR);
    lv_obj_set_style_border_width(checkbox, LV_DPX(2), LV_PART_INDICATOR);
    lv_obj_set_style_border_color(checkbox, lv_color_white(), LV_PART_INDICATOR);
    lv_obj_set_style_border_opa(checkbox, LV_OPA_COVER, LV_PART_INDICATOR);
    lv_obj_set_style_bg_opa(checkbox, LV_OPA_TRANSP, LV_PART_INDICATOR);
    lv_obj_set_style_bg_color(checkbox, lv_color_white(), LV_PART_INDICATOR | LV_STATE_CHECKED);
    lv_obj_set_style_bg_opa(checkbox, LV_OPA_COVER, LV_PART_INDICATOR | LV_STATE_CHECKED);

    checkbox_attrs_t *attrs = malloc(sizeof(*attrs));
    attrs->value = value;
    attrs->reverse = reverse;
    lv_obj_add_event_cb(checkbox, checkbox_value_write_back, LV_EVENT_CLICKED, attrs);
    lv_obj_add_event_cb(checkbox, checkbox_dpad_restore, LV_EVENT_KEY, attrs);
    lv_obj_add_event_cb(checkbox, checkbox_attrs_free, LV_EVENT_DELETE, attrs);

    if (*value ^ reverse) {
        lv_obj_add_state(checkbox, LV_STATE_CHECKED);
    }
    return checkbox;
}