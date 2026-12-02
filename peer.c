#include "peer.h"
#include "peer_transfer.h"
#include "tcp/tcp.h"
#include "udp/udp.h"

#include <arpa/inet.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static bool decimal_field(const char *field, size_t digits, size_t *value) {
    size_t length = strlen(field);
    if (length == 0 || length > digits || strspn(field, "0123456789") != length) {
        return false;
    }
    *value = strtoul(field, NULL, 10);
    return true;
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

typedef struct {
    const char *uid;
    size_t size;
    const char *label;
    const char *date;
    bool available;
} Version;

struct VersionList {
    char filename[25];
    // Os ponteiros para UID, etiqueta e data apontam para dentro desta resposta.
    // Mantemos o buffer enquanto a lista estiver guardada.
    char *response;
    Version *versions;
    size_t count;
    struct VersionList *next;
};

static void free_version_list(struct VersionList *list) {
    free(list->versions);
    free(list->response);
    free(list);
}

void clear_versions(ClientState *state) {
    while (state->version_lists != NULL) {
        struct VersionList *list = state->version_lists;
        state->version_lists = list->next;
        free_version_list(list);
    }
}

// Devolve o endereco do ponteiro para esta lista, que fica no estado ou no
// next da lista anterior. Assim podemos inserir ou substituir a lista.
static struct VersionList **find_version_list(ClientState *state, const char *filename) {
    struct VersionList **entry = &state->version_lists;
    while (*entry != NULL && strcmp((*entry)->filename, filename) != 0) {
        entry = &(*entry)->next;
    }
    return entry;
}

static bool parse_versions(struct VersionList *list) {
    const char *payload = list->response + 7; // Ignora "RVR OK ".
    // Cada versao ocupa cinco campos. Contar os separadores permite reservar
    // a memoria para todas as versoes de uma vez.
    size_t fields = 1;
    for (const char *c = payload; *c != '\0'; c++) {
        fields += *c == ' ';
    }
    if (fields % 5 != 0) {
        return false;
    }

    list->versions = calloc(fields / 5, sizeof(*list->versions));
    if (list->versions == NULL) {
        return false;
    }

    // O strsep troca cada espaco por '\0' e avanca rest. Dois espacos seguidos
    // deixam um campo vazio, que pode ser detetado na validacao.
    char *rest = list->response + 7;
    while (rest != NULL) {
        Version *version = &list->versions[list->count];
        version->uid = strsep(&rest, " ");
        char *size = strsep(&rest, " ");
        version->label = strsep(&rest, " ");
        version->date = strsep(&rest, " ");
        char *availability = strsep(&rest, " ");
        if (!is_valid_uid(version->uid) || size == NULL ||
            !parse_file_size(size, &version->size) || version->label == NULL ||
            !is_valid_label(version->label) || version->date == NULL ||
            *version->date == '\0' || availability == NULL ||
            (strcmp(availability, "AVL") != 0 && strcmp(availability, "NAV") != 0)) {
            return false;
        }
        version->available = strcmp(availability, "AVL") == 0;
        list->count++;
    }
    return true;
}

static void print_versions(const struct VersionList *list) {
    puts("Versoes publicadas:");
    for (size_t i = 0; i < list->count; i++) {
        const Version *version = &list->versions[i];
        const char *date = version->date;
        char formatted_date[20];
        // O enunciado nao fixa o formato de publication_time.
        if (strlen(date) == 15 && strspn(date, "0123456789") == 8 &&
            strspn(date + 9, "0123456789") == 6) {
            format_version_date(date, formatted_date, sizeof(formatted_date));
            date = formatted_date;
        }

        printf("\nVersao %zu\n", i + 1);
        printf("  UID: %s\n", version->uid);
        printf("  Tamanho: %zu bytes\n", version->size);
        printf("  Label: %s\n", version->label);
        printf("  Data: %s\n", date);
        printf("  Disponibilidade: %s\n", version->available ? "Disponivel" : "Indisponivel");
    }
}

