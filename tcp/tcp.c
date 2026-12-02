#include "tcp.h"

#include <errno.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

// Aplica limites de espera ao ler e escrever no socket.
static void set_timeouts(int fd) {
    struct timeval timeout = {.tv_sec = 5};
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout));
    setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &timeout, sizeof(timeout));
}

int connect_tcp(const struct sockaddr_in *address) {
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd >= 0) {
        set_timeouts(fd);
        if (connect(fd, (const struct sockaddr *)address, sizeof(*address)) == 0) {
            return fd;
        }
        // Guarda o erro da ligacao antes de fechar o socket.
        int connection_error = errno;
        close(fd);
        errno = connection_error;
    }
    return -1;
}

bool send_all(int fd, const void *data, size_t length) {
    // Uma chamada a send pode enviar so parte dos dados.
    const char *bytes = data;
    while (length > 0) {
        // Se o peer tiver fechado a ligacao, trata o erro do send sem SIGPIPE.
        ssize_t written = send(fd, bytes, length, MSG_NOSIGNAL);
        if (written < 0 && errno == EINTR) {
            continue;
        }
        if (written <= 0) {
            return false;
        }
        // Avanca ate ao primeiro byte que ainda falta enviar.
        bytes += written;
        length -= (size_t)written;
    }
    return true;
}

int listen_tcp(unsigned short port) {
    int listener = socket(AF_INET, SOCK_STREAM, 0);
    if (listener < 0) {
        return -1;
    }
    // Permite voltar a usar a porta quando a aplicacao reinicia.
    int reuse = 1;
    setsockopt(listener, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse));
    struct sockaddr_in address = {
        .sin_family = AF_INET,
        .sin_port = htons(port),
        .sin_addr.s_addr = htonl(INADDR_ANY)
    };
    // O bind reserva a porta local e o listen permite receber ligacoes.
    if (bind(listener, (const struct sockaddr *)&address, sizeof(address)) != 0 ||
        listen(listener, SOMAXCONN) != 0) {
        int listen_error = errno;
        close(listener);
        errno = listen_error;
        return -1;
    }

    return listener;
}

int accept_tcp(int listener) {
    // O accept devolve um socket novo. O listener fica para as ligacoes seguintes.
    int fd = accept(listener, NULL, NULL);
    if (fd >= 0) {
        set_timeouts(fd);
    }
    return fd;
}
