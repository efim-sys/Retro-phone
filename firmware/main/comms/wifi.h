#pragma once

/**
 * @brief One-time Wi-Fi/network subsystem initialization (NVS, netif, event
 *        loop, Wi-Fi driver, event handlers, STA mode start).
 *        This function is idempotent and may be called more than once.
 */
void wifi_init(void);

/**
 * @brief Load the WPA credentials list and connect to the first reachable
 *        network from it.
 *        Safe to call repeatedly: requires @ref wifi_init to have run (it is
 *        invoked automatically if needed) and performs no double-initialization.
 */
void wifi_connect(void);

/**
 * @brief Scan for nearby access points and print them to the console.
 */
void wifi_scan_networks(void);