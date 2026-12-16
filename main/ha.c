/* Home Assistant WebSocket client: reads entity states, follows changes,
 * sends toggles. Protocol: https://developers.home-assistant.io/docs/api/websocket */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cJSON.h"
#include "esp_crt_bundle.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_websocket_client.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

#include "app.h"

#define MAX_MESSAGE     (6 * 1024 * 1024)   /* a full state dump can reach megabytes */
#define ID_GET_STATES   1
#define ID_SUBSCRIBE    2

static const char *TAG = "ha";

static esp_websocket_client_handle_t s_client;
static SemaphoreHandle_t s_lock;
static ha_view_t s_view;
static void (*s_on_update)(void);
static char *s_rx;
static size_t s_rx_cap;
static int s_next_id = 10;

static void set_status(const char *text, bool connected)
{
    xSemaphoreTake(s_lock, portMAX_DELAY);
    strlcpy(s_view.status, text, sizeof(s_view.status));
    s_view.connected = connected;
    xSemaphoreGive(s_lock);
    if (s_on_update) {
        s_on_update();
    }
}

void ha_snapshot(ha_view_t *out)
{
    xSemaphoreTake(s_lock, portMAX_DELAY);
    *out = s_view;
    xSemaphoreGive(s_lock);
}

static void send_json(cJSON *msg)
{
    char *text = cJSON_PrintUnformatted(msg);
    if (text) {
        esp_websocket_client_send_text(s_client, text, strlen(text), pdMS_TO_TICKS(3000));
        cJSON_free(text);
    }
    cJSON_Delete(msg);
}

void ha_toggle(int index)
{
    char id[72] = "";
    xSemaphoreTake(s_lock, portMAX_DELAY);
    if (index >= 0 && index < s_view.count && s_view.connected &&
        s_view.items[index].kind == HA_KIND_CONTROL) {
        strlcpy(id, s_view.items[index].id, sizeof(id));
    }
    xSemaphoreGive(s_lock);
    if (id[0] == '\0') {
        return;
    }
    cJSON *msg = cJSON_CreateObject();
    cJSON_AddNumberToObject(msg, "id", s_next_id++);
    cJSON_AddStringToObject(msg, "type", "call_service");
    cJSON_AddStringToObject(msg, "domain", "homeassistant");
    cJSON_AddStringToObject(msg, "service", "toggle");
    cJSON *target = cJSON_AddObjectToObject(msg, "target");
    cJSON_AddStringToObject(target, "entity_id", id);
    send_json(msg);
    ESP_LOGI(TAG, "toggle %s", id);
}

/* ---- choosing and filling entities ---- */

static bool starts_with(const char *s, const char *prefix)
{
    return strncmp(s, prefix, strlen(prefix)) == 0;
}

static bool is_control(const char *id)
{
    return starts_with(id, "light.") || starts_with(id, "switch.") || starts_with(id, "fan.") ||
           starts_with(id, "input_boolean.") || starts_with(id, "cover.");
}

static bool auto_pick_sensor(const char *id, const cJSON *attrs)
{
    static const char *wanted[] = { "temperature", "humidity", "power", "battery", "illuminance",
                                    "carbon_dioxide", "pm25", "door", "window", "motion", "occupancy" };
    if (!starts_with(id, "sensor.") && !starts_with(id, "binary_sensor.")) {
        return false;
    }
    const cJSON *cls = cJSON_GetObjectItem(attrs, "device_class");
    if (!cJSON_IsString(cls)) {
        return false;
    }
    for (size_t i = 0; i < sizeof(wanted) / sizeof(wanted[0]); i++) {
        if (strcmp(cls->valuestring, wanted[i]) == 0) {
            return true;
        }
    }
    return false;
}

static void fill_state(ha_entity_t *e, const cJSON *state_obj)
{
    const cJSON *state = cJSON_GetObjectItem(state_obj, "state");
    const cJSON *attrs = cJSON_GetObjectItem(state_obj, "attributes");
    const cJSON *name = cJSON_GetObjectItem(attrs, "friendly_name");
    const cJSON *unit = cJSON_GetObjectItem(attrs, "unit_of_measurement");

    strlcpy(e->state, cJSON_IsString(state) ? state->valuestring : "?", sizeof(e->state));
    strlcpy(e->name, cJSON_IsString(name) ? name->valuestring : e->id, sizeof(e->name));
    strlcpy(e->unit, cJSON_IsString(unit) ? unit->valuestring : "", sizeof(e->unit));
    e->available = strcmp(e->state, "unavailable") != 0 && strcmp(e->state, "unknown") != 0;
    e->on = strcmp(e->state, "on") == 0 || strcmp(e->state, "open") == 0;
}

