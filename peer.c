#include "peer.h"
#include "peer_transfer.h"
#include "tcp/tcp.h"
#include "udp/udp.h"

#include <arpa/inet.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static bool ascii_alnum(char c) {
    return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') ||
           (c >= 'A' && c <= 'Z');
}

bool valid_filename(const char *name) {
    size_t length = strlen(name);
    if (length < 5 || length > 24 || name[length - 4] != '.') {
        return false;
    }
    // Valida o nome antes do ponto. A extensao tem sempre tres caracteres.
    for (size_t i = 0; i < length - 4; i++) {
        if (!ascii_alnum(name[i]) && name[i] != '-' && name[i] != '_') {
            return false;
        }
    }
    return ascii_alnum(name[length - 3]) && ascii_alnum(name[length - 2]) &&
           ascii_alnum(name[length - 1]);
}

static bool decimal_field(const char *field, size_t digits, size_t *value) {
    size_t length = strlen(field);
    if (length == 0 || length > digits || strspn(field, "0123456789") != length) {
        return false;
    }
    *value = strtoul(field, NULL, 10);
    return true;
}

static bool valid_port(const char *port) {
    size_t value;
    return decimal_field(port, 5, &value) && value > 0 && value <= 65535;
}

bool parse_file_size(const char *field, size_t *size) {
    return decimal_field(field, 8, size) && *size <= MAX_FILE_SIZE;
}

static void format_version_date(const char *date, char *formatted_date,
                                size_t formatted_size) {
    snprintf(formatted_date, formatted_size, "%c%c/%c%c/%c%c%c%c %c%c:%c%c:%c%c",
             date[6], date[7], date[4], date[5], date[0], date[1], date[2],
             date[3], date[9], date[10], date[11], date[12], date[13],
             date[14]);
}

static bool valid_label(const char *label) {
    size_t length = strlen(label);
    return length >= 1 && length <= 20 &&
           strspn(label, "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_") == length;
}

static void print_versions(char *response) {
    char *save_pointer = NULL;
    char *token = strtok_r(response, " ", &save_pointer);
    char *status = strtok_r(NULL, " ", &save_pointer);
    if (token == NULL || strcmp(token, "RVR") != 0 || status == NULL) {
        puts("Resposta invalida do DS.");
        return;
    }
    if (strcmp(status, "NOK") == 0 && *save_pointer == '\0') {
        puts("Nao existem versoes disponiveis para este recurso.");
        return;
    }
    if (strcmp(status, "OK") != 0 || *save_pointer == '\0') {
        puts("O DS rejeitou o pedido de versoes ou enviou uma resposta invalida.");
        return;
    }

    printf("Versoes disponiveis:\n");
    // Cada versao ocupa cinco campos seguidos na resposta do DS.
    int version_number = 1;
    while ((token = strtok_r(NULL, " \n", &save_pointer)) != NULL) {
        char *uid = token;
        char *size = strtok_r(NULL, " \n", &save_pointer);
        char *label = strtok_r(NULL, " \n", &save_pointer);
        char *date = strtok_r(NULL, " \n", &save_pointer);
        char *availability = strtok_r(NULL, " \n", &save_pointer);

        // Confirma que recebeu os cinco campos antes de os usar.
        size_t file_size;
        if (!is_valid_uid(uid) || size == NULL || !parse_file_size(size, &file_size) ||
            label == NULL || !valid_label(label) || date == NULL ||
            strlen(date) != 15 || strspn(date, "0123456789") != 8 ||
            strspn(date + 9, "0123456789") != 6 || availability == NULL ||
            (strcmp(availability, "AVL") != 0 && strcmp(availability, "NAV") != 0)) {
            puts("Resposta invalida do DS.");
            return;
        }
        char formatted_date[20];
        format_version_date(date, formatted_date, sizeof(formatted_date));

        if (strcmp(availability, "AVL") == 0) {
            availability = "Disponivel";
        } else if (strcmp(availability, "NAV") == 0) {
            availability = "Indisponivel";
        }

        printf("\nVersao %d\n", version_number++);
        printf("  UID: %s\n", uid);
        printf("  Tamanho: %s bytes\n", size);
        printf("  Label: %s\n", label);
        printf("  Data: %s\n", formatted_date);
        printf("  Disponibilidade: %s\n", availability);
    }
}

