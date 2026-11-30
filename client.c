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

// Aceita nomes com ate 24 caracteres e extensao .txt ou .pdf.
bool is_valid_filename(const char *filename) {
    size_t length = strlen(filename);
    if (length < 5 || length > 24) {
        return false;
    }

    const char *extension = filename + length - 4;
    if (strcmp(extension, ".txt") != 0 && strcmp(extension, ".pdf") != 0) {
        return false;
    }

    for (const char *c = filename; c < extension; c++) {
        if (!isalnum((unsigned char)*c) && *c != '-' && *c != '_') {
            return false;
        }
    }

    return true;
}

bool is_valid_port(const char *port) {
    if (*port == '\0' || port[strspn(port, "0123456789")] != '\0') {
        return false;
    }

    unsigned long number = strtoul(port, NULL, 10);
    return number >= 1 && number <= 65535;
}

// Converte a resposta LST numa lista legivel para o utilizador.
static void print_file_list(const char *response) {
    char list[LIST_RESPONSE_SIZE];
    snprintf(list, sizeof(list), "%s", response + 7); // Ignora "RLS OK "

    printf("Ficheiros disponiveis:\n");
    char *filename = strtok(list, " ");  // dividir string em partes
    while (filename != NULL) {
        printf("- %s\n", filename);
        filename = strtok(NULL, " ");
    }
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
    address->sin_port = htons((uint16_t)atoi(state->ds_port));

    if (inet_pton(AF_INET, state->ds_ip, &address->sin_addr) != 1) {
        fprintf(stderr, "Erro: endereco IP do DS invalido.\n");
        return false;
    }

    return true;
}

// Envia o comando UDP e trata a resposta do DS.
static void send_udp_command(const char *message, ClientState *state) {
    struct sockaddr_in address;
    if (!configure_address(&address, state)) {
        return;
    }

    char response[LIST_RESPONSE_SIZE];
    ssize_t response_length = udp_request(&address, message, response, sizeof(response) - 1);
    if (response_length <= 0) {
        puts("Erro: Sem resposta do servidor DS (Timeout).");
        return;
    }
    // Remove o '\n' do final da resposta para nao afetar o printf.
    response[response_length] = '\0';
    if (response[response_length - 1] == '\n') {
        response[response_length - 1] = '\0';
    }

    if (strncmp(response, "RLI", 3) == 0) {
        if (strncmp(response + 4, "OK", 2) == 0) {
            printf("Login bem-sucedido.\n");
        } else if (strncmp(response + 4, "REG", 3) == 0) {
            printf("Registado com sucesso.\n");
        } else if (strncmp(response + 4, "NOK", 3) == 0) {
            printf("Password incorreta.\n");
        }
    } else if (strncmp(response, "RLO", 3) == 0) {
        if (strncmp(response + 4, "OK", 2) == 0) {
            printf("Logout bem-sucedido.\n");
        } else if (strncmp(response + 4, "NLG", 3) == 0) {
            printf("Nao tens sessao iniciada.\n");
        } else if (strncmp(response + 4, "WRP", 3) == 0) {
            printf("Password incorreta.\n");
        }
    } else if (strncmp(response, "RUR", 3) == 0) {
        if (strncmp(response + 4, "OK", 2) == 0) {
            printf("Registo cancelado com sucesso.\n");
        } else if (strncmp(response + 4, "NOK", 3) == 0) {
            printf("Nao tens sessao iniciada.\n");
        } else if (strncmp(response + 4, "WRP", 3) == 0) {
            printf("Password incorreta.\n");
        }
    } else if (strncmp(response, "RPB", 3) == 0) {
        if (strncmp(response + 4, "OK", 2) == 0) {
            printf("Ficheiro publicado com sucesso.\n");
        } else if (strncmp(response + 4, "NLG", 3) == 0) {
            printf("Erro: Nao tens sessao iniciada.\n");
        } else if (strncmp(response + 4, "WRP", 3) == 0) {
            printf("Erro: Password incorreta.\n");
        } else {
            printf("Erro: Nao foi possivel publicar o ficheiro.\n");
        }
    } else if (strncmp(response, "RRM", 3) == 0) {
        if (strncmp(response + 4, "OK", 2) == 0) {
            printf("Ficheiro removido com sucesso.\n");
        } else if (strncmp(response + 4, "NLG", 3) == 0) {
            printf("Erro: Nao tens sessao iniciada.\n");
        } else if (strncmp(response + 4, "WRP", 3) == 0) {
            printf("Erro: Password incorreta.\n");
        } else if (strncmp(response + 4, "NOK", 3) == 0) {
            printf("Erro: O ficheiro não está publicado por este utilizador.\n");
        } else {
            printf("Erro: Nao foi possivel remover o ficheiro.\n");
        }
    } else if (strncmp(response, "RLS OK", 6) == 0) {
        print_file_list(response);
    } else if (strncmp(response, "RLS NOK", 7) == 0) {
        printf("Nao existem ficheiros publicados.\n");
    } else {
        printf("Resposta desconhecida do DS: %s\n", response);
    }

    if (strncmp(response, "RLI OK", 6) == 0 ||
        strncmp(response, "RLI REG", 7) == 0) {
        state->is_logged_in = true;
    } else if (strncmp(response, "RLO OK", 6) == 0 ||
               strncmp(response, "RUR OK", 6) == 0) {
        state->is_logged_in = false;
        state->current_uid[0] = '\0';
        state->current_pass[0] = '\0';
    }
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

    // Guarda temporariamente as credenciais para logout e unregister.
    char message[BUFFER_SIZE];
    snprintf(message, sizeof(message), "LIN %s %s %s\n",
             uid, password, state->peer_port);
    snprintf(state->current_uid, sizeof(state->current_uid), "%s", uid);
    snprintf(state->current_pass, sizeof(state->current_pass), "%s", password);
    send_udp_command(message, state);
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
    send_udp_command(message, state);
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
    send_udp_command(message, state);
}

