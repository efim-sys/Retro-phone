#include "wifi.h"
#include "wifi_config.h"

#include "nvs_flash.h"
#include "esp_netif.h"
#include "esp_wifi.h"
#include "esp_event.h"
#include "esp_log.h"

#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"

#include <stdlib.h>
#include <string.h>

#define WIFI_LIST_PATH "/spiffs/wifi_list.csv"

#define MAXIMUM_RETRY            3
#define WIFI_CONNECT_TIMEOUT_MS 15000

#define WIFI_CONNECTED_BIT BIT0
#define WIFI_FAIL_BIT      BIT1

static const char *TAG = "WIFI";

static EventGroupHandle_t s_wifi_event_group;
static bool s_wifi_initialized = false;

static int  s_retry_num = 0;
static bool s_wifi_connecting = false;

static void wifi_event_handler(void *arg, esp_event_base_t event_base,
                               int32_t event_id, void *event_data)
{
    if (event_base == WIFI_EVENT && event_id == WIFI_EVENT_STA_START) {
        if (s_wifi_connecting) {
            esp_wifi_connect();
            ESP_LOGI(TAG, "Attempting connection...");
        }
    }
    else if (event_base == WIFI_EVENT && event_id == WIFI_EVENT_STA_DISCONNECTED) {
        if (s_wifi_connecting && s_retry_num < MAXIMUM_RETRY) {
            esp_wifi_connect();
            s_retry_num++;
            ESP_LOGW(TAG, "Retry %d/%d", s_retry_num, MAXIMUM_RETRY);
        } else if (s_wifi_connecting) {
            xEventGroupSetBits(s_wifi_event_group, WIFI_FAIL_BIT);
        }
    }
    else if (event_base == IP_EVENT && event_id == IP_EVENT_STA_GOT_IP) {
        ip_event_got_ip_t *event = (ip_event_got_ip_t *)event_data;
        ESP_LOGI(TAG, "Connected! IP: " IPSTR, IP2STR(&event->ip_info.ip));
        s_retry_num = 0;
        s_wifi_connecting = false;
        xEventGroupSetBits(s_wifi_event_group, WIFI_CONNECTED_BIT);
    }
}

void wifi_init(void)
{
    if (s_wifi_initialized) {
        ESP_LOGI(TAG, "Wi-Fi already initialized, skipping");
        return;
    }

    esp_err_t ret = nvs_flash_init();
    if (ret == ESP_ERR_NVS_NO_FREE_PAGES || ret == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        ret = nvs_flash_init();
    }
    ESP_ERROR_CHECK(ret);

    s_wifi_event_group = xEventGroupCreate();

    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    esp_netif_create_default_wifi_sta();

    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&cfg));

    esp_event_handler_instance_t instance_any_id;
    esp_event_handler_instance_t instance_got_ip;
    ESP_ERROR_CHECK(esp_event_handler_instance_register(WIFI_EVENT, ESP_EVENT_ANY_ID,
                                                        &wifi_event_handler, NULL, &instance_any_id));
    ESP_ERROR_CHECK(esp_event_handler_instance_register(IP_EVENT, IP_EVENT_STA_GOT_IP,
                                                        &wifi_event_handler, NULL, &instance_got_ip));

    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
    ESP_ERROR_CHECK(esp_wifi_start());
    ESP_ERROR_CHECK(esp_wifi_set_ps(WIFI_PS_NONE));

    s_wifi_initialized = true;
}

/* Scan the air and rank the configured credentials by the strongest RSSI seen
 * for their SSID. Credentials whose network is not in range end up last (they
 * keep the -128 sentinel but can still be tried as a fallback). Returns the
 * number of credentials written to `order`/`rssi`. */
static int rank_creds_by_rssi(const wifi_cred_t **order, int *rssi, int max)
{
    int count = wifi_creds_count();
    if (count > max) {
        count = max;
    }

    for (int i = 0; i < count; i++) {
        order[i] = wifi_creds_get(i);
        rssi[i] = -128;
    }

    wifi_scan_config_t scan_config = {
        .ssid = NULL,
        .bssid = NULL,
        .channel = 0,                 // scan all channels
        .show_hidden = true,
        .scan_type = WIFI_SCAN_TYPE_ACTIVE,
    };

    esp_err_t err = esp_wifi_scan_start(&scan_config, true);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Wi-Fi scan failed: %s (using configured order)", esp_err_to_name(err));
        return count;
    }

    uint16_t ap_count = 0;
    if (esp_wifi_scan_get_ap_num(&ap_count) != ESP_OK || ap_count == 0) {
        ESP_LOGW(TAG, "No access points found (using configured order)");
        return count;
    }

    wifi_ap_record_t *records = malloc(sizeof(*records) * ap_count);
    if (records == NULL) {
        ESP_LOGE(TAG, "Out of memory for scan results (using configured order)");
        return count;
    }

    if (esp_wifi_scan_get_ap_records(&ap_count, records) != ESP_OK) {
        ESP_LOGE(TAG, "Failed to read scan results (using configured order)");
        free(records);
        return count;
    }

    ESP_LOGI(TAG, "Scan found %d access points", ap_count);

    for (int a = 0; a < ap_count; a++) {
        for (int c = 0; c < count; c++) {
            if (strcmp(order[c]->ssid, (const char *)records[a].ssid) != 0) {
                continue;
            }
            if (records[a].rssi > rssi[c]) {
                rssi[c] = records[a].rssi;   // keep the strongest BSSID per SSID
            }
        }
    }
    free(records);

    /* Insertion sort: strongest RSSI first, unseen networks last. */
    for (int i = 1; i < count; i++) {
        const wifi_cred_t *cred = order[i];
        int r = rssi[i];
        int j = i - 1;
        while (j >= 0 && rssi[j] < r) {
            order[j + 1] = order[j];
            rssi[j + 1] = rssi[j];
            j--;
        }
        order[j + 1] = cred;
        rssi[j + 1] = r;
    }

    for (int i = 0; i < count; i++) {
        if (rssi[i] == -128) {
            ESP_LOGI(TAG, "  %d. %s (not in range)", i + 1, order[i]->ssid);
        } else {
            ESP_LOGI(TAG, "  %d. %s (%d dBm)", i + 1, order[i]->ssid, rssi[i]);
        }
    }

    return count;
}

