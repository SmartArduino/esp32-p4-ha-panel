/* Camera to MJPEG over HTTP.
 *
 * The sensor delivers 1920x1080 RGB565. Frames are halved to 960x540 by the
 * pixel accelerator and compressed by the hardware JPEG encoder, only while
 * somebody is watching.
 *
 *   http://<panel>/              page with the live picture
 *   http://<panel>/snapshot.jpg  one frame
 *   http://<panel>:81/stream     multipart MJPEG, one viewer at a time
 */
#include "sdkconfig.h"
#include "app.h"

#if CONFIG_PANEL_CAMERA

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>

#include "driver/jpeg_encode.h"
#include "driver/ppa.h"
#include "esp_board_manager_includes.h"
#include "esp_heap_caps.h"
#include "esp_http_server.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "linux/videodev2.h"

#define CAM_W       1920
#define CAM_H       1080
#define OUT_W       (CAM_W / 2)
#define OUT_H       (CAM_H / 2)
#define CAM_BUFS    3
#define JPEG_MAX    (512 * 1024)
#define BOUNDARY    "panelframe"

static const char *TAG = "camera";

static volatile bool s_running;
static volatile int s_viewers;
static volatile bool s_want_snapshot;
static volatile float s_fps;

static SemaphoreHandle_t s_lock;        /* guards s_jpeg, s_jpeg_len, s_seq */
static uint8_t *s_jpeg;
static uint32_t s_jpeg_len;
static volatile uint32_t s_seq;

bool camera_running(void) { return s_running; }
float camera_fps(void) { return s_viewers > 0 ? s_fps : 0; }

