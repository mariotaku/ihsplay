#include <SDL.h>
#include <lvgl.h>

#include "app.h"
#include "config.h"

#include "ui/app_ui.h"

#include "lvgl/display.h"
#include "lvgl/ext/lv_dir_focus.h"

#include "ss4s.h"

#include "backend/host_manager.h"
#include "backend/stream_manager.h"
#include "backend/input_manager.h"

#include "logging.h"
#include "logging_ext_ss4s.h"
#include "logging_ext_sdl.h"
#include "logging_ext_lvgl.h"
#include "os_info.h"

#if IHSPLAY_FEATURE_LIBCEC

#include "cec_sdl.h"

#endif

static void logging_init();

static app_t *app = NULL;

static bool use_windowed();

int main(int argc, char *argv[]) {
    logging_init();
    app_preinit(argc, argv);
    SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMECONTROLLER | SDL_INIT_HAPTIC);

    os_info_t os_info;
    if (os_info_get(&os_info) == 0) {
        char *str = os_info_str(&os_info);
        commons_log_info("APP", "System: %s", str);
        free(str);
    }

    app_settings_t settings;
    char *conf_dir = SDL_GetPrefPath("com.mariotaku", "ihsplay");
    app_settings_init(&settings, &os_info, conf_dir);
    SDL_free(conf_dir);
    /* Load saved overrides on top of the defaults. First-run / missing file is
     * not an error — defaults stand. */
    app_settings_load(&settings);

    SS4S_Config ss4s_config = {
            .audioDriver = settings.audio_driver,
            .videoDriver = settings.video_driver,
            .loggingFunction = commons_ss4s_logf,
    };
    SS4S_Init(argc, argv, &ss4s_config);
    IHS_Init();
    SDL_RegisterEvents((APP_EVENT_LAST - APP_EVENT_BEGIN) + 1);
    lv_init();
    lv_dir_focus_register();

    int w = 1920, h = 1080;
    SDL_DisplayMode mode;
    SDL_GetDisplayMode(0, 0, &mode);
    /* Get display size. Fallback to 1920x1080 if failed. */
    if (mode.w > 0 && mode.h > 0) {
        w = mode.w;
        h = mode.h;
    }
    Uint32 fullscreen_flag;
#ifdef TARGET_WEBOS
    fullscreen_flag = SDL_WINDOW_FULLSCREEN;
#elif IHSPLAY_FEATURE_FORCE_FULLSCREEN
    fullscreen_flag = SDL_WINDOW_FULLSCREEN_DESKTOP;
#else
    bool windowed = use_windowed();
    if (windowed) {
        w = 1920;
        h = 1080;
        fullscreen_flag = SDL_WINDOW_RESIZABLE;
    } else {
        fullscreen_flag = SDL_WINDOW_FULLSCREEN_DESKTOP;
    }
#endif
    /* Caveat: Don't use SDL_WINDOW_FULLSCREEN_DESKTOP on webOS. On older platforms it's not supported. */
    SDL_Window *window = SDL_CreateWindow("IHSplay", SDL_WINDOWPOS_UNDEFINED, SDL_WINDOWPOS_UNDEFINED, w, h,
                                          SDL_WINDOW_ALLOW_HIGHDPI | fullscreen_flag);
    SS4S_PostInit(argc, argv);

    lv_disp_t *disp = app_lv_disp_init(window);
    lv_disp_set_default(disp);

    app = app_create(&settings, disp);
    app->os_info = os_info;

#if IHSPLAY_FEATURE_LIBCEC
    cec_sdl_ctx_t cec;
    cec_sdl_init(&cec, "IHSplay");
#endif

    while (app->running) {
        app_process_events(app);
        uint32_t next_delay = lv_task_handler();
        SDL_Delay(stream_manager_is_active(app->stream_manager) ? 1 : next_delay);
    }
    // Drain remaining events
    app_process_events(app);

#if IHSPLAY_FEATURE_LIBCEC
    cec_sdl_deinit(&cec);
#endif

    app_destroy(app);

    app_lv_disp_deinit(disp);

    app_settings_deinit(&settings);

    SDL_DestroyWindow(window);
    IHS_Quit();

    SS4S_Quit();

    SDL_Quit();
    commons_logging_deinit();
    os_info_clear(&os_info);
    return 0;
}

static void logging_init() {
    commons_logging_init("ihsplay");
    lv_log_register_print_cb(commons_lv_log);
    SDL_LogSetAllPriority(SDL_LOG_PRIORITY_VERBOSE);
    SDL_LogSetOutputFunction(commons_sdl_log, NULL);
}

static bool use_windowed() {
    const char *v = SDL_getenv("IHSPLAY_WINDOWED");
    if (v == NULL) {
        return false;
    }
    return strcmp(v, "1") == 0 || strcmp(v, "true") == 0;
}

void app_ihs_log(IHS_LogLevel level, const char *tag, const char *message) {
    char app_tag[32];
    snprintf(app_tag, sizeof(app_tag), "IHS.%s", tag);
    commons_log_printf((commons_log_level) level, app_tag, "%s", message);
}