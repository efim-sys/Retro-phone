#include "wifi_config.h"

#include "esp_log.h"

#include <stdio.h>
#include <string.h>

static const char *TAG = "WIFI_CFG";

static wifi_cred_t s_creds[WIFI_CRED_MAX_NETWORKS];
static int s_creds_count = 0;

int wifi_creds_load(const char *path)
{
    FILE *f = fopen(path, "r");
    if (!f) {
        ESP_LOGE(TAG, "Failed to open %s", path);
        return 0;
    }

    int count = 0;
    char line[128];

    while (fgets(line, sizeof(line), f) && count < WIFI_CRED_MAX_NETWORKS) {
        line[strcspn(line, "\r\n")] = 0;
        if (strlen(line) == 0) continue;

        char *ssid = strtok(line, ",");
        char *pass = strtok(NULL, ",");
        if (!ssid || strlen(ssid) == 0) continue;

        strncpy(s_creds[count].ssid, ssid, WIFI_CRED_SSID_LEN - 1);
        s_creds[count].ssid[WIFI_CRED_SSID_LEN - 1] = '\0';

        if (pass) {
            strncpy(s_creds[count].pass, pass, WIFI_CRED_PASS_LEN - 1);
            s_creds[count].pass[WIFI_CRED_PASS_LEN - 1] = '\0';
        } else {
            s_creds[count].pass[0] = '\0';
        }

        ESP_LOGI(TAG, "WiFi[%d]: SSID=\"%s\"", count, s_creds[count].ssid);
        count++;
    }

    fclose(f);

    s_creds_count = count;
    return count;
}

int wifi_creds_count(void)
{
    return s_creds_count;
}

const wifi_cred_t *wifi_creds_get(int index)
{
    if (index < 0 || index >= s_creds_count) {
        return NULL;
    }
    return &s_creds[index];
}