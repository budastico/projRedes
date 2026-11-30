#ifndef CLIENT_H
#define CLIENT_H

#include <stdbool.h>
#include <stddef.h>
#include <netinet/in.h>

#define DEFAULT_DS_IP "193.136.138.142"
#define DEFAULT_DS_PORT "59000"
#define BUFFER_SIZE 1024
#define MAX_FILE_SIZE 10000000

typedef struct {
    bool is_logged_in;
    struct sockaddr_in selected_peer;
    char selected_filename[25];
    char current_uid[7];
    char current_pass[9];
    char peer_port[6];
    char ds_ip[16];
    char ds_port[6];
} ClientState;

bool is_valid_uid(const char *uid);
bool is_valid_filename(const char *filename);
bool is_valid_port(const char *port);
bool configure_address(struct sockaddr_in *address, const ClientState *state);

void client_state_init(ClientState *state);
bool parse_arguments(int argc, char *argv[], ClientState *state);
void process_command(const char *input, ClientState *state);

#endif