static ha_entity_t *add_entity(const char *id, const cJSON *state_obj)
{
    if (s_view.count >= HA_MAX_ENTITIES) {
        return NULL;
    }
    ha_entity_t *e = &s_view.items[s_view.count++];
    memset(e, 0, sizeof(*e));
    strlcpy(e->id, id, sizeof(e->id));
    e->kind = is_control(id) ? HA_KIND_CONTROL : HA_KIND_SENSOR;
    fill_state(e, state_obj);
    return e;
}

static const cJSON *find_state(const cJSON *states, const char *id)
{
    const cJSON *item;
    cJSON_ArrayForEach(item, states) {
        const cJSON *eid = cJSON_GetObjectItem(item, "entity_id");
        if (cJSON_IsString(eid) && strcmp(eid->valuestring, id) == 0) {
            return item;
        }
    }
    return NULL;
}

static void load_states(const cJSON *states)
{
    xSemaphoreTake(s_lock, portMAX_DELAY);
    s_view.count = 0;
    s_view.generation++;

    if (strlen(CONFIG_PANEL_HA_ENTITIES) > 0) {
        char list[sizeof(CONFIG_PANEL_HA_ENTITIES)];
        strcpy(list, CONFIG_PANEL_HA_ENTITIES);
        char *save = NULL;
        for (char *id = strtok_r(list, ", ", &save); id; id = strtok_r(NULL, ", ", &save)) {
            const cJSON *st = find_state(states, id);
            if (st) {
                add_entity(id, st);
            } else {
                ESP_LOGW(TAG, "entity %s not found in Home Assistant", id);
            }
        }
    } else {
        /* No list given: up to 12 controls and 12 sensors that are available now. */
        int controls = 0, sensors = 0;
        const cJSON *item;
        cJSON_ArrayForEach(item, states) {
            const cJSON *eid = cJSON_GetObjectItem(item, "entity_id");
            const cJSON *state = cJSON_GetObjectItem(item, "state");
            if (!cJSON_IsString(eid) || !cJSON_IsString(state) ||
                strcmp(state->valuestring, "unavailable") == 0 || strcmp(state->valuestring, "unknown") == 0) {
                continue;
            }
            const char *id = eid->valuestring;
            if (is_control(id) && !starts_with(id, "cover.") && controls < 12) {
                add_entity(id, item);
                controls++;
            } else if (sensors < 12 && auto_pick_sensor(id, cJSON_GetObjectItem(item, "attributes"))) {
                add_entity(id, item);
                sensors++;
            }
        }
    }
    int count = s_view.count;
    snprintf(s_view.status, sizeof(s_view.status), "Home Assistant: %d entities", count);
    s_view.connected = true;
    xSemaphoreGive(s_lock);
    ESP_LOGI(TAG, "showing %d entities", count);
}

static void apply_change(const cJSON *event)
{
    const cJSON *data = cJSON_GetObjectItem(event, "data");
    const cJSON *eid = cJSON_GetObjectItem(data, "entity_id");
    const cJSON *new_state = cJSON_GetObjectItem(data, "new_state");
    if (!cJSON_IsString(eid) || !cJSON_IsObject(new_state)) {
        return;
    }
    bool changed = false;
    xSemaphoreTake(s_lock, portMAX_DELAY);
    for (int i = 0; i < s_view.count; i++) {
        if (strcmp(s_view.items[i].id, eid->valuestring) == 0) {
            fill_state(&s_view.items[i], new_state);
            changed = true;
            break;
        }
    }
    xSemaphoreGive(s_lock);
    if (changed && s_on_update) {
        s_on_update();
    }
}

/* ---- protocol ---- */

static void handle_message(const char *text, size_t len)
{
    cJSON *msg = cJSON_ParseWithLength(text, len);
    if (!msg) {
        ESP_LOGW(TAG, "unreadable message (%u bytes)", (unsigned)len);
        return;
    }
    const cJSON *type = cJSON_GetObjectItem(msg, "type");
    const cJSON *id = cJSON_GetObjectItem(msg, "id");
    const char *t = cJSON_IsString(type) ? type->valuestring : "";

    if (strcmp(t, "auth_required") == 0) {
        cJSON *auth = cJSON_CreateObject();
        cJSON_AddStringToObject(auth, "type", "auth");
        cJSON_AddStringToObject(auth, "access_token", CONFIG_PANEL_HA_TOKEN);
        send_json(auth);
    } else if (strcmp(t, "auth_invalid") == 0) {
        ESP_LOGE(TAG, "Home Assistant rejected the access token");
        set_status("Access token rejected", false);
    } else if (strcmp(t, "auth_ok") == 0) {
        cJSON *get = cJSON_CreateObject();
        cJSON_AddNumberToObject(get, "id", ID_GET_STATES);
        cJSON_AddStringToObject(get, "type", "get_states");
        send_json(get);
        cJSON *sub = cJSON_CreateObject();
        cJSON_AddNumberToObject(sub, "id", ID_SUBSCRIBE);
        cJSON_AddStringToObject(sub, "type", "subscribe_events");
        cJSON_AddStringToObject(sub, "event_type", "state_changed");
        send_json(sub);
        set_status("Loading entities...", false);
    } else if (strcmp(t, "result") == 0 && cJSON_IsNumber(id) && id->valueint == ID_GET_STATES) {
        const cJSON *result = cJSON_GetObjectItem(msg, "result");
        if (cJSON_IsArray(result)) {
            load_states(result);
            if (s_on_update) {
                s_on_update();
            }
        }
    } else if (strcmp(t, "event") == 0) {
        apply_change(cJSON_GetObjectItem(msg, "event"));
    }
    cJSON_Delete(msg);
}

