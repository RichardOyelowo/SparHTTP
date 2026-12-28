#ifndef SERVER_H
#define SERVER_H

/* Returns a listening socket bound to 127.0.0.1:port, or exits on failure. */
int create_server(int port);

/* Blocks until a client connects. Returns the client fd, or -1 if the
 * accept was interrupted (shutdown) or failed. */
int accept_client(int server_socket);

#endif
