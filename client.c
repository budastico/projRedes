#include "client.h"
#include "peer.h"
#include "udp/udp.h"

#include <arpa/inet.h>
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define LIST_RESPONSE_SIZE 1258 // espaco para a resposta do list com 50 nomes e para terminar a string

// Valida a password usada nos comandos que exigem autenticacao.
static bool is_valid_password(const char *password) {
    if (strlen(password) != 8) {
        return false;
    }
    for (int i = 0; i < 8; i++) {
        if (!isalnum((unsigned char)password[i])) {
            return false;
        }
    }
    return true;
}

#define ASCII_ALNUM "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789"

bool is_valid_label(const char *label) {
    size_t length = strlen(label);
    return length >= 1 && length <= 20 && strspn(label, ASCII_ALNUM "-_") == length;
}

// Aceita nomes com ate 24 caracteres e extensao de tres caracteres alfanumericos.
bool is_valid_filename(const char *filename) {
    size_t length = strlen(filename);
    if (length < 5 || length > 24) {
        return false;
    }

    // A partir do fim, recua tres caracteres da extensao e mais um para o ponto.
    // O strspn conta quantos caracteres permitidos encontra seguidos.
    const char *extension = filename + length - 4;
    return *extension == '.' &&
           strspn(extension + 1, ASCII_ALNUM) == 3 &&
           strspn(filename, ASCII_ALNUM "-_") == (size_t)(extension - filename);
}

bool is_valid_port(const char *port) {
    if (*port == '\0' || port[strspn(port, "0123456789")] != '\0') {
        return false;
    }

    unsigned long number = strtoul(port, NULL, 10);
    return number >= 1 && number <= 65535;
}

// Valida a lista inteira antes de mostrar qualquer nome.
static bool print_file_list(char *list) {
    // Cada nome fica na propria resposta. Trocamos os espacos por '\0' e
    // guardamos ponteiros para o inicio dos nomes, sem fazer copias.
    const char *names[50];
    size_t count = 0;
    for (char *name = list; ; ) {
        char *space = strchr(name, ' ');
        if (space != NULL) {
            *space = '\0';
        }
        if (count == sizeof(names) / sizeof(names[0]) || !is_valid_filename(name)) {
            return false;
        }
        names[count++] = name;
        if (space == NULL) {
            break;
        }
        name = space + 1;
    }

    puts("Ficheiros disponiveis:");
    for (size_t i = 0; i < count; i++) {
        printf("- %s\n", names[i]);
    }
    return true;
}

// Valida o UID antes de o enviar para o Directory Server.
bool is_valid_uid(const char *uid) {
    if (strlen(uid) != 6) {
        return false;
    }
    for (int i = 0; i < 6; i++) {
        if (!isdigit((unsigned char)uid[i])) {
            return false;
        }
    }
    return true;
}

bool configure_address(struct sockaddr_in *address, const ClientState *state) {
    // A configuracao do endereco ficou separada para ser usada por UDP e TCP.
    memset(address, 0, sizeof(*address));
    address->sin_family = AF_INET;
    // O htons coloca os bytes da porta na ordem usada na rede.
    address->sin_port = htons((uint16_t)atoi(state->ds_port));

    if (inet_pton(AF_INET, state->ds_ip, &address->sin_addr) != 1) {
        fprintf(stderr, "Erro: endereco IP do DS invalido.\n");
        return false;
    }

    return true;
}

