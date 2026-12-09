#include "udp.h"
#include "comms.h"

#include "lwip/sockets.h"
#include "lwip/netdb.h"

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "esp_log.h"

#include <string.h>

#define SERVER_IP   "IP.IP.IP.IP"
#define SERVER_PORT 4911

#define UDP_RX_BUFFER_SIZE 1536
#define UDP_RX_TASK_STACK   4096
#define UDP_RX_TASK_PRIO    5

static const char *TAG = "UDP";

static int udp_socket = 0;

void (*udp_rx_callback)(void *data, size_t length);

/**
 * @brief Задача приема UDP-пакетов.
 * Блокируется на recvfrom в бесконечном цикле. Каждый принятый пакет
 * передается в callback udp_rx_callback (если он назначен).
 */
static void udp_rx_task(void *p)
{
    struct sockaddr_in src_addr;
    socklen_t addr_len = sizeof(src_addr);
    char buffer[UDP_RX_BUFFER_SIZE];

    ESP_LOGI(TAG, "UDP receive task started");

    while (1) {
        int len = recvfrom(udp_socket, buffer, sizeof(buffer), 0,
                           (struct sockaddr *)&src_addr, &addr_len);
        if (len < 0) {
            ESP_LOGE(TAG, "Ошибка при получении пакета (recvfrom). Код ошибки: %d", errno);
            continue;
        }

        ESP_LOGD(TAG, "Получено %d байт от %s:%d", len, inet_ntoa(src_addr.sin_addr), ntohs(src_addr.sin_port));

        if (udp_rx_callback != NULL) {
            udp_rx_callback(buffer, len);
        }
    }
}

void init_udp_socket(void)
{
    udp_socket = socket(AF_INET, SOCK_DGRAM, IPPROTO_IP);
    if (udp_socket < 0) {
        ESP_LOGE(TAG, "Не удалось создать сокет. Код ошибки: %d", errno);
        return;
    }

    // Привязываем сокет к любому локальному адресу и эфемерному порту,
    // чтобы принимать входящие пакеты от сервера (например, MSG_CALL)
    struct sockaddr_in local_addr = {
        .sin_family = AF_INET,
        .sin_addr.s_addr = htonl(INADDR_ANY),
        .sin_port = htons(0),
    };

    int err = bind(udp_socket, (struct sockaddr *)&local_addr, sizeof(local_addr));
    if (err < 0) {
        ESP_LOGE(TAG, "Не удалось привязать сокет. Код ошибки: %d", errno);
        return;
    }

    // Запускаем задачу, которая ждет входящие пакеты в цикле
    if (xTaskCreate(udp_rx_task, "udp_rx", UDP_RX_TASK_STACK, NULL,
                    UDP_RX_TASK_PRIO, NULL) != pdPASS) {
        ESP_LOGE(TAG, "Не удалось создать задачу приема UDP");
    }
}

void udp_client_send_packet(const void *payload, size_t length)
{
    // 1. Создаем структуру адреса назначения (IPv4)
    struct sockaddr_in dest_addr;
    dest_addr.sin_addr.s_addr = inet_addr(SERVER_IP);
    dest_addr.sin_family = AF_INET;
    dest_addr.sin_port = htons(SERVER_PORT);

    // ESP_LOGI(TAG, "Сокет успешно создан. Отправка пакета на %s:%d...", SERVER_IP, SERVER_PORT);

    // 3. Отправляем данные
    int len = sendto(udp_socket, payload, length, 0, (struct sockaddr *)&dest_addr, sizeof(dest_addr));

    if (len < 0) {
        ESP_LOGE(TAG, "Ошибка при отправке данных (sendto). Код ошибки: %d", errno);
    } else {
        // ESP_LOGI(TAG, "Успешно отправлено %d байт: %s", len, payload);
    }
}
