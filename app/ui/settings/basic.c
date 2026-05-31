#include <stdlib.h>

#include "app.h"
#include "basic.h"
#include "widgets.h"
#include "ui/app_ui.h"
#include "ss4s_modules.h"
#include "array_list.h"

#include "config.h"

typedef struct basic_fragment {
    lv_fragment_t base;
    app_t *app;
    /* Module dropdown entries are built from app->settings->modules at create
     * time; the strings inside each entry alias the module-info struct's id /
     * name, so the entries array must outlive the dropdown. Free in dtor. */
    settings_dropdown_string_entry_t *audio_entries;
    settings_dropdown_string_entry_t *video_entries;
} basic_fragment;

static const settings_dropdown_int_pair_entry_t resolution_entries[] = {
        {"720p (1280 x 720)", 1280, 720},
        {"1080p (1920 x 1080)", 1920, 1080},
        {"1440p (2560 x 1440)", 2560, 1440},
        {"4K (3840 x 2160)", 3840, 2160},
};

/* Build a stable string-entry list filtered by has_video / has_audio. The
 * returned array's elements alias strings owned by the SS4S_ModuleInfo in
 * `modules`; do not free those, only the returned array itself. */
static settings_dropdown_string_entry_t *build_module_entries(const array_list_t *modules, bool video,
                                                              size_t *out_count) {
    size_t total = array_list_size((array_list_t *) modules);
    settings_dropdown_string_entry_t *out = total > 0 ? malloc(sizeof(*out) * total) : NULL;
    size_t n = 0;
    for (size_t i = 0; i < total; i++) {
        const SS4S_ModuleInfo *info = array_list_get((array_list_t *) modules, (int) i);
        if ((video && !info->has_video) || (!video && !info->has_audio)) {
            continue;
        }
        out[n].name = SS4S_ModuleInfoGetName(info);
        out[n].value = SS4S_ModuleInfoGetId(info);
        n++;
    }
    *out_count = n;
    return out;
}

static void constructor(lv_fragment_t *self, void *arg) {
    basic_fragment *fragment = (basic_fragment *) self;
    fragment->app = ((app_ui_fragment_args_t *) arg)->app;
}

static void destructor(lv_fragment_t *self) {
    basic_fragment *fragment = (basic_fragment *) self;
    free(fragment->audio_entries);
    free(fragment->video_entries);
}

static lv_obj_t *create_obj(lv_fragment_t *self, lv_obj_t *container) {
    basic_fragment *fragment = (basic_fragment *) self;
    app_settings_t *settings = fragment->app->settings;

    lv_obj_t *list = lv_obj_create(container);
    lv_obj_remove_style_all(list);
    lv_obj_set_size(list, LV_PCT(100), LV_PCT(100));
    lv_obj_set_layout(list, LV_LAYOUT_FLEX);
    lv_obj_set_flex_flow(list, LV_FLEX_FLOW_ROW_WRAP);
    lv_obj_set_style_pad_ver(list, LV_DPX(15), 0);
    lv_obj_set_style_pad_hor(list, LV_DPX(20), 0);
    lv_obj_set_style_pad_gap(list, LV_DPX(10), 0);

    settings_select_int_pair_create(list, "Resolution",
                                    resolution_entries,
                                    sizeof(resolution_entries) / sizeof(resolution_entries[0]),
                                    &settings->requested_width, &settings->requested_height);
#if IHSPLAY_WIP_FEATURES
    settings_select_create(list, "Framerate");
    settings_select_create(list, "Bitrate");
#endif

    size_t audio_count = 0;
    fragment->audio_entries = build_module_entries(&settings->modules, false, &audio_count);
    settings_select_string_create(list, "Audio Backend", fragment->audio_entries, audio_count,
                                  &settings->audio_driver);

    size_t video_count = 0;
    fragment->video_entries = build_module_entries(&settings->modules, true, &video_count);
    settings_select_string_create(list, "Video Decoder", fragment->video_entries, video_count,
                                  &settings->video_driver);

    settings_checkbox_create(list, "Enable Input", &settings->enable_input, false);
    return list;
}

static void obj_created(lv_fragment_t *self, lv_obj_t *obj) {

}

static void obj_will_delete(lv_fragment_t *self, lv_obj_t *obj) {

}

static void obj_deleted(lv_fragment_t *self, lv_obj_t *obj) {

}

const lv_fragment_class_t settings_basic_fragment_class = {
        .constructor_cb = constructor,
        .destructor_cb = destructor,
        .create_obj_cb = create_obj,
        .obj_created_cb = obj_created,
        .obj_will_delete_cb = obj_will_delete,
        .obj_deleted_cb = obj_deleted,
        .instance_size = sizeof(basic_fragment),
};