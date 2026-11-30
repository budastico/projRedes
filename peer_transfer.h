#ifndef PEER_TRANSFER_H
#define PEER_TRANSFER_H

#include "peer.h"

bool valid_filename(const char *name);
bool parse_file_size(const char *field, size_t *size);
bool download_file(const struct sockaddr_in *address, const char *name);

#endif
