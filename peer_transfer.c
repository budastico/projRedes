#include "peer_transfer.h"
#include "tcp/tcp.h"

#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <semaphore.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define MAX_PEER_TRANSFERS 4
static sem_t transfer_slots;

static void serve_file(FILE *request) {
    // O fileno devolve o descritor do socket para responder com send_all.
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

    // O_NOFOLLOW recusa links simbolicos. O_NONBLOCK evita ficar preso no
    // open se o nome for de um pipe. O fstat confirma o tipo do ficheiro aberto.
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

// Cada thread trata um pedido, fecha a ligacao e devolve a vaga ao semaforo.
static void *serve_peer(void *argument) {
    int fd = *(int *)argument;
    free(argument);
    FILE *request = fdopen(fd, "r");
    if (request == NULL) {
        close(fd);
    } else {
        serve_file(request);
        fclose(request);
    }
    sem_post(&transfer_slots);
    return NULL;
}

static void *accept_peers(void *argument) {
    int listener = *(int *)argument;
    for (;;) {
        // O semaforo so deixa aceitar outra ligacao quando ha uma vaga livre.
        if (sem_wait(&transfer_slots) != 0) {
            if (errno == EINTR) {
                continue;
            }
            perror("Erro ao aguardar por uma vaga de transferencia");
            break;
        }
        int fd = accept_tcp(listener);
        if (fd < 0) {
            int accept_error = errno;
            sem_post(&transfer_slots);
            if (accept_error != EINTR) {
                errno = accept_error;
                perror("Erro ao aceitar ligacao de um peer");
                sleep(1);
            }
            continue;
        }
        // A thread recebe uma copia do descritor que continua valida depois
        // desta volta do ciclo. A propria thread liberta-a quando a le.
        int *connection = malloc(sizeof(*connection));
        if (connection != NULL) {
            *connection = fd;
            pthread_t thread;
            if (pthread_create(&thread, NULL, serve_peer, connection) == 0) {
                // A thread liberta os seus recursos ao terminar, sem pthread_join.
                pthread_detach(thread);
                continue;
            }
            free(connection);
        }
        close(fd);
        sem_post(&transfer_slots);
    }
    close(listener);
    return NULL;
}

bool start_peer_server(const char *port) {
    // O descritor tem de continuar acessivel a thread depois de a funcao sair.
    static int listener;
    listener = listen_tcp((unsigned short)atoi(port));
    if (listener < 0) {
        perror("Erro ao iniciar servidor TCP de peer");
        return false;
    }
    if (sem_init(&transfer_slots, 0, MAX_PEER_TRANSFERS) != 0) {
        perror("Erro ao configurar o limite de transferencias");
        close(listener);
        return false;
    }

    // O servidor continua a aceitar pedidos enquanto o utilizador comunica com o DS.
    pthread_t thread;
    int error = pthread_create(&thread, NULL, accept_peers, &listener);
    if (error != 0) {
        fprintf(stderr, "Erro ao iniciar servidor TCP de peer: %s\n", strerror(error));
        sem_destroy(&transfer_slots);
        close(listener);
        return false;
    }
    pthread_detach(thread);
    return true;
}

static bool store_file(FILE *stream, const char *name, size_t remaining) {
    // So substitui o destino depois de receber o ficheiro completo.
    char temporary[] = ".netbox-XXXXXX";
    // O mkstemp troca os X por um sufixo unico e abre o ficheiro temporario.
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
    // Depois dos bytes do ficheiro ainda tem de chegar o '\n' do protocolo.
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
    // O fgets le ate sete caracteres aqui. Assim fica no inicio do tamanho
    // em RGT OK e deixa o '\n' por ler em RGT NOK ou RGT ERR.
    char header[8];
    char size_field[9];
    size_t digits = 0;
    size_t size;
    bool success = false;
    if (!send_all(fd, request, (size_t)length) || fgets(header, sizeof(header), stream) == NULL) {
        puts("Erro de comunicacao com o peer.");
    } else if (strcmp(header, "RGT NOK") == 0 || strcmp(header, "RGT ERR") == 0) {
        if (fgetc(stream) != '\n') {
            puts("Resposta invalida do peer.");
        } else if (strcmp(header, "RGT NOK") == 0) {
            puts("O ficheiro nao esta disponivel no peer.");
        } else {
            puts("O peer rejeitou o pedido.");
        }
    } else if (strcmp(header, "ERR\n") == 0) {
        puts("O peer rejeitou o pedido.");
    } else if (strcmp(header, "RGT OK ") == 0) {
        // O primeiro espaco depois do tamanho marca o inicio do ficheiro.
        // O fgetc devolve int para distinguir todos os bytes de EOF.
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
