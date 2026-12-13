/*
 * airflash demo: an app worth flashing and monitoring over Wi-Fi.
 *
 *  - joins Wi-Fi with ESP-IDF's example_connect(), then starts airflash (one call)
 *  - a "sensor" task logs a made-up reading every 2 s: watch it with idf.py airflash-monitor
 *  - a web page on port 80 shows the version, uptime and reset reason, and has links that crash the app
 *    in four different ways: watch the crash in airflash-monitor, then fetch it with idf.py airflash-coredump
 */
#include <inttypes.h>
#include <stdio.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_app_desc.h"
#include "esp_event.h"
#include "esp_http_server.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_random.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "nvs_flash.h"
#include "protocol_examples_common.h"
#include "airflash.h"

static const char *TAG = "demo";

// ---------------------------------------------------------------------------------------------------------------
// Something to watch in idf.py airflash-monitor

static void sensor_task(void *arg)
{
    for (uint32_t n = 1;; n++) {
        int tenths = 220 + esp_random() % 40;  // a made-up temperature, 22.0 to 25.9 °C
        ESP_LOGI(TAG, "reading #%" PRIu32 ": %d.%d C", n, tenths / 10, tenths % 10);
        if (n % 5 == 0) {
            printf("plain printf works too: %" PRIu32 " readings so far\n", n);  // captured like ESP_LOGx
        }
        vTaskDelay(pdMS_TO_TICKS(2000));
    }
}

// ---------------------------------------------------------------------------------------------------------------
// Four ways to crash. Each one runs 3 s after the click, so the web page gets its answer first.

enum { CRASH_ABORT, CRASH_NULL, CRASH_STACK, CRASH_WDT };
static const char *const CRASH_NAMES[] = { "abort", "null", "stack", "wdt" };
static volatile bool s_crashing;  // one crash at a time

static void eat_stack(int depth)
{
    volatile uint8_t buf[256];  // a big local variable: every level takes ~300 bytes of stack
    for (size_t i = 0; i < sizeof(buf); i++) {
        buf[i] = depth;
    }
    // Let other tasks run. FreeRTOS checks a task's stack whenever it switches away from it, and stops the app with
    // "***ERROR*** A stack overflow in task stack_eater has been detected" once the end of the stack was written.
    vTaskDelay(1);
    if (depth < 1000) {  // always true: the 2 KB stack runs out after a few levels
        eat_stack(depth + 1);
    }
    buf[0]++;  // work after the call, so the compiler can't turn the recursion into a loop
}

static void stack_eater_task(void *arg)
{
    eat_stack(0);
    vTaskDelete(NULL);
}

static void crash_task(void *arg)
{
    int type = (int)(intptr_t)arg;
    for (int s = 3; s > 0; s--) {
        ESP_LOGW(TAG, "crash '%s' in %d s", CRASH_NAMES[type], s);
        vTaskDelay(pdMS_TO_TICKS(1000));
    }
    switch (type) {
    case CRASH_ABORT:
        abort();  // "abort() was called at PC ..."
    case CRASH_NULL: {
        int *volatile p = NULL;  // volatile: the compiler must really do the write below
        *p = 42;                 // "Guru Meditation Error: Core 0 panic'ed (StoreProhibited)"
        break;
    }
    case CRASH_STACK:
        xTaskCreate(stack_eater_task, "stack_eater", 2048, NULL, 1, NULL);  // a task with a small stack
        break;
    case CRASH_WDT: {
        // This task runs on core 0 at priority 1 and never waits, so core 0's idle task (priority 0) can't run.
        // The task watchdog notices after CONFIG_ESP_TASK_WDT_TIMEOUT_S (5 s) and prints its report. With ESP-IDF's
        // default settings that's all: no reboot (CONFIG_ESP_TASK_WDT_PANIC=y would make it a crash with a core
        // dump). After a little longer the loop ends and the app carries on.
        int64_t end = esp_timer_get_time() + (CONFIG_ESP_TASK_WDT_TIMEOUT_S + 3) * 1000000LL;
        while (esp_timer_get_time() < end) {
        }
        ESP_LOGW(TAG, "busy loop over: the idle task runs again");
        s_crashing = false;
        break;
    }
    }
    vTaskDelete(NULL);
}

// ---------------------------------------------------------------------------------------------------------------
// The web page (port 80; airflash itself uses 8080 and 3333 by default)

static const char *reset_reason(void)
{
    switch (esp_reset_reason()) {
    case ESP_RST_POWERON:  return "power-on";
    case ESP_RST_SW:       return "software restart (e.g. after a wireless flash)";
    case ESP_RST_PANIC:    return "crash";
    case ESP_RST_INT_WDT:  return "interrupt watchdog";
    case ESP_RST_TASK_WDT: return "task watchdog";
    case ESP_RST_BROWNOUT: return "brownout";
    default:               return "other";
    }
}