// Confirma o tipo e o estado da resposta antes de mexer na sessao.
// O retorno true serve ao login para saber quando pode guardar as credenciais.
static bool send_udp_command(const char *message, const char *expected, ClientState *state) {
    static const struct {
        const char *response;
        const char *description;
        bool clear_session;
    } replies[] = {
        {"RLI OK", "Login bem-sucedido.", false},
        {"RLI REG", "Registado com sucesso.", false},
        {"RLI NOK", "Password incorreta.", false},
        {"RLO OK", "Logout bem-sucedido.", true},
        {"RLO NLG", "Nao tens sessao iniciada.", true},
        {"RLO UNR", "O utilizador ja nao esta registado.", true},
        {"RLO WRP", "Password incorreta.", false},
        {"RUR OK", "Registo cancelado com sucesso.", true},
        {"RUR NOK", "Nao tens sessao iniciada.", true},
        {"RUR UNR", "O utilizador ja nao esta registado.", true},
        {"RUR WRP", "Password incorreta.", false},
        {"RPB OK", "Ficheiro publicado com sucesso.", false},
        {"RPB NLG", "Erro: Nao tens sessao iniciada.", true},
        {"RPB UNR", "Erro: O utilizador ja nao esta registado.", true},
        {"RPB WRP", "Erro: Password incorreta.", false},
        {"RPB NOK", "Erro: Nao foi possivel publicar o ficheiro.", false},
        {"RRM OK", "Ficheiro removido com sucesso.", false},
        {"RRM NLG", "Erro: Nao tens sessao iniciada.", true},
        {"RRM UNR", "Erro: O utilizador ja nao esta registado.", true},
        {"RRM WRP", "Erro: Password incorreta.", false},
        {"RRM NOK", "Erro: O ficheiro nao esta publicado por este utilizador.", false},
        {"RLS NOK", "Nao existem ficheiros publicados.", false}
    };

    char response[LIST_RESPONSE_SIZE];
    struct sockaddr_in address;
    if (!configure_address(&address, state) ||
        !request_ds_udp(&address, message, response, sizeof(response))) {
        return false;
    }
    if (strcmp(response, "ERR") == 0) {
        puts("O DS rejeitou o pedido.");
        return false;
    }
    // O prefixo identifica o pedido. O estado tem de corresponder por inteiro.
    if (strncmp(response, expected, 3) == 0) {
        if (strcmp(response + 3, " ERR") == 0) {
            puts("O DS rejeitou o pedido.");
            return false;
        }
        for (size_t i = 0; i < sizeof(replies) / sizeof(replies[0]); i++) {
            if (strcmp(response, replies[i].response) == 0) {
                puts(replies[i].description);
                if (replies[i].clear_session) {
                    state->is_logged_in = false;
                    state->current_uid[0] = '\0';
                    state->current_pass[0] = '\0';
                }
                return strcmp(response, "RLI OK") == 0 || strcmp(response, "RLI REG") == 0;
            }
        }
        if (strncmp(response, "RLS OK ", 7) == 0 && print_file_list(response + 7)) {
            return false;
        }
    }
    puts("Resposta invalida do DS.");
    return false;
}

static void handle_login(const char *uid, const char *password,
                         ClientState *state) {
    if (!is_valid_uid(uid)) {
        printf("Erro: UID invalido. Deve ter 6 digitos.\n");
        return;
    }
    if (!is_valid_password(password)) {
        printf("Erro: Password invalida. Deve ter 8 caracteres alfanumericos.\n");
        return;
    }

    char message[BUFFER_SIZE];
    snprintf(message, sizeof(message), "LIN %s %s %s\n",
             uid, password, state->peer_port);
    // Guardamos o UID e a password depois de o DS confirmar o login ou o registo.
    if (send_udp_command(message, "RLI", state)) {
        snprintf(state->current_uid, sizeof(state->current_uid), "%s", uid);
        snprintf(state->current_pass, sizeof(state->current_pass), "%s", password);
        state->is_logged_in = true;
    }
}

static void handle_logout(ClientState *state) {
    if (!state->is_logged_in) {
        printf("Erro: Nao tens sessao iniciada.\n");
        return;
    }

    // O DS usa as credenciais guardadas para terminar a sessao atual.
    char message[BUFFER_SIZE];
    snprintf(message, sizeof(message), "LOU %s %s\n",
             state->current_uid, state->current_pass);
    send_udp_command(message, "RLO", state);
}