void handle_versions(const char *filename, ClientState *state) {
    if (!valid_filename(filename)) {
        puts("Erro: Nome de ficheiro invalido.");
        return;
    }

    struct sockaddr_in address;
    if (!configure_address(&address, state)) {
        return;
    }
    int fd = connect_tcp(&address);
    if (fd < 0) {
        perror("Erro ao ligar ao DS por TCP");
        return;
    }
    FILE *stream = fdopen(fd, "r");
    if (stream == NULL) {
        perror("Erro ao abrir ligacao ao DS");
        close(fd);
        return;
    }

    char request[32];
    int length = snprintf(request, sizeof(request), "VRS %s\n", filename);
    char *response = NULL;
    size_t capacity = 0;
    // O TCP pode entregar a resposta em partes. Le ate ao fim da linha.
    ssize_t received = -1;
    if (send_all(fd, request, (size_t)length)) {
        received = getline(&response, &capacity, stream);
    }
    if (received < 1 || response[received - 1] != '\n' ||
        memchr(response, '\0', (size_t)received) != NULL) {
        puts("Erro: Resposta ausente ou invalida do DS.");
    } else {
        response[received - 1] = '\0';
        print_versions(response);
    }
    free(response);
    fclose(stream);
}

// Envia o pedido WHR por UDP e devolve a resposta sem o '\n' final.
static bool send_where_request(const char *message, const ClientState *state,
                         char *response, size_t capacity) {
    struct sockaddr_in address;
    if (!configure_address(&address, state)) {
        return false;
    }
    ssize_t length = udp_request_from_server(&address, message, response, capacity);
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
    response[length - 1] = '\0';
    return true;
}

void handle_where(const char *filename, const char *uid, ClientState *state) {
    if (!valid_filename(filename) || !is_valid_uid(uid)) {
        puts("Erro: Nome de ficheiro ou UID invalido.");
        return;
    }

    // Limpa a escolha anterior para que um pedido falhado nao reutilize esse peer.
    state->selected_filename[0] = '\0';
    char request[40];
    char response[BUFFER_SIZE];
    snprintf(request, sizeof(request), "WHR %s %s\n", filename, uid);
    if (!send_where_request(request, state, response, sizeof(response))) {
        return;
    }
    if (strcmp(response, "RWH NOK") == 0) {
        puts("A publicacao ou o peer nao esta disponivel.");
        return;
    }

    char ip[INET_ADDRSTRLEN];
    char port[6];
    int consumed = 0;
    struct sockaddr_in peer = {.sin_family = AF_INET};
    if (strncmp(response, "RWH OK ", 7) != 0 ||
        sscanf(response + 7, "%15[^ ] %5[0-9]%n", ip, port, &consumed) != 2 ||
        response[7 + consumed] != '\0' || !valid_port(port) ||
        inet_pton(AF_INET, ip, &peer.sin_addr) != 1) {
        puts("O DS rejeitou a pesquisa ou enviou uma localizacao invalida.");
        return;
    }

    // Guarda o endereco que o get vai usar para este ficheiro.
    peer.sin_port = htons((unsigned short)atoi(port));
    state->selected_peer = peer;
    strcpy(state->selected_filename, filename);
    printf("Peer %s disponivel para %s em %s:%s. Usa get %s.\n",
           uid, filename, ip, port, filename);
}

void handle_get(const char *filename, ClientState *state) {
    if (!valid_filename(filename)) {
        puts("Erro: Nome de ficheiro invalido.");
    } else if (strcmp(filename, state->selected_filename) != 0) {
        printf("Localiza primeiro um peer com where %s UID.\n", filename);
    } else {
        download_file(&state->selected_peer, filename);
    }
}
