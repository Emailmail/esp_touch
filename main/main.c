#include <stdio.h>
#include <string.h>
#include <inttypes.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/event_groups.h"
#include "esp_err.h"
#include "esp_log.h"
#include "esp_vfs.h"
#include "esp_spiffs.h"
#include "nvs_flash.h"

#include "esp_wifi.h"
#include "esp_event.h"
#include "esp_netif.h"
#include "lwip/sockets.h"
#include <fcntl.h>

#include "st7789.h"
#include "fontx.h"

static const char *TAG = "SmartHome";

/* ---- WiFi credentials ---- */
#define WIFI_SSID      "Yilong"
#define WIFI_PASSWORD  "00000000"
#define TCP_PORT       3333

#define PANEL_W  (CONFIG_WIDTH / 2)
#define PANEL_H  (CONFIG_HEIGHT / 2)

#define CN_W    24
#define CN_H    24
#define CN_GAP  3

typedef enum {
    DEVICE_AC = 0,
    DEVICE_FAN,
    DEVICE_RACK,
    DEVICE_WINDOW,
    DEVICE_COUNT
} device_id_t;

typedef struct {
    const uint8_t **chars;
    int char_count;
    uint16_t color;
    bool state;
} device_t;

static device_t devices[DEVICE_COUNT];
static TFT_t display_dev;
static FontxFile display_fx[2];
static volatile bool display_dirty = true;
static EventGroupHandle_t wifi_event_group;
#define WIFI_CONNECTED_BIT BIT0

/* ------- 24x24 Chinese character bitmaps (AR PL UKai CN) ------- */

static const uint8_t cn_kong[72] = {
    0x00,0x00,0x00, 0x00,0x00,0x00, 0x00,0x30,0x00, 0x00,0x18,0x00,
    0x00,0x08,0x00, 0x00,0x00,0x40, 0x04,0x3E,0x70, 0x07,0x80,0x70,
    0x0C,0x0C,0x40, 0x08,0xCC,0x00, 0x08,0xCC,0x00, 0x00,0x87,0xC0,
    0x01,0x00,0x00, 0x02,0x00,0x00, 0x00,0x3E,0x00, 0x00,0x70,0x00,
    0x00,0x30,0x00, 0x00,0x10,0x00, 0x00,0x10,0x00, 0x00,0x7F,0xE0,
    0x07,0x80,0x00, 0x00,0x00,0x00, 0x00,0x00,0x00, 0x00,0x00,0x00,
};

static const uint8_t cn_tiao[72] = {
    0x00,0x00,0x00, 0x00,0x00,0x00, 0x00,0x00,0x00, 0x03,0x00,0x00,
    0x01,0x83,0xE0, 0x00,0x3C,0x20, 0x00,0x26,0x20, 0x04,0x27,0x20,
    0x0E,0x2E,0x20, 0x76,0x24,0x20, 0x04,0x27,0xA0, 0x04,0x38,0x20,
    0x04,0x21,0x20, 0x04,0x3D,0xA0, 0x04,0x51,0x20, 0x07,0x4B,0x20,
    0x0E,0x48,0x20, 0x04,0x80,0x20, 0x00,0x80,0x30, 0x00,0x00,0xE0,
    0x01,0x00,0x60, 0x00,0x00,0x00, 0x00,0x00,0x00, 0x00,0x00,0x00,
};

static const uint8_t cn_feng[72] = {
    0x00,0x00,0x00, 0x00,0x00,0x00, 0x00,0x00,0x00, 0x00,0x03,0x80,
    0x00,0x3D,0x80, 0x07,0x81,0x80, 0x02,0x01,0x00, 0x02,0x09,0x00,
    0x02,0x09,0x00, 0x02,0x99,0x00, 0x02,0x51,0x00, 0x02,0x31,0x00,
    0x06,0x31,0x00, 0x04,0x39,0x80, 0x04,0x4D,0x80, 0x0C,0xC4,0x80,
    0x09,0x00,0xC8, 0x08,0x00,0x68, 0x10,0x00,0x38, 0x00,0x00,0x18,
    0x00,0x00,0x00, 0x00,0x00,0x00, 0x00,0x00,0x00, 0x00,0x00,0x00,
};