static void capture_task(void *arg)
{
    (void)arg;
    dev_camera_handle_t *camera;
    if (esp_board_device_init(ESP_BOARD_DEVICE_NAME_CAMERA) != ESP_OK ||
        esp_board_device_get_handle(ESP_BOARD_DEVICE_NAME_CAMERA, (void **)&camera) != ESP_OK) {
        ESP_LOGE(TAG, "camera not detected");
        vTaskDelete(NULL);
    }
    int fd = open(camera->dev_path, O_RDWR);
    if (fd < 0) {
        ESP_LOGE(TAG, "open %s failed: %s", camera->dev_path, strerror(errno));
        vTaskDelete(NULL);
    }

    struct v4l2_format format = {
        .type = V4L2_BUF_TYPE_VIDEO_CAPTURE,
        .fmt.pix = { .width = CAM_W, .height = CAM_H, .pixelformat = V4L2_PIX_FMT_RGB565 },
    };
    struct v4l2_requestbuffers req = {
        .count = CAM_BUFS, .type = V4L2_BUF_TYPE_VIDEO_CAPTURE, .memory = V4L2_MEMORY_MMAP,
    };
    if (ioctl(fd, VIDIOC_S_FMT, &format) != 0 || format.fmt.pix.width != CAM_W ||
        format.fmt.pix.height != CAM_H || ioctl(fd, VIDIOC_REQBUFS, &req) != 0) {
        ESP_LOGE(TAG, "camera refused %dx%d RGB565", CAM_W, CAM_H);
        vTaskDelete(NULL);
    }
    void *buffers[CAM_BUFS] = { 0 };
    for (int i = 0; i < CAM_BUFS; i++) {
        struct v4l2_buffer buf = { .index = i, .type = V4L2_BUF_TYPE_VIDEO_CAPTURE, .memory = V4L2_MEMORY_MMAP };
        if (ioctl(fd, VIDIOC_QUERYBUF, &buf) != 0) {
            ESP_LOGE(TAG, "camera buffer %d unavailable", i);
            vTaskDelete(NULL);
        }
        buffers[i] = mmap(NULL, buf.length, PROT_READ | PROT_WRITE, MAP_SHARED, fd, buf.m.offset);
        if (buffers[i] == NULL || buffers[i] == MAP_FAILED || ioctl(fd, VIDIOC_QBUF, &buf) != 0) {
            ESP_LOGE(TAG, "camera buffer %d unavailable", i);
            vTaskDelete(NULL);
        }
    }

    /* Scaler output doubles as encoder input. */
    jpeg_encode_memory_alloc_cfg_t in_cfg = { .buffer_direction = JPEG_ENC_ALLOC_INPUT_BUFFER };
    jpeg_encode_memory_alloc_cfg_t out_cfg = { .buffer_direction = JPEG_ENC_ALLOC_OUTPUT_BUFFER };
    size_t small_size = 0, work_size = 0;
    uint8_t *small = jpeg_alloc_encoder_mem(OUT_W * OUT_H * 2, &in_cfg, &small_size);
    uint8_t *work = jpeg_alloc_encoder_mem(JPEG_MAX, &out_cfg, &work_size);
    s_jpeg = heap_caps_malloc(JPEG_MAX, MALLOC_CAP_SPIRAM);

    ppa_client_handle_t ppa = NULL;
    ppa_client_config_t ppa_cfg = { .oper_type = PPA_OPERATION_SRM };
    jpeg_encoder_handle_t encoder = NULL;
    jpeg_encode_engine_cfg_t eng_cfg = { .timeout_ms = 200 };
    if (!small || !work || !s_jpeg || ppa_register_client(&ppa_cfg, &ppa) != ESP_OK ||
        jpeg_new_encoder_engine(&eng_cfg, &encoder) != ESP_OK) {
        ESP_LOGE(TAG, "could not set up scaler and JPEG encoder");
        vTaskDelete(NULL);
    }
    ppa_srm_oper_config_t srm = {
        .in = { .pic_w = CAM_W, .pic_h = CAM_H, .block_w = CAM_W, .block_h = CAM_H,
                .srm_cm = PPA_SRM_COLOR_MODE_RGB565 },
        .out = { .buffer = small, .buffer_size = small_size, .pic_w = OUT_W, .pic_h = OUT_H,
                 .srm_cm = PPA_SRM_COLOR_MODE_RGB565 },
        .rotation_angle = PPA_SRM_ROTATION_ANGLE_0,
        .scale_x = 0.5f,
        .scale_y = 0.5f,
        .mode = PPA_TRANS_MODE_BLOCKING,
    };
    jpeg_encode_cfg_t enc = {
        .src_type = JPEG_ENCODE_IN_FORMAT_RGB565,
        .sub_sample = JPEG_DOWN_SAMPLING_YUV420,
        .image_quality = CONFIG_PANEL_JPEG_QUALITY,
        .width = OUT_W,
        .height = OUT_H,
    };

    int type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
    if (ioctl(fd, VIDIOC_STREAMON, &type) != 0) {
        ESP_LOGE(TAG, "camera did not start streaming");
        vTaskDelete(NULL);
    }
    s_running = true;
    ESP_LOGI(TAG, "camera ready, streaming %dx%d JPEG on demand", OUT_W, OUT_H);

    uint32_t frames = 0;
    int64_t mark = esp_timer_get_time();
    for (;;) {
        struct v4l2_buffer buf = { .type = V4L2_BUF_TYPE_VIDEO_CAPTURE, .memory = V4L2_MEMORY_MMAP };
        if (ioctl(fd, VIDIOC_DQBUF, &buf) != 0) {
            vTaskDelay(pdMS_TO_TICKS(20));
            continue;
        }
        if (!(buf.flags & V4L2_BUF_FLAG_ERROR) && (s_viewers > 0 || s_want_snapshot)) {
            uint32_t len = 0;
            srm.in.buffer = buffers[buf.index];
            if (ppa_do_scale_rotate_mirror(ppa, &srm) == ESP_OK &&
                jpeg_encoder_process(encoder, &enc, small, OUT_W * OUT_H * 2, work, work_size, &len) == ESP_OK &&
                len > 0 && len <= JPEG_MAX) {
                xSemaphoreTake(s_lock, portMAX_DELAY);
                memcpy(s_jpeg, work, len);
                s_jpeg_len = len;
                s_seq++;
                xSemaphoreGive(s_lock);
                s_want_snapshot = false;
                frames++;
            }
        }
        ioctl(fd, VIDIOC_QBUF, &buf);

        int64_t now = esp_timer_get_time();
        if (now - mark >= 2000000) {
            s_fps = frames * 1000000.0f / (now - mark);
            frames = 0;
            mark = now;
        }
    }
}

/* Copy the next frame newer than *seq into out. Returns its length, 0 on timeout. */
static uint32_t next_frame(uint8_t *out, uint32_t *seq, int timeout_ms)
{
    for (int waited = 0; waited < timeout_ms; waited += 5) {
        if (s_seq != *seq) {
            xSemaphoreTake(s_lock, portMAX_DELAY);
            uint32_t len = s_jpeg_len;
            memcpy(out, s_jpeg, len);
            *seq = s_seq;
            xSemaphoreGive(s_lock);
            return len;
        }
        vTaskDelay(pdMS_TO_TICKS(5));
    }
    return 0;
}

