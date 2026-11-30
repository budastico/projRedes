#ifndef UDP_H
#define UDP_H

#include <netinet/in.h>
#include <stddef.h>
#include <sys/types.h>

ssize_t udp_request(const struct sockaddr_in *address, const char *message,
                    char *response, size_t capacity);
ssize_t udp_request_from_server(const struct sockaddr_in *address, const char *message,
                               char *response, size_t capacity);

#endif