static const uint8_t cn_shan[72] = {
    0x00,0x00,0x00, 0x00,0x00,0x00, 0x00,0x18,0x00, 0x00,0x08,0x00,
    0x00,0x02,0x00, 0x02,0x3B,0x00, 0x03,0x83,0x00, 0x03,0x02,0x00,
    0x03,0x3E,0x00, 0x03,0x00,0x00, 0x02,0x00,0x80, 0x02,0x66,0xC0,
    0x06,0x20,0xC0, 0x04,0x24,0x40, 0x04,0xA2,0x40, 0x0C,0x20,0xC0,
    0x08,0xA3,0x40, 0x13,0x2E,0x40, 0x12,0x20,0x40, 0x20,0x20,0x40,
    0x40,0x61,0xC0, 0x00,0x00,0xC0, 0x00,0x00,0x00, 0x00,0x00,0x00,
};

static const uint8_t cn_liang[72] = {
    0x00,0x00,0x00, 0x00,0x00,0x00, 0x00,0x0C,0x00, 0x00,0x06,0x00,
    0x06,0x00,0x00, 0x3B,0x00,0x30, 0x22,0x0F,0xF0, 0x22,0x70,0x00,
    0x02,0x00,0x00, 0x02,0x0F,0x80, 0x1A,0x21,0x80, 0x02,0x21,0x00,
    0x22,0x1F,0x00, 0x22,0x14,0x00, 0x22,0x04,0x00, 0x3E,0x44,0x80,
    0x22,0x44,0x60, 0x00,0xC4,0x20, 0x00,0x1C,0x00, 0x00,0x0C,0x00,
    0x00,0x04,0x00, 0x00,0x00,0x00, 0x00,0x00,0x00, 0x00,0x00,0x00,
};

static const uint8_t cn_yi[72] = {
    0x00,0x00,0x00, 0x00,0x00,0x00, 0x00,0x60,0x00, 0x00,0x38,0x00,
    0x00,0x08,0x00, 0x00,0x01,0x80, 0x00,0x1F,0x80, 0x03,0xF0,0x00,
    0x06,0xC0,0x00, 0x00,0xC1,0x80, 0x00,0xA1,0x80, 0x01,0x92,0x00,
    0x03,0x8C,0x00, 0x06,0x84,0x00, 0x0C,0x87,0x00, 0x10,0x83,0xC0,
    0x20,0x80,0xF8, 0x00,0x80,0x70, 0x00,0xA0,0x00, 0x01,0xE0,0x00,
    0x01,0xC0,0x00, 0x01,0x80,0x00, 0x00,0x00,0x00, 0x00,0x00,0x00,
};

static const uint8_t cn_jia[72] = {
    0x00,0x00,0x00, 0x00,0x00,0x00, 0x01,0x80,0x00, 0x01,0x80,0x00,
    0x01,0x63,0xE0, 0x07,0x3C,0x60, 0x03,0x24,0x40, 0x02,0x24,0xC0,
    0x06,0x67,0xC0, 0x04,0xC0,0x00, 0x08,0xC0,0x00, 0x00,0x10,0x60,
    0x00,0x3F,0xF0, 0x0F,0xF0,0x00, 0x00,0x7C,0x00, 0x00,0xD6,0x00,
    0x01,0x93,0x00, 0x03,0x11,0xC0, 0x0C,0x10,0xF8, 0x00,0x30,0x70,
    0x00,0x10,0x00, 0x00,0x10,0x00, 0x00,0x00,0x00, 0x00,0x00,0x00,
};