static esp_err_t page_get(httpd_req_t *req)
{
    static char page[1536];  // static: the server handles one request at a time
    const esp_app_desc_t *app = esp_app_get_description();
    snprintf(page, sizeof(page),
             "<!DOCTYPE html><html><head><meta charset='utf-8'><meta name='viewport' content='width=device-width'>"
             "<title>%s</title></head><body style='font-family:sans-serif'>"
             "<h1>%s %s</h1>"
             "<p>Up for %" PRId64 " s. Last reset: %s. Free heap: %" PRIu32 " bytes.</p>"
             "<p>Crash the app, watch it in <code>idf.py airflash-monitor</code>, then run "
             "<code>idf.py airflash-coredump</code> to see where it crashed:</p><ul>"
             "<li><a href='/crash?type=abort'>abort()</a></li>"
             "<li><a href='/crash?type=null'>write through a NULL pointer</a></li>"
             "<li><a href='/crash?type=stack'>stack overflow</a></li>"
             "<li><a href='/crash?type=wdt'>task watchdog</a>: with ESP-IDF's default settings this only prints the "
             "watchdog's report, the app doesn't reboot and keeps running</li></ul></body></html>",
             app->project_name, app->project_name, app->version, esp_timer_get_time() / 1000000,
             reset_reason(), esp_get_free_heap_size());
    httpd_resp_set_type(req, "text/html");
    return httpd_resp_sendstr(req, page);
}

static esp_err_t crash_get(httpd_req_t *req)
{
    char query[32], name[8];
    int type = -1;
    if (httpd_req_get_url_query_str(req, query, sizeof(query)) == ESP_OK &&
        httpd_query_key_value(query, "type", name, sizeof(name)) == ESP_OK) {
        for (size_t i = 0; i < sizeof(CRASH_NAMES) / sizeof(CRASH_NAMES[0]); i++) {
            if (strcmp(name, CRASH_NAMES[i]) == 0) {
                type = i;
            }
        }
    }
    if (type < 0) {
        return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "use /crash?type=abort, null, stack or wdt");
    }
    if (s_crashing) {
        return httpd_resp_sendstr(req, "a crash is already on its way");
    }
    s_crashing = true;
    // Core 0, priority 1: only matters for the watchdog crash (see crash_task)
    if (xTaskCreatePinnedToCore(crash_task, "crash", 4096, (void *)(intptr_t)type, 1, NULL, 0) != pdPASS) {
        s_crashing = false;
        return httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "out of memory");
    }
    ESP_LOGW(TAG, "crash '%s' requested from the web page", name);
    httpd_resp_set_type(req, "text/plain");
    return httpd_resp_sendstr(req, "crashing in 3 s: watch idf.py airflash-monitor");
}

static void start_web_server(void)
{
    httpd_config_t config = HTTPD_DEFAULT_CONFIG();  // port 80
    config.max_open_sockets = 3;                     // lwIP's sockets (10 by default) are shared with airflash
    config.lru_purge_enable = true;                  // a browser holding them all can't lock others out
    httpd_handle_t server;
    if (httpd_start(&server, &config) != ESP_OK) {
        ESP_LOGE(TAG, "web server didn't start");
        return;
    }
    httpd_register_uri_handler(server, &(httpd_uri_t){ .uri = "/", .method = HTTP_GET, .handler = page_get });
    httpd_register_uri_handler(server, &(httpd_uri_t){ .uri = "/crash", .method = HTTP_GET, .handler = crash_get });
}

// ---------------------------------------------------------------------------------------------------------------

void app_main(void)
{
    // Logs are already being captured: airflash starts that before app_main(), so airflash-monitor shows the boot too.
    ESP_LOGI(TAG, "%s %s starting", esp_app_get_description()->project_name, esp_app_get_description()->version);

    // The usual ESP-IDF network setup. NVS holds Wi-Fi calibration data; erase it if it's full or from another version.
    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        err = nvs_flash_init();
    }
    ESP_ERROR_CHECK(err);
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());

    // Join the Wi-Fi from menuconfig → Example Connection Configuration. No ESP_ERROR_CHECK here: if it fails, carry
    // on. On the first boot after a wireless flash, an app that isn't on the network within 60 s is rolled back by
    // airflash (the board goes back to the updater, and airflash-flash says why, e.g. a wrong password), so a bad
    // Wi-Fi setting never leaves the board unreachable.
    if (example_connect() == ESP_OK) {
        esp_netif_ip_info_t ip;
        if (esp_netif_get_ip_info(get_example_netif(), &ip) == ESP_OK) {
            ESP_LOGI(TAG, "open http://" IPSTR "/ in a browser", IP2STR(&ip.ip));
        }
    } else {
        ESP_LOGE(TAG, "no network: Wi-Fi settings in menuconfig → Example Connection Configuration");
    }

    // airflash: wireless flashing, the log stream, crash dumps. It never fails the app: problems are only logged.
    airflash_start();

    start_web_server();
    xTaskCreate(sensor_task, "sensor", 3072, NULL, 5, NULL);
}