static void handle_publish(const char *filename, const char *label,
                           ClientState *state) {
    if (!state->is_logged_in) {
        printf("Erro: Nao tens sessao iniciada.\n");
        return;
    }
    if (!is_valid_filename(filename)) {
        printf("Erro: Nome de ficheiro invalido. Usa .txt ou .pdf (maximo 24 caracteres).\n");
        return;
    }

    // O DS guarda apenas os metadados; o ficheiro continua local.
    struct stat file_info;
    if (stat(filename, &file_info) != 0 || !S_ISREG(file_info.st_mode)) {
        printf("Erro: O ficheiro nao existe ou nao e valido.\n");
        return;
    }
    if (file_info.st_size > 10000000) {
        printf("Erro: O ficheiro nao pode exceder 10 MB.\n");
        return;
    }

    char message[BUFFER_SIZE];
    snprintf(message, sizeof(message), "PUB %s %s %s %lld %s\n",
             state->current_uid, state->current_pass, filename,
             (long long)file_info.st_size, label);
    send_udp_command(message, state);
}

static void handle_remove(const char *filename, ClientState *state) {
    if (!state->is_logged_in) {
        printf("Erro: Nao tens sessao iniciada.\n");
        return;
    }
    if (!is_valid_filename(filename)) {
        printf("Erro: Nome de ficheiro invalido. Usa .txt ou .pdf (maximo 24 caracteres).\n");
        return;
    }

    char message[BUFFER_SIZE];
    snprintf(message, sizeof(message), "REM %s %s %s\n",
             state->current_uid, state->current_pass, filename);
    send_udp_command(message, state);
}

static void handle_list(ClientState *state) {
    // O list nao exige login e apenas pede os nomes conhecidos pelo DS.
    (void)state;
    send_udp_command("LST\n", state);
}

// Inicialização
void client_state_init(ClientState *state) {
    // Inicializa o estado e aplica os valores por defeito do enunciado.
    memset(state, 0, sizeof(*state)); // preencher com 0s todos os bytes da estrutura
    snprintf(state->ds_ip, sizeof(state->ds_ip), "%s", DEFAULT_DS_IP);
    snprintf(state->ds_port, sizeof(state->ds_port), "%s", DEFAULT_DS_PORT);
}

// Argumentos do terminal
bool parse_arguments(int argc, char *argv[], ClientState *state) {
    // O peer port e obrigatorio; IP e porta do DS podem usar os defaults.
    int option;
    bool has_peer_port = false;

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
            case 'n':
                snprintf(state->ds_ip, sizeof(state->ds_ip), "%s", optarg);
                break;
            case 'p':
                snprintf(state->ds_port, sizeof(state->ds_port), "%s", optarg);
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

void process_command(const char *input, ClientState *state) {
    char command[16] = {0};
    char arg1[32] = {0};
    char arg2[32] = {0};
    int parsed = sscanf(input, "%15s %31s %31s", command, arg1, arg2);

    // Antes o main tratava os comandos diretamente; agora esta funcao
    // separa o texto e encaminha cada comando para o respetivo handler.
    if (parsed <= 0) {
        return;
    }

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
        handle_logout(state);
    } else if (strcmp(command, "unregister") == 0) {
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
    } else if (strcmp(command, "where") == 0) {
        if (parsed != 3) {
            puts("Erro: Comando where requer filename e UID.");
            return;
        }
        handle_where(arg1, arg2, state);
    } else if (strcmp(command, "get") == 0) {
        if (parsed != 2) {
            puts("Erro: Comando get requer filename.");
            return;
        }
        handle_get(arg1, state);
    } else if (strcmp(command, "exit") == 0) {
        if (state->is_logged_in) {
            printf("Erro: Ainda tens sessao iniciada. Da logout primeiro.\n");
        } else {
            printf("A sair...\n");
            exit(EXIT_SUCCESS);
        }
    } else {
        printf("Comando desconhecido.\n");
    }
}
