#pragma once

#define WIFI_CRED_MAX_NETWORKS 8
#define WIFI_CRED_SSID_LEN     33
#define WIFI_CRED_PASS_LEN     64

typedef struct {
    char ssid[WIFI_CRED_SSID_LEN];
    char pass[WIFI_CRED_PASS_LEN];
} wifi_cred_t;

/**
 * @brief Load Wi-Fi credentials from a CSV file ("ssid,password\n" per line).
 * @param path Path to the credentials file (e.g. "/spiffs/wifi_list.csv").
 * @return Number of credentials loaded, or 0 on failure/empty file.
 */
int wifi_creds_load(const char *path);

/**
 * @brief Number of credentials currently loaded.
 */
int wifi_creds_count(void);

/**
 * @brief Get a loaded credential by index.
 * @param index Index in [0, wifi_creds_count()).
 * @return Pointer to the credential, or NULL if index is out of range.
 */
const wifi_cred_t *wifi_creds_get(int index);