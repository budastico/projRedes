#ifndef TCP_H
#define TCP_H

#include <stdbool.h>
#include <stddef.h>
#include <netinet/in.h>

int connect_tcp(const struct sockaddr_in *address);
int listen_tcp(unsigned short port);
int accept_tcp(int listener);
bool send_all(int fd, const void *data, size_t length);

#endif
