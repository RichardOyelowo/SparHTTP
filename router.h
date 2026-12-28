#ifndef ROUTER_H
#define ROUTER_H

#include "http.h"

/* Fills in the response for a parsed request. scratch is storage for a body
 * that has to be built (a file, an echo) and must outlive the response. */
void route(const Request *request, Response *response, char *scratch, size_t scratch_size,
           const char *static_dir);

#endif
