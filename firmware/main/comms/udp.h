#pragma once

#include <stddef.h>

/**
 * @brief Create the UDP socket, bind it to an ephemeral local port and start
 *        the receive task that dispatches packets to @ref udp_rx_callback.
 */
void init_udp_socket(void);

/**
 * @brief Send a packet to the fixed server address.
 * @param payload Data to send.
 * @param length  Number of bytes to send.
 */
void udp_client_send_packet(const void *payload, size_t length);