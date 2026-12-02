#ifndef PEER_H
#define PEER_H

#include "client.h"

bool start_peer_server(const char *port);
void handle_versions(const char *filename, ClientState *state);
// Liberta as listas guardadas durante a sessao do programa.
void clear_versions(ClientState *state);
void handle_get(const char *filename, ClientState *state);

#endif