static const uint8_t cn_chuang[72] = {
    0x00,0x00,0x00, 0x00,0x00,0x00, 0x00,0x30,0x00, 0x00,0x18,0x00,
    0x00,0x00,0x00, 0x04,0x3F,0x70, 0x07,0x84,0x30, 0x0C,0x44,0x60,
    0x0C,0xC4,0x40, 0x08,0x93,0xC0, 0x00,0x30,0x00, 0x00,0x23,0x00,
    0x00,0x79,0x80, 0x01,0x00,0x80, 0x01,0x3E,0x80, 0x01,0x44,0x80,
    0x01,0x08,0x80, 0x01,0x1C,0x80, 0x01,0x26,0x80, 0x01,0x00,0x80,
    0x03,0xFF,0x80, 0x01,0x00,0x80, 0x00,0x00,0x00, 0x00,0x00,0x00,
};

static const uint8_t cn_hu[72] = {
    0x00,0x00,0x00, 0x00,0x00,0x00, 0x00,0x38,0x00, 0x00,0x0C,0x00,
    0x00,0x00,0x00, 0x00,0x00,0x00, 0x00,0x07,0x80, 0x01,0x39,0xC0,
    0x01,0x81,0x80, 0x01,0x81,0x80, 0x01,0x03,0x00, 0x01,0xBF,0x00,
    0x01,0xC0,0x00, 0x01,0x00,0x00, 0x01,0x00,0x00, 0x03,0x00,0x00,
    0x02,0x00,0x00, 0x02,0x00,0x00, 0x04,0x00,0x00, 0x0C,0x00,0x00,
    0x18,0x00,0x00, 0x30,0x00,0x00, 0x00,0x00,0x00, 0x00,0x00,0x00,
};

static const uint8_t *chars_ac[]     = { cn_kong, cn_tiao };
static const uint8_t *chars_fan[]    = { cn_feng, cn_shan };
static const uint8_t *chars_rack[]   = { cn_liang, cn_yi, cn_jia };
static const uint8_t *chars_window[] = { cn_chuang, cn_hu };

/* ---- Drawing helpers ---- */

static void draw_cn_char(TFT_t *dev, int x, int y,
                         const uint8_t *bmp, uint16_t color)
{
    int bytes_per_row = (CN_W + 7) / 8;
    for (int row = 0; row < CN_H; row++) {
        for (int b = 0; b < bytes_per_row; b++) {
            uint8_t byte = bmp[row * bytes_per_row + b];
            for (int bit = 0; bit < 8; bit++) {
                if (byte & (1 << (7 - bit)))
                    lcdDrawPixel(dev, x + b * 8 + bit, y + row, color);
            }
        }
    }
}

static void draw_cn_label(TFT_t *dev, int x, int y,
                          const uint8_t **chars, int count, uint16_t color)
{
    for (int i = 0; i < count; i++)
        draw_cn_char(dev, x + i * (CN_W + CN_GAP), y, chars[i], color);
}

/* ---- Icons ---- */

static void panel_origin(int idx, int *px, int *py)
{
    *px = (idx % 2) * PANEL_W;
    *py = (idx / 2) * PANEL_H;
}

static void panel_icon_center(int idx, int *cx, int *cy)
{
    *cx = (idx % 2) * PANEL_W + PANEL_W / 2;
    *cy = (idx / 2) * PANEL_H + PANEL_H / 2 - 8;
}

static void draw_ac_icon(TFT_t *dev, int cx, int cy)
{
    lcdDrawFillRect(dev, cx - 30, cy - 22, cx + 30, cy + 20, CYAN);
    lcdDrawRoundRect(dev, cx - 30, cy - 22, cx + 30, cy + 20, 4, WHITE);
    lcdDrawLine(dev, cx - 22, cy - 9, cx + 22, cy - 9, WHITE);
    lcdDrawLine(dev, cx - 22, cy - 1, cx + 22, cy - 1, WHITE);
    lcdDrawLine(dev, cx - 22, cy + 7, cx + 22, cy + 7, WHITE);
    lcdDrawFillCircle(dev, cx + 23, cy - 16, 3, GREEN);
}