// Pede as versoes por TCP e guarda a resposta validada para o get deste ficheiro.
void handle_versions(const char *filename, ClientState *state) {
    if (!is_valid_filename(filename)) {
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
    // O fdopen permite ler o socket com getline. O fclose fecha tambem o socket.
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
    fclose(stream);
    if (received < 1 || response[received - 1] != '\n' ||
        memchr(response, '\0', (size_t)received) != NULL) {
        puts("Erro: Resposta ausente ou invalida do DS.");
        free(response);
        return;
    }
    response[received - 1] = '\0';

    // Um NOK apaga a lista anterior deste ficheiro. Uma lista nova so entra
    // no estado depois de passar a validacao de todos os campos.
    struct VersionList **entry = find_version_list(state, filename);
    if (strcmp(response, "RVR NOK") == 0) {
        if (*entry != NULL) {
            struct VersionList *old = *entry;
            *entry = old->next;
            free_version_list(old);
        }
        puts("Nao existem versoes disponiveis para este recurso.");
        free(response);
        return;
    }
    if (strcmp(response, "RVR ERR") == 0 || strcmp(response, "ERR") == 0) {
        puts("O DS rejeitou o pedido de versoes.");
        free(response);
        return;
    }

    struct VersionList *list = calloc(1, sizeof(*list));
    if (list == NULL) {
        puts("Erro: Nao foi possivel guardar as versoes.");
        free(response);
        return;
    }
    list->response = response;
    if (strncmp(response, "RVR OK ", 7) != 0 || !parse_versions(list)) {
        puts("Erro: Nao foi possivel interpretar as versoes do DS.");
        free_version_list(list);
        return;
    }
    strcpy(list->filename, filename);
    if (*entry != NULL) {
        list->next = (*entry)->next;
        free_version_list(*entry);
    }
    *entry = list;
    print_versions(list);
}

// Confirma a disponibilidade do UID escolhido e obtem o IP e a porta atuais.
static bool locate_publisher(const char *filename, const char *uid,
                             const ClientState *state, struct sockaddr_in *peer) {
    char request[40];
    char response[BUFFER_SIZE];
    snprintf(request, sizeof(request), "WHR %s %s\n", filename, uid);
    struct sockaddr_in address;
    if (!configure_address(&address, state) ||
        !request_ds_udp(&address, request, response, sizeof(response))) {
        return false;
    }
    if (strcmp(response, "RWH NOK") == 0) {
        puts("A publicacao ou o peer nao esta disponivel.");
        return false;
    }

    if (strcmp(response, "RWH ERR") == 0 || strcmp(response, "ERR") == 0) {
        puts("O DS rejeitou o pedido de localizacao.");
        return false;
    }

    char *ip = response + 7;
    char *separator = strncmp(response, "RWH OK ", 7) == 0 ? strchr(ip, ' ') : NULL;
    if (separator == NULL) {
        puts("O DS enviou uma localizacao invalida.");
        return false;
    }
    *separator = '\0';
    const char *port = separator + 1;
    *peer = (struct sockaddr_in){.sin_family = AF_INET};
    if (!is_valid_port(port) || inet_pton(AF_INET, ip, &peer->sin_addr) != 1) {
        puts("O DS enviou uma localizacao invalida.");
        return false;
    }

    peer->sin_port = htons((uint16_t)strtoul(port, NULL, 10));
    printf("Peer %s disponivel para %s em %s:%s.\n", uid, filename, ip, port);
    return true;
}

static const Version *choose_version(const struct VersionList *list) {
    if (list->count == 1) {
        return &list->versions[0];
    }

    print_versions(list);
    printf("Escreve o UID da versao que queres descarregar (Enter cancela): ");
    // A pergunta nao acaba em '\n'. Forca a escrita antes de esperar pelo UID.
    fflush(stdout);

    char *input = NULL;
    size_t capacity = 0;
    ssize_t length = getline(&input, &capacity, stdin);
    const Version *selected = NULL;
    if (length > 0 && memchr(input, '\0', (size_t)length) == NULL) {
        if (input[length - 1] == '\n') {
            input[length - 1] = '\0';
        }
        for (size_t i = 0; i < list->count; i++) {
            if (strcmp(input, list->versions[i].uid) == 0) {
                selected = &list->versions[i];
                break;
            }
        }
        if (selected == NULL && *input != '\0') {
            puts("Erro: Escolhe um UID da lista de versoes.");
        }
    }
    free(input);
    return selected;
}

void handle_get(const char *filename, ClientState *state) {
    if (!is_valid_filename(filename)) {
        puts("Erro: Nome de ficheiro invalido.");
        return;
    }

    const struct VersionList *list = *find_version_list(state, filename);
    if (list == NULL) {
        printf("Consulta primeiro as versoes com versions %s.\n", filename);
        return;
    }
    const Version *version = choose_version(list);
    if (version == NULL) {
        return;
    }
    if (!version->available) {
        printf("O peer %s estava indisponivel. Atualiza a lista com versions %s.\n",
               version->uid, filename);
        return;
    }

    // A disponibilidade pode mudar desde o versions. Faz WHR para este UID
    // antes de abrir a ligacao TCP para receber o ficheiro.
    struct sockaddr_in peer;
    if (locate_publisher(filename, version->uid, state, &peer)) {
        download_file(&peer, filename);
    }
}