static esp_err_t index_get(httpd_req_t *req)
{
    static const char page[] =
        "<!doctype html><meta name=viewport content='width=device-width,initial-scale=1'>"
        "<title>Home Panel camera</title>"
        "<body style='margin:0;background:#0b1220;color:#e5e9f0;font-family:sans-serif;text-align:center'>"
        "<h3>Home Panel camera</h3><img id=v style='max-width:100%'>"
        "<script>document.getElementById('v').src='http://'+location.hostname+':81/stream'</script>";
    httpd_resp_set_type(req, "text/html");
    return httpd_resp_send(req, page, HTTPD_RESP_USE_STRLEN);
}

static esp_err_t snapshot_get(httpd_req_t *req)
{
    if (!s_running) {
        return httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "camera not running");
    }
    uint8_t *frame = heap_caps_malloc(JPEG_MAX, MALLOC_CAP_SPIRAM);
    if (!frame) {
        return httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "out of memory");
    }
    uint32_t seq = s_seq;
    s_want_snapshot = true;
    uint32_t len = next_frame(frame, &seq, 2000);
    esp_err_t err;
    if (len == 0) {
        err = httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "no frame");
    } else {
        httpd_resp_set_type(req, "image/jpeg");
        httpd_resp_set_hdr(req, "Cache-Control", "no-store");
        err = httpd_resp_send(req, (const char *)frame, len);
    }
    heap_caps_free(frame);
    return err;
}

static esp_err_t stream_get(httpd_req_t *req)
{
    if (!s_running) {
        return httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "camera not running");
    }
    uint8_t *frame = heap_caps_malloc(JPEG_MAX, MALLOC_CAP_SPIRAM);
    if (!frame) {
        return httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "out of memory");
    }
    httpd_resp_set_type(req, "multipart/x-mixed-replace;boundary=" BOUNDARY);
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");

    s_viewers++;
    ESP_LOGI(TAG, "viewer connected");
    uint32_t seq = s_seq;
    esp_err_t err = ESP_OK;
    while (err == ESP_OK) {
        uint32_t len = next_frame(frame, &seq, 3000);
        if (len == 0) {
            break;      /* camera stalled */
        }
        char head[96];
        int n = snprintf(head, sizeof(head),
                         "--" BOUNDARY "\r\nContent-Type: image/jpeg\r\nContent-Length: %u\r\n\r\n", (unsigned)len);
        err = httpd_resp_send_chunk(req, head, n);
        if (err == ESP_OK) {
            err = httpd_resp_send_chunk(req, (const char *)frame, len);
        }
        if (err == ESP_OK) {
            err = httpd_resp_send_chunk(req, "\r\n", 2);
        }
    }
    s_viewers--;
    ESP_LOGI(TAG, "viewer left");
    heap_caps_free(frame);
    if (err == ESP_OK) {
        httpd_resp_send_chunk(req, NULL, 0);
    }
    return err;
}

void camera_start(void)
{
    s_lock = xSemaphoreCreateMutex();
    xTaskCreate(capture_task, "camera", 8192, NULL, 6, NULL);

    httpd_handle_t web = NULL;
    httpd_config_t web_cfg = HTTPD_DEFAULT_CONFIG();
    if (httpd_start(&web, &web_cfg) == ESP_OK) {
        httpd_uri_t index = { .uri = "/", .method = HTTP_GET, .handler = index_get };
        httpd_uri_t snap = { .uri = "/snapshot.jpg", .method = HTTP_GET, .handler = snapshot_get };
        httpd_register_uri_handler(web, &index);
        httpd_register_uri_handler(web, &snap);
    }
    /* The stream holds its connection open, so it gets a server of its own. */
    httpd_handle_t stream = NULL;
    httpd_config_t stream_cfg = HTTPD_DEFAULT_CONFIG();
    stream_cfg.server_port = 81;
    stream_cfg.ctrl_port = web_cfg.ctrl_port + 1;
    stream_cfg.stack_size = 8192;
    if (httpd_start(&stream, &stream_cfg) == ESP_OK) {
        httpd_uri_t uri = { .uri = "/stream", .method = HTTP_GET, .handler = stream_get };
        httpd_register_uri_handler(stream, &uri);
    }
}

#else   /* camera disabled in menuconfig */

void camera_start(void) {}
bool camera_running(void) { return false; }
float camera_fps(void) { return 0; }

#endif