static void draw_fan_icon(TFT_t *dev, int cx, int cy)
{
    lcdDrawLine(dev, cx - 22, cy - 22, cx + 22, cy + 22, WHITE);
    lcdDrawLine(dev, cx + 22, cy - 22, cx - 22, cy + 22, WHITE);
    lcdDrawLine(dev, cx, cy - 28, cx, cy + 28, WHITE);
    lcdDrawLine(dev, cx - 28, cy, cx + 28, cy, WHITE);
    lcdDrawCircle(dev, cx, cy, 27, WHITE);
    lcdDrawFillCircle(dev, cx, cy, 7, WHITE);
}

static void draw_rack_icon(TFT_t *dev, int cx, int cy)
{
    lcdDrawLine(dev, cx - 30, cy - 28, cx - 30, cy - 22, WHITE);
    lcdDrawLine(dev, cx + 30, cy - 28, cx + 30, cy - 22, WHITE);
    lcdDrawLine(dev, cx - 35, cy - 22, cx + 35, cy - 22, WHITE);
    for (int i = -1; i <= 1; i++) {
        int hx = cx + i * 20;
        lcdDrawLine(dev, hx, cy - 20, hx - 9, cy + 18, WHITE);
        lcdDrawLine(dev, hx, cy - 20, hx + 9, cy + 18, WHITE);
        lcdDrawLine(dev, hx - 9, cy + 18, hx + 9, cy + 18, WHITE);
    }
}

static void draw_window_icon(TFT_t *dev, int cx, int cy)
{
    lcdDrawRect(dev, cx - 30, cy - 28, cx + 30, cy + 22, WHITE);
    lcdDrawLine(dev, cx, cy - 28, cx, cy + 22, WHITE);
    lcdDrawLine(dev, cx - 30, cy - 3, cx + 30, cy - 3, WHITE);
    lcdDrawLine(dev, cx - 35, cy + 22, cx + 35, cy + 22, WHITE);
}

/* ---- Panel / Display ---- */

static void draw_panel(TFT_t *dev, FontxFile *fx, int idx)
{
    int px, py, cx, cy;
    panel_origin(idx, &px, &py);
    panel_icon_center(idx, &cx, &cy);

    device_t *d = &devices[idx];

    switch (idx) {
    case DEVICE_AC:     draw_ac_icon(dev, cx, cy);     break;
    case DEVICE_FAN:    draw_fan_icon(dev, cx, cy);    break;
    case DEVICE_RACK:   draw_rack_icon(dev, cx, cy);   break;
    case DEVICE_WINDOW: draw_window_icon(dev, cx, cy); break;
    }

    uint8_t *label = (uint8_t *)(d->state ? "ON" : "OFF");
    int text_w = (d->state ? 2 : 3) * 8;
    int tx = px + (PANEL_W - text_w) / 2;
    int ty = py + PANEL_H - 10;
    lcdDrawString(dev, fx, tx, ty, label, d->state ? GREEN : RED);

    int label_w = d->char_count * CN_W + (d->char_count - 1) * CN_GAP;
    int lx = px + (PANEL_W - label_w) / 2;
    int ly = py + 4;
    draw_cn_label(dev, lx, ly, d->chars, d->char_count, d->color);
}

static void draw_dividers(TFT_t *dev)
{
    lcdDrawFillRect(dev, PANEL_W - 1, 0, PANEL_W, CONFIG_HEIGHT - 1, GRAY);
    lcdDrawFillRect(dev, 0, PANEL_H - 1, CONFIG_WIDTH - 1, PANEL_H, GRAY);
}

static void refresh_display(TFT_t *dev, FontxFile *fx)
{
    lcdFillScreen(dev, BLACK);
    draw_dividers(dev);
    for (int i = 0; i < DEVICE_COUNT; i++)
        draw_panel(dev, fx, i);
    lcdDrawFinish(dev);
}

/* ==================================================================
 * TCP Server
 * ================================================================== */

