CC = gcc
CFLAGS = -Wall -Wextra -O2

SOURCES = main.c client.c peer.c peer_transfer.c udp/udp.c tcp/tcp.c
HEADERS = client.h peer.h peer_transfer.h udp/udp.h tcp/tcp.h

all: user

user: $(SOURCES) $(HEADERS)
	$(CC) $(CFLAGS) -pthread $(SOURCES) -o user

clean:
	rm -f user
