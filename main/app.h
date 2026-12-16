/* Interfaces between the panel's modules. */
#pragma once

#include <stdbool.h>
#include <stdint.h>

/* ---- net.c ---- */

/* Start Wi-Fi and keep it connected. Returns false when the wireless module
 * did not start or no network name is configured. */
bool net_start(void);
bool net_connected(void);
/* Dotted address of the panel, or "" while offline. */
const char *net_ip(void);

/* ---- ha.c ---- */

#define HA_MAX_ENTITIES 24

typedef enum { HA_KIND_CONTROL, HA_KIND_SENSOR } ha_kind_t;

typedef struct {
    char id[72];
    char name[64];
    char state[24];
    char unit[12];
    ha_kind_t kind;
    bool on;            /* controls: state is "on" (or "open" for covers) */
    bool available;
} ha_entity_t;

typedef struct {
    ha_entity_t items[HA_MAX_ENTITIES];
    int count;
    uint32_t generation;    /* changes when the entity list itself changes */
    bool connected;         /* authenticated to Home Assistant */
    char status[64];        /* one line for the header */
} ha_view_t;

/* wifi_ok false: only show why the panel cannot connect. */
void ha_start(void (*on_update)(void), bool wifi_ok);
void ha_snapshot(ha_view_t *out);
/* Toggle a control. index refers to the latest snapshot. */
void ha_toggle(int index);

/* ---- camera.c ---- */

void camera_start(void);
bool camera_running(void);
/* Frames per second sent to the current stream viewer, 0 when nobody watches. */
float camera_fps(void);

/* ---- ui.c ---- */

void ui_create(void);       /* call with the LVGL lock held */
void ui_refresh(void);      /* takes the LVGL lock itself */