static void tcp_server_task(void *pvParameters)
{
    int listen_sock = socket(AF_INET, SOCK_STREAM, 0);
    if (listen_sock < 0) {
        ESP_LOGE(TAG, "socket() failed: %d", errno);
        vTaskDelete(NULL);
        return;
    }

    int opt = 1;
    setsockopt(listen_sock, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));

    struct sockaddr_in addr = {
        .sin_family = AF_INET,
        .sin_port = htons(TCP_PORT),
        .sin_addr.s_addr = htonl(INADDR_ANY),
    };
    if (bind(listen_sock, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
        ESP_LOGE(TAG, "bind() failed: %d", errno);
        close(listen_sock);
        vTaskDelete(NULL);
        return;
    }

    if (listen(listen_sock, 3) < 0) {
        ESP_LOGE(TAG, "listen() failed: %d", errno);
        close(listen_sock);
        vTaskDelete(NULL);
        return;
    }

    /* Make listen socket non-blocking so accept() never blocks the loop */
    fcntl(listen_sock, F_SETFL, O_NONBLOCK);

    ESP_LOGI(TAG, "TCP server listening on port %d", TCP_PORT);

    int client_sock = -1;

    while (1) {
        /* --- Always try to accept (non-blocking): catches reconnects fast --- */
        struct sockaddr_in client_addr;
        socklen_t addr_len = sizeof(client_addr);
        int new_sock = accept(listen_sock, (struct sockaddr *)&client_addr, &addr_len);
        if (new_sock >= 0) {
            ESP_LOGI(TAG, "TCP client connected");
            if (client_sock >= 0) close(client_sock);
            client_sock = new_sock;
            struct timeval rcv_timeout = { .tv_sec = 1, .tv_usec = 0 };
            setsockopt(client_sock, SOL_SOCKET, SO_RCVTIMEO, &rcv_timeout, sizeof(rcv_timeout));
        }

        /* --- Read from current client --- */
        if (client_sock >= 0) {
            uint8_t data;
            int n = recv(client_sock, &data, 1, 0);
            if (n == 0) {
                ESP_LOGI(TAG, "TCP client disconnected");
                close(client_sock);
                client_sock = -1;
            } else if (n < 0) {
                if (errno != EAGAIN && errno != EWOULDBLOCK) {
                    ESP_LOGI(TAG, "TCP recv error (errno=%d); closing", errno);
                    close(client_sock);
                    client_sock = -1;
                }
            } else {
                ESP_LOGI(TAG, "TCP recv: 0x%02X", data);
                for (int i = 0; i < DEVICE_COUNT; i++) {
                    bool new_state = (data >> i) & 0x01;
                    if (devices[i].state != new_state) {
                        devices[i].state = new_state;
                        ESP_LOGI(TAG, "  Device %d -> %s", i, new_state ? "ON" : "OFF");
                    }
                }
                display_dirty = true;
            }
        }

        vTaskDelay(100 / portTICK_PERIOD_MS);
    }
}

/* ==================================================================
 * WiFi Station
 * ================================================================== */

static void wifi_event_handler(void *arg, esp_event_base_t base,
                               int32_t id, void *event_data)
{
    if (base == WIFI_EVENT && id == WIFI_EVENT_STA_START) {
        esp_wifi_connect();
    } else if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
        ESP_LOGW(TAG, "WiFi disconnected; reconnecting...");
        esp_wifi_connect();
    } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        ip_event_got_ip_t *ev = (ip_event_got_ip_t *)event_data;
        ESP_LOGI(TAG, "WiFi connected; IP: " IPSTR, IP2STR(&ev->ip_info.ip));
        xEventGroupSetBits(wifi_event_group, WIFI_CONNECTED_BIT);
    }
}

