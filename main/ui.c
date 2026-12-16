/* Touch UI: control tiles, sensor tiles and a camera status page. */
#include <stdio.h>
#include <string.h>

#include "esp_lvgl_port.h"
#include "lvgl.h"

#include "app.h"

#define COL_BG       0x0b1220
#define COL_PANEL    0x131c2e
#define COL_TILE     0x1b2740
#define COL_ON       0xf59e0b
#define COL_TEXT     0xe5e9f0
#define COL_DIM      0x8793a8
#define COL_ACCENT   0x38bdf8
#define COL_OK       0x22c55e
#define COL_BAD      0xef4444

typedef struct {
    lv_obj_t *tile;
    lv_obj_t *value;
} tile_t;

static ha_view_t s_view;
static uint32_t s_built_generation = UINT32_MAX;
static tile_t s_tiles[HA_MAX_ENTITIES];
static lv_obj_t *s_status;
static lv_obj_t *s_dot;
static lv_obj_t *s_controls;
static lv_obj_t *s_sensors;
static lv_obj_t *s_camera_text;

static void on_tile_click(lv_event_t *e)
{
    ha_toggle((int)(intptr_t)lv_event_get_user_data(e));
}

static lv_obj_t *label(lv_obj_t *parent, const lv_font_t *font, uint32_t color, const char *text)
{
    lv_obj_t *l = lv_label_create(parent);
    lv_obj_set_style_text_font(l, font, 0);
    lv_obj_set_style_text_color(l, lv_color_hex(color), 0);
    lv_label_set_text(l, text);
    return l;
}

static void empty_hint(lv_obj_t *page, const char *text)
{
    lv_obj_t *l = label(page, &lv_font_montserrat_16, COL_DIM, text);
    lv_obj_set_width(l, lv_pct(100));
    lv_label_set_long_mode(l, LV_LABEL_LONG_WRAP);
}

static void build_tiles(void)
{
    lv_obj_clean(s_controls);
    lv_obj_clean(s_sensors);
    memset(s_tiles, 0, sizeof(s_tiles));
    int controls = 0, sensors = 0;

    for (int i = 0; i < s_view.count; i++) {
        const ha_entity_t *e = &s_view.items[i];
        bool control = e->kind == HA_KIND_CONTROL;
        lv_obj_t *tile = lv_obj_create(control ? s_controls : s_sensors);
        lv_obj_set_size(tile, 222, control ? 112 : 104);
        lv_obj_set_style_radius(tile, 14, 0);
        lv_obj_set_style_border_width(tile, 0, 0);
        lv_obj_set_style_pad_all(tile, 14, 0);
        lv_obj_remove_flag(tile, LV_OBJ_FLAG_SCROLLABLE);

        /* SimSun covers Latin plus common Chinese characters for entity names. */
        lv_obj_t *name = label(tile, &lv_font_simsun_16_cjk, COL_TEXT, e->name);
        lv_obj_set_width(name, lv_pct(100));
        lv_label_set_long_mode(name, LV_LABEL_LONG_DOT);
        lv_obj_align(name, LV_ALIGN_TOP_LEFT, 0, 0);

        lv_obj_t *value = label(tile, control ? &lv_font_montserrat_20 : &lv_font_montserrat_28, COL_TEXT, "");
        lv_obj_align(value, LV_ALIGN_BOTTOM_LEFT, 0, 0);

        if (control) {
            lv_obj_add_flag(tile, LV_OBJ_FLAG_CLICKABLE);
            lv_obj_add_event_cb(tile, on_tile_click, LV_EVENT_CLICKED, (void *)(intptr_t)i);
            lv_obj_set_style_bg_opa(tile, LV_OPA_70, LV_STATE_PRESSED);
            controls++;
        } else {
            sensors++;
        }
        s_tiles[i].tile = tile;
        s_tiles[i].value = value;
    }
    if (controls == 0) {
        empty_hint(s_controls, "No lights or switches yet. They appear here once the panel is connected to Home Assistant.");
    }
    if (sensors == 0) {
        empty_hint(s_sensors, "No sensors yet.");
    }
    s_built_generation = s_view.generation;
}

