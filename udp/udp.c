#include "udp.h"

#include <stdio.h>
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

// Em UDP, o connect fixa o IP e a porta do DS. Depois podemos usar send e recv,
// e o socket so aceita datagramas vindos desse endereco.
static ssize_t udp_request_from_server(const struct sockaddr_in *address, const char *message,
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
            // O MSG_TRUNC devolve o tamanho real, mesmo se o datagrama nao couber.
            length = recv(fd, response, capacity, MSG_TRUNC);
            if (length >= 0) {
                break;
            }
        }
    }
    close(fd);
    return length;
}


// Recebe um datagrama inteiro do DS e valida o fim da linha.
bool request_ds_udp(const struct sockaddr_in *address, const char *message,
                    char *response, size_t capacity) {
    ssize_t length = udp_request_from_server(address, message, response, capacity);
    if (length < 0) {
        puts("Erro: Sem resposta do servidor DS.");
        return false;
    }
    if (length == 0 || (size_t)length > capacity ||
        response[length - 1] != '\n' ||
        memchr(response, '\0', (size_t)length) != NULL ||
        memchr(response, '\n', (size_t)length - 1) != NULL) {
        puts("Resposta invalida do DS.");
        return false;
    }
    // Reaproveita o lugar do '\n' para terminar a string usada no cliente.
    response[length - 1] = '\0';
    return true;
}