static void wifi_init_sta(void)
{
    wifi_event_group = xEventGroupCreate();

    esp_netif_init();
    esp_event_loop_create_default();
    esp_netif_create_default_wifi_sta();

    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    esp_wifi_init(&cfg);

    esp_event_handler_instance_t inst_any_id, inst_got_ip;
    esp_event_handler_instance_register(WIFI_EVENT, ESP_EVENT_ANY_ID,
                                        &wifi_event_handler, NULL, &inst_any_id);
    esp_event_handler_instance_register(IP_EVENT, IP_EVENT_STA_GOT_IP,
                                        &wifi_event_handler, NULL, &inst_got_ip);

    wifi_config_t wifi_config = {
        .sta = {
            .ssid = WIFI_SSID,
            .password = WIFI_PASSWORD,
            .threshold.authmode = WIFI_AUTH_WPA2_PSK,
        },
    };
    esp_wifi_set_mode(WIFI_MODE_STA);
    esp_wifi_set_config(WIFI_IF_STA, &wifi_config);
    esp_wifi_start();

    ESP_LOGI(TAG, "WiFi STA started; waiting for connection...");

    /* Wait for WiFi to connect (timeout 30s) */
    EventBits_t bits = xEventGroupWaitBits(wifi_event_group, WIFI_CONNECTED_BIT,
                                           pdFALSE, pdTRUE, 30000 / portTICK_PERIOD_MS);
    if (bits & WIFI_CONNECTED_BIT) {
        ESP_LOGI(TAG, "WiFi connected successfully");
    } else {
        ESP_LOGW(TAG, "WiFi connect timeout; starting TCP server anyway");
    }
}

/* ==================================================================
 * Main Task
 * ================================================================== */

static void smart_home_task(void *pvParameters)
{
    InitFontx(display_fx, "/spiffs/ILGH16XB.FNT", "");

    TFT_t *dev = &display_dev;
    spi_master_init(dev, CONFIG_MOSI_GPIO, CONFIG_SCLK_GPIO, CONFIG_CS_GPIO,
                    CONFIG_DC_GPIO, CONFIG_RESET_GPIO, CONFIG_BL_GPIO);
    lcdInit(dev, CONFIG_WIDTH, CONFIG_HEIGHT, CONFIG_OFFSETX, CONFIG_OFFSETY);

#if CONFIG_INVERSION
    ESP_LOGI(TAG, "Enable Display Inversion");
    lcdInversionOff(dev);
#endif

    devices[DEVICE_AC]     = (device_t){.chars = chars_ac,     .char_count = 2, .color = CYAN,   .state = false};
    devices[DEVICE_FAN]    = (device_t){.chars = chars_fan,    .char_count = 2, .color = GREEN,  .state = false};
    devices[DEVICE_RACK]   = (device_t){.chars = chars_rack,   .char_count = 3, .color = YELLOW, .state = false};
    devices[DEVICE_WINDOW] = (device_t){.chars = chars_window, .char_count = 2, .color = PURPLE, .state = false};

    /* Draw initial screen before WiFi connects */
    refresh_display(dev, display_fx);

    /* Connect WiFi */
    wifi_init_sta();

    /* Start TCP server */
    xTaskCreate(tcp_server_task, "tcp_server", 4096, NULL, 3, NULL);

    /* Main loop: refresh display when state changes */
    while (1) {
        if (display_dirty) {
            refresh_display(dev, display_fx);
            display_dirty = false;
        }
        vTaskDelay(200 / portTICK_PERIOD_MS);
    }
}

void app_main(void)
{
    esp_err_t ret = nvs_flash_init();
    if (ret == ESP_ERR_NVS_NO_FREE_PAGES || ret == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        ret = nvs_flash_init();
    }
    ESP_ERROR_CHECK(ret);

    ESP_LOGI(TAG, "Mounting SPIFFS");

    esp_vfs_spiffs_conf_t conf = {
        .base_path = "/spiffs",
        .partition_label = NULL,
        .max_files = 4,
        .format_if_mount_failed = true,
    };

    ret = esp_vfs_spiffs_register(&conf);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "SPIFFS mount failed: %s", esp_err_to_name(ret));
        return;
    }

    size_t total = 0, used = 0;
    esp_spiffs_info(NULL, &total, &used);
    ESP_LOGI(TAG, "SPIFFS: total=%d used=%d", total, used);

    xTaskCreate(smart_home_task, "smart_home", 1024 * 8, NULL, 2, NULL);
}
