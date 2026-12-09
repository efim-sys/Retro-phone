#pragma once

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Callback, вызываемый из UDP-задачи приема для каждого входящего
 *        пакета (например, MSG_CALL от сервера).
 * @param data   Указатель на принятые данные (валиден только на время вызова).
 * @param length Число принятых байт.
 */
extern void (*udp_rx_callback)(void *data, size_t length);

void wifi_init(void);

void wifi_connect(void);

void wifi_scan_networks(void);

void init_udp_socket(void);

void udp_client_send_packet(const void *payload, size_t length);

#ifdef __cplusplus
}
#endif