static void update_tiles(void)
{
    char buf[48];
    for (int i = 0; i < s_view.count; i++) {
        const ha_entity_t *e = &s_view.items[i];
        if (!s_tiles[i].tile) {
            continue;
        }
        bool lit = e->kind == HA_KIND_CONTROL && e->on && e->available;
        lv_obj_set_style_bg_color(s_tiles[i].tile, lv_color_hex(lit ? COL_ON : COL_TILE), 0);
        lv_obj_set_style_text_color(s_tiles[i].value, lv_color_hex(lit ? 0x1b1300 : e->available ? COL_TEXT : COL_DIM), 0);
        if (!e->available) {
            snprintf(buf, sizeof(buf), "offline");
        } else if (e->kind == HA_KIND_CONTROL) {
            snprintf(buf, sizeof(buf), "%s", e->on ? "ON" : "OFF");
        } else if (strcmp(e->state, "on") == 0 || strcmp(e->state, "off") == 0) {
            snprintf(buf, sizeof(buf), "%s", e->state[1] == 'n' ? "Yes" : "No");
        } else {
            snprintf(buf, sizeof(buf), "%.12s %s", e->state, e->unit);
        }
        lv_label_set_text(s_tiles[i].value, buf);
    }
}

static lv_obj_t *tab_page(lv_obj_t *tabview, const char *name)
{
    lv_obj_t *page = lv_tabview_add_tab(tabview, name);
    lv_obj_set_style_pad_all(page, 12, 0);
    lv_obj_set_style_pad_gap(page, 12, 0);
    lv_obj_set_flex_flow(page, LV_FLEX_FLOW_ROW_WRAP);
    return page;
}

void ui_create(void)
{
    lv_obj_t *scr = lv_screen_active();
    lv_obj_set_style_bg_color(scr, lv_color_hex(COL_BG), 0);
    lv_obj_remove_flag(scr, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *title = label(scr, &lv_font_montserrat_28, COL_ACCENT, "Home Panel");
    lv_obj_set_pos(title, 16, 14);

    s_dot = lv_obj_create(scr);
    lv_obj_set_size(s_dot, 12, 12);
    lv_obj_set_style_radius(s_dot, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_border_width(s_dot, 0, 0);
    lv_obj_set_style_bg_color(s_dot, lv_color_hex(COL_BAD), 0);
    lv_obj_set_pos(s_dot, 16, 60);

    s_status = label(scr, &lv_font_montserrat_16, COL_TEXT, "Starting...");
    lv_obj_set_pos(s_status, 36, 55);

    lv_obj_t *tv = lv_tabview_create(scr);
    lv_obj_set_pos(tv, 0, 88);
    lv_obj_set_size(tv, lv_pct(100), lv_obj_get_height(scr) - 88);
    lv_tabview_set_tab_bar_size(tv, 52);
    lv_obj_set_style_bg_color(tv, lv_color_hex(COL_BG), 0);
    lv_obj_t *bar = lv_tabview_get_tab_bar(tv);
    lv_obj_set_style_bg_color(bar, lv_color_hex(COL_PANEL), 0);
    lv_obj_set_style_text_color(bar, lv_color_hex(COL_DIM), 0);
    lv_obj_set_style_text_font(bar, &lv_font_montserrat_16, 0);

    s_controls = tab_page(tv, "Controls");
    s_sensors = tab_page(tv, "Sensors");
    lv_obj_t *cam = tab_page(tv, "Camera");
    s_camera_text = label(cam, &lv_font_montserrat_16, COL_TEXT, "");
    lv_obj_set_width(s_camera_text, lv_pct(100));
    lv_label_set_long_mode(s_camera_text, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_line_space(s_camera_text, 8, 0);

    build_tiles();
}

void ui_refresh(void)
{
    if (!lvgl_port_lock(1000)) {
        return;
    }
    ha_snapshot(&s_view);
    if (s_view.generation != s_built_generation) {
        build_tiles();
    }
    update_tiles();

    lv_label_set_text(s_status, s_view.status);
    lv_obj_set_style_bg_color(s_dot, lv_color_hex(s_view.connected ? COL_OK : COL_BAD), 0);

    if (!camera_running()) {
        lv_label_set_text(s_camera_text, "Camera is off or was not detected.");
    } else if (!net_connected()) {
        lv_label_set_text(s_camera_text, "Camera ready. Waiting for Wi-Fi.");
    } else {
        lv_label_set_text_fmt(s_camera_text,
                              "Live video\nhttp://%s:81/stream\n\nSnapshot\nhttp://%s/snapshot.jpg\n\n"
                              "Open http://%s in a browser to watch, or add both addresses to "
                              "Home Assistant as an MJPEG IP Camera.\n\nNow sending: %.1f frames per second",
                              net_ip(), net_ip(), net_ip(), (double)camera_fps());
    }
    lvgl_port_unlock();
}
