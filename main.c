#include "client.h"
#include "peer.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(int argc, char *argv[]) {
    ClientState state;
    char input[BUFFER_SIZE];

    client_state_init(&state);

    if (!parse_arguments(argc, argv, &state)) {
        return EXIT_FAILURE;
    }

    // Lanca o servidor TCP numa thread para poder atender peers enquanto lemos comandos.
    if (!start_peer_server(state.peer_port)) {
        return EXIT_FAILURE;
    }

    printf("Iniciado. DS_IP: %s, DS_PORT: %s, Peer_Port: %s\n",
           state.ds_ip, state.ds_port, state.peer_port);

    while (true) {
        printf("> ");
        if (fgets(input, sizeof(input), stdin) == NULL) {
            break;
        }

        // Se a linha nao couber no buffer, deita fora o resto ate ao Enter.
        // Assim a proxima leitura ja comeca no comando seguinte.
        if (strchr(input, '\n') == NULL && !feof(stdin)) {
            int character;
            do {
                character = getchar();
            } while (character != '\n' && character != EOF);
            puts("Erro: Linha demasiado longa.");
            continue;
        }
        process_command(input, &state);
    }

    clear_versions(&state);
    return EXIT_SUCCESS;
}