static void on_ws_event(void *arg, esp_event_base_t base, int32_t id, void *event_data)
{
    (void)arg;
    (void)base;
    esp_websocket_event_data_t *d = event_data;

    if (id == WEBSOCKET_EVENT_DISCONNECTED || id == WEBSOCKET_EVENT_ERROR) {
        set_status(net_connected() ? "Home Assistant unreachable" : "Waiting for Wi-Fi", false);
        return;
    }
    if (id != WEBSOCKET_EVENT_DATA || d->op_code != 0x1 || d->payload_len <= 0) {
        return;     /* text frames only */
    }
    /* Large messages arrive in pieces: collect them before parsing. */
    size_t total = d->payload_len;
    if (total > MAX_MESSAGE) {
        if (d->payload_offset == 0) {
            ESP_LOGW(TAG, "message of %u bytes skipped", (unsigned)total);
        }
        return;
    }
    if (total > s_rx_cap) {
        char *grown = heap_caps_realloc(s_rx, total, MALLOC_CAP_SPIRAM);
        if (!grown) {
            ESP_LOGE(TAG, "no memory for a %u byte message", (unsigned)total);
            return;
        }
        s_rx = grown;
        s_rx_cap = total;
    }
    if ((size_t)d->payload_offset + d->data_len > total) {
        return;
    }
    memcpy(s_rx + d->payload_offset, d->data_ptr, d->data_len);
    if ((size_t)d->payload_offset + d->data_len == total) {
        handle_message(s_rx, total);
    }
}

/* cJSON makes many small allocations; a state dump would exhaust internal RAM. */
static void *psram_malloc(size_t size) { return heap_caps_malloc(size, MALLOC_CAP_SPIRAM); }

void ha_start(void (*on_update)(void), bool wifi_ok)
{
    s_on_update = on_update;
    s_lock = xSemaphoreCreateMutex();
    cJSON_Hooks hooks = { .malloc_fn = psram_malloc, .free_fn = heap_caps_free };
    cJSON_InitHooks(&hooks);

    if (!wifi_ok) {
        strlcpy(s_view.status, "Wi-Fi is not set up (see menuconfig)", sizeof(s_view.status));
        return;
    }
    if (strlen(CONFIG_PANEL_HA_TOKEN) == 0) {
        strlcpy(s_view.status, "No access token configured", sizeof(s_view.status));
        ESP_LOGE(TAG, "no access token, run idf.py menuconfig -> Home Panel");
        return;
    }
    strlcpy(s_view.status, "Connecting...", sizeof(s_view.status));

    /* http://host:8123 -> ws://host:8123/api/websocket */
    static char uri[200];
    const char *url = CONFIG_PANEL_HA_URL;
    bool tls = starts_with(url, "https://");
    const char *host = strstr(url, "://");
    host = host ? host + 3 : url;
    int n = strlen(host);
    while (n > 0 && host[n - 1] == '/') {
        n--;
    }
    snprintf(uri, sizeof(uri), "%s://%.*s/api/websocket", tls ? "wss" : "ws", n, host);
    ESP_LOGI(TAG, "connecting to %s", uri);

    esp_websocket_client_config_t cfg = {
        .uri = uri,
        .buffer_size = 4096,
        .reconnect_timeout_ms = 5000,
        .network_timeout_ms = 10000,
        .task_stack = 8192,
    };
    if (tls) {
        cfg.crt_bundle_attach = esp_crt_bundle_attach;
    }
    s_client = esp_websocket_client_init(&cfg);
    esp_websocket_register_events(s_client, WEBSOCKET_EVENT_ANY, on_ws_event, NULL);
    esp_websocket_client_start(s_client);
}
