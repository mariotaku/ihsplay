/* The checks are asserts, keep them in release builds */
#undef NDEBUG

#include <assert.h>
#include <src/draw/sw/lv_draw_sw.h>

#include "app.h"
#include "backend/stream_manager.h"
#include "ui/app_ui.h"
#include "ui/session/session.h"

#define WIDTH 1280
#define HEIGHT 720

static app_t app;
static app_ui_t ui;
static lv_fragment_t *session;

static const stream_manager_listener_t *listener;
static void *listener_context;
static bool overlay_opened, overlay_changed;
static int stop_count;

static lv_point_t pointer;
static bool pressed;

static void pointer_read(lv_indev_drv_t *driver, lv_indev_data_t *data) {
    (void) driver;
    data->point = pointer;
    data->state = pressed ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
}

/** The app posts overlay changes as events, so the screen gets them after the pointer is read. */
static void handle_events() {
    if (overlay_changed) {
        overlay_changed = false;
        int code = overlay_opened ? APP_UI_REQUEST_OVERLAY : APP_UI_CLOSE_OVERLAY;
        assert(lv_fragment_manager_send_event(ui.fm, code, NULL));
    }
}

static void read_pointer() {
    lv_indev_read_timer_cb(ui.indev.mouse->driver->read_timer);
    handle_events();
}

static void press(lv_coord_t x, lv_coord_t y) {
    pointer.x = x;
    pointer.y = y;
    pressed = true;
    read_pointer();
}

static void lift() {
    pressed = false;
    read_pointer();
}

static void tap(lv_coord_t x, lv_coord_t y) {
    press(x, y);
    lift();
}

static void open_overlay() {
    stream_manager_set_overlay_opened(app.stream_manager, true);
    handle_events();
    lv_obj_update_layout(lv_scr_act());
}

/** The overlay as it is on the screen, NULL if it is closed. */
static lv_obj_t *overlay_obj() {
    lv_fragment_t *overlay = lv_fragment_manager_find_by_container(session->child_manager, session->obj);
    return overlay != NULL ? overlay->obj : NULL;
}

static void test_open_while_pressed() {
    press(640, 200);
    open_overlay();
    press(660, 220);
    lift();
    assert(overlay_opened);
    assert(overlay_obj() != NULL);

    tap(640, 200);
    assert(!overlay_opened);
    assert(overlay_obj() == NULL);
}

static void test_open_while_released() {
    open_overlay();
    read_pointer();
    tap(640, 200);
    assert(!overlay_opened);
    assert(overlay_obj() == NULL);
}

static void test_open_while_pressed_on_button() {
    /* Where the button will be */
    open_overlay();
    lv_area_t button;
    lv_obj_get_coords(lv_obj_get_child(overlay_obj(), 0), &button);
    lv_coord_t x = (button.x1 + button.x2) / 2, y = (button.y1 + button.y2) / 2;
    read_pointer();
    tap(640, 200);
    assert(overlay_obj() == NULL);

    press(x, y);
    open_overlay();
    lift();
    assert(stop_count == 0);
    assert(overlay_opened);

    /* The button is really there */
    tap(x, y);
    assert(stop_count == 1);
}

static void flush(lv_disp_drv_t *driver, const lv_area_t *area, lv_color_t *colors) {
    (void) area;
    (void) colors;
    lv_disp_flush_ready(driver);
}

int main() {
    SDL_setenv("SDL_VIDEODRIVER", "dummy", 1);
    assert(SDL_Init(SDL_INIT_VIDEO) == 0);
    lv_init();

    static lv_color_t pixels[WIDTH];
    static lv_disp_draw_buf_t draw_buf;
    lv_disp_draw_buf_init(&draw_buf, pixels, NULL, WIDTH);
    static lv_disp_drv_t disp_driver;
    lv_disp_drv_init(&disp_driver);
    disp_driver.hor_res = WIDTH;
    disp_driver.ver_res = HEIGHT;
    disp_driver.draw_buf = &draw_buf;
    disp_driver.flush_cb = flush;
    /* The app's SDL renderer needs a window */
    disp_driver.draw_ctx_init = lv_draw_sw_init_ctx;
    disp_driver.draw_ctx_deinit = lv_draw_sw_deinit_ctx;
    disp_driver.draw_ctx_size = sizeof(lv_draw_sw_ctx_t);
    assert(lv_disp_drv_register(&disp_driver) != NULL);

    static lv_indev_drv_t indev_driver;
    lv_indev_drv_init(&indev_driver);
    indev_driver.type = LV_INDEV_TYPE_POINTER;
    indev_driver.read_cb = pointer_read;
    ui.indev.mouse = lv_indev_drv_register(&indev_driver);

    app.ui = &ui;
    ui.app = &app;
    ui.root = lv_scr_act();
    ui.fm = lv_fragment_manager_create(NULL);
    lv_style_init(&ui.styles.action_btn_label);

    /* No session key, so no session gets started */
    session_fragment_args_t args = {.host = {.hostname = "host"}};
    app_ui_fragment_args_t fargs = {&app, &args};
    session = lv_fragment_create(&session_fragment_class, &fargs);
    lv_fragment_manager_push(ui.fm, session, &ui.root);
    listener->connected(NULL, listener_context);
    lv_obj_update_layout(lv_scr_act());

    test_open_while_pressed();
    test_open_while_released();
    test_open_while_pressed_on_button();

    lv_fragment_manager_del(ui.fm);
    SDL_Quit();
    return 0;
}

/* Stand-ins for the stream manager and the app's UI */

void stream_manager_register_listener(stream_manager_t *manager, const stream_manager_listener_t *value,
                                      void *context) {
    (void) manager;
    listener = value;
    listener_context = context;
}

bool stream_manager_is_overlay_opened(const stream_manager_t *manager) {
    (void) manager;
    return overlay_opened;
}

bool stream_manager_set_overlay_opened(stream_manager_t *manager, bool opened) {
    (void) manager;
    overlay_opened = opened;
    overlay_changed = true;
    return true;
}

void stream_manager_stop_active(stream_manager_t *manager) {
    (void) manager;
    stop_count++;
}

/* Needed to link, but of no interest here */

void stream_manager_unregister_listener(stream_manager_t *manager, const stream_manager_listener_t *value) {
    (void) manager;
    (void) value;
}

bool stream_manager_start_session(stream_manager_t *manager, const IHS_SessionInfo *info) {
    (void) manager;
    (void) info;
    return false;
}

void stream_manager_set_overlay_height(stream_manager_t *manager, int height) {
    (void) manager;
    (void) height;
}

void app_ui_set_ignore_keys(app_ui_t *value, bool ignore) {
    (void) value;
    (void) ignore;
}

void app_ui_pop_top_fragment(app_ui_t *value) {
    (void) value;
}
