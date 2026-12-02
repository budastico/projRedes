#ifndef UDP_H
#define UDP_H

#include <netinet/in.h>
#include <stdbool.h>
#include <stddef.h>

// Guarda a resposta como string, ja sem o '\n' final.
bool request_ds_udp(const struct sockaddr_in *address, const char *message,
                    char *response, size_t capacity);

#endif