static void handle_unregister(ClientState *state) {
    if (!state->is_logged_in) {
        printf("Erro: Nao tens sessao iniciada para desregistar.\n");
        return;
    }

    // O unregister tambem termina a sessao quando o DS responde OK.
    char message[BUFFER_SIZE];
    snprintf(message, sizeof(message), "UNR %s %s\n",
             state->current_uid, state->current_pass);
    send_udp_command(message, "RUR", state);
}

static void handle_publish(const char *filename, const char *label,
                           ClientState *state) {
    if (!state->is_logged_in) {
        printf("Erro: Nao tens sessao iniciada.\n");
        return;
    }
    if (!is_valid_filename(filename)) {
        printf("Erro: Nome de ficheiro invalido. Usa uma extensao de 3 caracteres alfanumericos (maximo 24 caracteres no nome completo).\n");
        return;
    }

    if (!is_valid_label(label)) {
        puts("Erro: Etiqueta invalida. Usa 1 a 20 letras, digitos, hifens ou underscores.");
        return;
    }

    // O DS guarda apenas os metadados; o ficheiro continua local.
    struct stat file_info;
    if (stat(filename, &file_info) != 0 || !S_ISREG(file_info.st_mode)) {
        printf("Erro: O ficheiro nao existe ou nao e valido.\n");
        return;
    }
    if (file_info.st_size > MAX_FILE_SIZE) {
        printf("Erro: O ficheiro nao pode exceder 10 MB.\n");
        return;
    }

    char message[BUFFER_SIZE];
    snprintf(message, sizeof(message), "PUB %s %s %s %lld %s\n",
             state->current_uid, state->current_pass, filename,
             (long long)file_info.st_size, label);
    send_udp_command(message, "RPB", state);
}

static void handle_remove(const char *filename, ClientState *state) {
    if (!state->is_logged_in) {
        printf("Erro: Nao tens sessao iniciada.\n");
        return;
    }
    if (!is_valid_filename(filename)) {
        printf("Erro: Nome de ficheiro invalido. Usa uma extensao de 3 caracteres alfanumericos (maximo 24 caracteres no nome completo).\n");
        return;
    }

    char message[BUFFER_SIZE];
    snprintf(message, sizeof(message), "REM %s %s %s\n",
             state->current_uid, state->current_pass, filename);
    send_udp_command(message, "RRM", state);
}

static void handle_list(ClientState *state) {
    // O list nao exige login e apenas pede os nomes conhecidos pelo DS.
    send_udp_command("LST\n", "RLS", state);
}

// Inicialização
void client_state_init(ClientState *state) {
    // Inicializa o estado e aplica os valores por defeito do enunciado.
    memset(state, 0, sizeof(*state));
    snprintf(state->ds_ip, sizeof(state->ds_ip), "%s", DEFAULT_DS_IP);
    snprintf(state->ds_port, sizeof(state->ds_port), "%s", DEFAULT_DS_PORT);
}

