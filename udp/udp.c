#include "udp.h"

#include <string.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

#define MAX_UDP_ATTEMPTS 3
#define UDP_TIMEOUT_USEC 500000

static int open_udp_socket(void) {
    int fd = socket(AF_INET, SOCK_DGRAM, 0);
    if (fd >= 0) {
        struct timeval timeout = {.tv_usec = UDP_TIMEOUT_USEC};
        setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout));
    }
    return fd;
}

ssize_t udp_request(const struct sockaddr_in *address, const char *message,
                    char *response, size_t capacity) {
    int socket_fd = open_udp_socket();
    if (socket_fd < 0) {
        return -1;
    }
    struct sockaddr_in ds_address = *address;

    ssize_t response_length = -1;

    // Reenvia a mensagem ate MAX_UDP_ATTEMPTS (3) vezes.
    for (int attempt = 0; attempt < MAX_UDP_ATTEMPTS; attempt++) {
        socklen_t address_length = sizeof(ds_address);
        sendto(socket_fd, message, strlen(message), 0,
               (struct sockaddr *)&ds_address, address_length);

        response_length = recvfrom(socket_fd, response, capacity, 0,
                                   (struct sockaddr *)&ds_address,
                                   &address_length);
        if (response_length > 0) {
            break;
        }
    }
    close(socket_fd);
    return response_length;
}

// O socket ligado so recebe datagramas do endereco indicado.
ssize_t udp_request_from_server(const struct sockaddr_in *address, const char *message,
                               char *response, size_t capacity) {
    int fd = open_udp_socket();
    if (fd < 0) {
        return -1;
    }
    if (connect(fd, (const struct sockaddr *)address, sizeof(*address)) != 0) {
        close(fd);
        return -1;
    }
    // Se o DS nao responder, volta a enviar o pedido.
    ssize_t length = -1;
    for (int attempt = 0; attempt < MAX_UDP_ATTEMPTS; attempt++) {
        if (send(fd, message, strlen(message), 0) >= 0) {
            length = recv(fd, response, capacity, MSG_TRUNC);
            if (length >= 0) {
                break;
            }
        }
    }
    close(fd);
    return length;
}