void wifi_connect(void)
{
    wifi_init();

    if (wifi_creds_count() == 0) {
        wifi_creds_load(WIFI_LIST_PATH);
    }

    int count = wifi_creds_count();
    if (count == 0) {
        ESP_LOGE(TAG, "No WiFi credentials found in %s", WIFI_LIST_PATH);
        return;
    }

    ESP_LOGI(TAG, "Loaded %d WiFi networks", count);

    /* Try the configured network with the best signal first. */
    const wifi_cred_t *order[WIFI_CRED_MAX_NETWORKS];
    int rssi[WIFI_CRED_MAX_NETWORKS];
    count = rank_creds_by_rssi(order, rssi, WIFI_CRED_MAX_NETWORKS);

    for (int i = 0; i < count; i++) {
        const wifi_cred_t *cred = order[i];

        s_retry_num = 0;
        s_wifi_connecting = true;
        xEventGroupClearBits(s_wifi_event_group, WIFI_CONNECTED_BIT | WIFI_FAIL_BIT);

        wifi_config_t wifi_config = {0};
        strncpy((char *)wifi_config.sta.ssid, cred->ssid, sizeof(wifi_config.sta.ssid) - 1);
        strncpy((char *)wifi_config.sta.password, cred->pass, sizeof(wifi_config.sta.password) - 1);
        wifi_config.sta.threshold.authmode = WIFI_AUTH_WPA2_PSK;

        esp_wifi_disconnect();
        ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_STA, &wifi_config));

        ESP_LOGI(TAG, "Trying [%d/%d]: %s", i + 1, count, cred->ssid);

        esp_wifi_connect();

        EventBits_t bits = xEventGroupWaitBits(s_wifi_event_group,
                WIFI_CONNECTED_BIT | WIFI_FAIL_BIT,
                pdFALSE, pdFALSE,
                pdMS_TO_TICKS(WIFI_CONNECT_TIMEOUT_MS));

        if (bits & WIFI_CONNECTED_BIT) {
            ESP_LOGI(TAG, "Connected to %s", cred->ssid);
            return;
        }

        s_wifi_connecting = false;
        esp_wifi_disconnect();
        ESP_LOGW(TAG, "Failed %s, trying next...", cred->ssid);
    }

    ESP_LOGE(TAG, "Could not connect to any WiFi network");
}

void wifi_scan_networks(void)
{
    wifi_scan_config_t scan_config = {
        .ssid = NULL,
        .bssid = NULL,
        .channel = 0, // 0 означает сканировать все доступные каналы
        .show_hidden = true, // Искать в том числе скрытые сети
        .scan_type = WIFI_SCAN_TYPE_ACTIVE,
    };

    ESP_ERROR_CHECK(esp_wifi_scan_start(&scan_config, true));

    uint16_t number_of_ap = 0;
    ESP_ERROR_CHECK(esp_wifi_scan_get_ap_num(&number_of_ap));
    ESP_LOGI(TAG, "Сканирование завершено. Найдено точек доступа: %d", number_of_ap);

    if (number_of_ap > 0) {
        // Выделяем память на стеке под массив структур найденных сетей
        wifi_ap_record_t *ap_info = (wifi_ap_record_t *)malloc(sizeof(wifi_ap_record_t) * number_of_ap);
        if (ap_info == NULL) {
            ESP_LOGE(TAG, "Не удалось выделить память для списка сетей!");
            return;
        }

        // Заполняем выделенный массив реальными данными
        ESP_ERROR_CHECK(esp_wifi_scan_get_ap_records(&number_of_ap, ap_info));

        // Выводим результат в консоль красивой таблицей
        printf("\n%-32s | %-7s | %-4s\n", "SSID (Имя сети)", "Channel", "RSSI");
        printf("---------------------------------------------------------\n");
        for (int i = 0; i < number_of_ap; i++) {
            printf("%-32s | %-7d | %-4d dBm\n",
                   ap_info[i].ssid,
                   ap_info[i].primary,
                   ap_info[i].rssi);
        }
        printf("\n");

        // Освобождаем выделенную память!
        free(ap_info);
    }
}