#include "peer_transfer.h"
#include "tcp/tcp.h"

#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static void serve_file(FILE *request) {
    // Le a linha GET e usa o mesmo socket para enviar a resposta.
    int fd = fileno(request);
    char line[30];
    if (fgets(line, sizeof(line), request) == NULL ||
        strncmp(line, "GET ", 4) != 0) {
        send_all(fd, "ERR\n", 4);
        return;
    }
    char *newline = strchr(line, '\n');
    if (newline == NULL) {
        send_all(fd, "RGT ERR\n", 8);
        return;
    }
    *newline = '\0';
    const char *name = line + 4;
    if (!is_valid_filename(name)) {
        send_all(fd, "RGT ERR\n", 8);
        return;
    }

    // Abre o ficheiro local e confirma que pode ser transferido.
    int file = open(name, O_RDONLY | O_NONBLOCK | O_NOFOLLOW);
    struct stat info;
    if (file < 0 || fstat(file, &info) != 0 || !S_ISREG(info.st_mode) ||
        info.st_size < 0 || info.st_size > MAX_FILE_SIZE) {
        if (file >= 0) {
            close(file);
        }
        send_all(fd, "RGT NOK\n", 8);
        return;
    }

    // Envia primeiro o tamanho e depois os bytes do ficheiro, por blocos.
    char header[32];
    size_t remaining = (size_t)info.st_size;
    int length = snprintf(header, sizeof(header), "RGT OK %zu ", remaining);
    bool sent = send_all(fd, header, (size_t)length);
    char data[8192];
    while (sent && remaining > 0) {
        size_t chunk = remaining < sizeof(data) ? remaining : sizeof(data);
        ssize_t count = read(file, data, chunk);
        if (count < 0 && errno == EINTR) {
            continue;
        }
        if (count <= 0) {
            sent = false;
            break;
        }
        sent = send_all(fd, data, (size_t)count);
        remaining -= (size_t)count;
    }
    // A mudanca de linha termina a resposta e fica fora dos dados do ficheiro.
    if (sent) {
        send_all(fd, "\n", 1);
    }
    close(file);
}

static void *accept_peers(void *argument) {
    // Cada ligacao serve um pedido. Depois volta a esperar por outro peer.
    int listener = *(int *)argument;
    for (;;) {
        int fd = accept_tcp(listener);
        if (fd < 0) {
            if (errno != EINTR) {
                perror("Erro ao aceitar ligacao de um peer");
                sleep(1);
            }
            continue;
        }
        FILE *request = fdopen(fd, "r");
        if (request == NULL) {
            close(fd);
            continue;
        }
        serve_file(request);
        fclose(request);
    }
    return NULL;
}

bool start_peer_server(const char *port) {
    static int listener;
    listener = listen_tcp((unsigned short)atoi(port));
    if (listener < 0) {
        perror("Erro ao iniciar servidor TCP de peer");
        return false;
    }

    // O servidor continua a aceitar pedidos enquanto o utilizador comunica com o DS.
    pthread_t thread;
    int error = pthread_create(&thread, NULL, accept_peers, &listener);
    if (error != 0) {
        fprintf(stderr, "Erro ao iniciar servidor TCP de peer: %s\n", strerror(error));
        close(listener);
        return false;
    }
    pthread_detach(thread);
    return true;
}

static bool store_file(FILE *stream, const char *name, size_t remaining) {
    // So substitui o destino depois de receber o ficheiro completo.
    char temporary[] = ".netbox-XXXXXX";
    int fd = mkstemp(temporary);
    if (fd < 0) {
        return false;
    }
    FILE *file = fdopen(fd, "wb");
    if (file == NULL) {
        close(fd);
        unlink(temporary);
        return false;
    }

    // Le exatamente o tamanho anunciado. Os dados podem conter mudancas de linha.
    char buffer[8192];
    bool success = true;
    while (remaining > 0) {
        size_t chunk = remaining < sizeof(buffer) ? remaining : sizeof(buffer);
        if (fread(buffer, 1, chunk, stream) != chunk ||
            fwrite(buffer, 1, chunk, file) != chunk) {
            success = false;
            break;
        }
        remaining -= chunk;
    }
    if (success && fgetc(stream) != '\n') {
        success = false;
    }
    if (fclose(file) != 0) {
        success = false;
    }
    if (success && rename(temporary, name) == 0) {
        return true;
    }
    // Se a transferencia falhar, apaga o ficheiro temporario.
    unlink(temporary);
    return false;
}

bool download_file(const struct sockaddr_in *address, const char *name) {
    int fd = connect_tcp(address);
    if (fd < 0) {
        int connection_error = errno;
        char ip[INET_ADDRSTRLEN];
        inet_ntop(AF_INET, &address->sin_addr, ip, sizeof(ip));
        if (connection_error == EINPROGRESS) {
            connection_error = ETIMEDOUT;
        }
        fprintf(stderr, "Erro ao ligar ao peer %s:%u: %s.\n",
                ip, (unsigned int)ntohs(address->sin_port), strerror(connection_error));
        return false;
    }
    FILE *stream = fdopen(fd, "r");
    if (stream == NULL) {
        close(fd);
        puts("Erro ao abrir a ligacao ao peer.");
        return false;
    }

    // Envia o pedido GET e le o inicio da resposta antes dos dados binarios.
    char request[32];
    int length = snprintf(request, sizeof(request), "GET %s\n", name);
    char header[8];
    char size_field[9];
    size_t digits = 0;
    size_t size;
    bool success = false;
    if (!send_all(fd, request, (size_t)length) || fgets(header, sizeof(header), stream) == NULL) {
        puts("Erro de comunicacao com o peer.");
    } else if (strcmp(header, "RGT NOK") == 0 && fgetc(stream) == '\n') {
        puts("O ficheiro nao esta disponivel no peer.");
    } else if (strcmp(header, "RGT ERR") == 0 || strcmp(header, "ERR\n") == 0) {
        puts("O peer rejeitou o pedido.");
    } else if (strcmp(header, "RGT OK ") == 0) {
        // O primeiro espaco depois do tamanho marca o inicio do ficheiro.
        int character = fgetc(stream);
        while (character >= '0' && character <= '9' && digits < sizeof(size_field) - 1) {
            size_field[digits++] = (char)character;
            character = fgetc(stream);
        }
        size_field[digits] = '\0';
        if (character != ' ' || !parse_file_size(size_field, &size)) {
            puts("Tamanho invalido na resposta do peer.");
        } else if (store_file(stream, name, size)) {
            printf("Ficheiro guardado em ./%s (%zu bytes).\n", name, size);
            success = true;
        } else {
            puts("Erro: transferencia incompleta ou impossivel guardar o ficheiro.");
        }
    } else {
        puts("Resposta invalida do peer.");
    }
    fclose(stream);
    return success;
}