// Argumentos do terminal
bool parse_arguments(int argc, char *argv[], ClientState *state) {
    // O peer port e obrigatorio; IP e porta do DS podem usar os defaults.
    int option;
    bool has_peer_port = false;

    // Os dois pontos a seguir a cada letra dizem ao getopt que a opcao
    // precisa de um valor. Esse valor fica em optarg.
    while ((option = getopt(argc, argv, "m:n:p:")) != -1) {
        switch (option) {
            case 'm':
                if (!is_valid_port(optarg)) {
                    fprintf(stderr, "Erro: A porta do peer deve ser um inteiro entre 1 e 65535.\n");
                    return false;
                }
                snprintf(state->peer_port, sizeof(state->peer_port), "%lu",
                         strtoul(optarg, NULL, 10));
                has_peer_port = true;
                break;
            case 'n': {
                struct in_addr address;
                if (inet_pton(AF_INET, optarg, &address) != 1) {
                    fprintf(stderr, "Erro: O endereco do DS deve ser um IPv4 valido.\n");
                    return false;
                }
                snprintf(state->ds_ip, sizeof(state->ds_ip), "%s", optarg);
                break;
            }
            case 'p':
                if (!is_valid_port(optarg)) {
                    fprintf(stderr, "Erro: A porta do DS deve ser um inteiro entre 1 e 65535.\n");
                    return false;
                }
                snprintf(state->ds_port, sizeof(state->ds_port), "%lu",
                         strtoul(optarg, NULL, 10));
                break;
            default:
                fprintf(stderr, "Uso: %s -m peerport [-n DSIP] [-p DSport]\n",
                        argv[0]);
                return false;
        }
    }

    if (!has_peer_port) {
        fprintf(stderr, "Erro: O argumento -m peerport e obrigatorio!\n");
        return false;
    }

    return true;
}

// Separa a linha e chama a funcao que trata do comando.
void process_command(char *input, ClientState *state) {
    // O strtok_r altera a linha e guarda em rest o ponto onde ficou.
    // Nas chamadas seguintes, NULL faz a leitura continuar a partir dai.
    const char *whitespace = " \t\r\n\v\f";
    char *rest;
    char *command = strtok_r(input, whitespace, &rest);
    if (command == NULL) {
        return;
    }
    char *arg1 = strtok_r(NULL, whitespace, &rest);
    char *arg2 = strtok_r(NULL, whitespace, &rest);
    if (strtok_r(NULL, whitespace, &rest) != NULL) {
        puts("Erro: Demasiados argumentos.");
        return;
    }
    int parsed = 1 + (arg1 != NULL) + (arg2 != NULL);

    if (strcmp(command, "login") == 0) {
        if (state->is_logged_in) {
            printf("Erro: Ja tens sessao iniciada. Faz logout primeiro.\n");
            return;
        }
        if (parsed != 3) {
            printf("Erro: Comando login requer UID e password.\n");
            return;
        }
        handle_login(arg1, arg2, state);
    } else if (strcmp(command, "logout") == 0) {
        if (parsed != 1) {
            puts("Erro: Comando logout nao requer argumentos.");
            return;
        }
        handle_logout(state);
    } else if (strcmp(command, "unregister") == 0) {
        if (parsed != 1) {
            puts("Erro: Comando unregister nao requer argumentos.");
            return;
        }
        handle_unregister(state);
    } else if (strcmp(command, "publish") == 0) {
        if (parsed != 3) {
            printf("Erro: Comando publish requer filename e label.\n");
            return;
        }
        handle_publish(arg1, arg2, state);
    } else if (strcmp(command, "remove") == 0) {
        if (parsed != 2) {
            printf("Erro: Comando remove requer filename.\n");
            return;
        }
        handle_remove(arg1, state);
    } else if (strcmp(command, "list") == 0) {
        if (parsed != 1) {
            printf("Erro: Comando list nao requer argumentos.\n");
            return;
        }
        handle_list(state);
    } else if (strcmp(command, "versions") == 0) {
        if (parsed != 2) {
            printf("Erro: Comando versions requer filename.\n");
            return;
        }
        handle_versions(arg1, state);
    } else if (strcmp(command, "get") == 0) {
        if (parsed != 2) {
            puts("Erro: Comando get requer filename.");
            return;
        }
        handle_get(arg1, state);
    } else if (strcmp(command, "exit") == 0) {
        if (parsed != 1) {
            puts("Erro: Comando exit nao requer argumentos.");
            return;
        }
        if (state->is_logged_in) {
            printf("Erro: Ainda tens sessao iniciada. Da logout primeiro.\n");
        } else {
            printf("A sair...\n");
            clear_versions(state);
            exit(EXIT_SUCCESS);
        }
    } else {
        printf("Comando desconhecido.\n");
    }
}
