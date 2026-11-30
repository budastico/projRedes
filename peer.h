#ifndef PEER_H
#define PEER_H

#include "client.h"

bool start_peer_server(const char *port);
void handle_versions(const char *filename, ClientState *state);
void handle_where(const char *filename, const char *uid, ClientState *state);
void handle_get(const char *filename, ClientState *state);

#endif
