#ifndef IPC_H
#define IPC_H

#include "prevue.h"

/* IPC major command codes */
#define IPC_CMD_OPEN  1   /* payload: absolute file path (no NUL) */
#define IPC_CMD_ACK 2

/* Seconds to wait for a running instance to acknowledge an OPEN */
#define IPC_ACK_TIMEOUT 2.0

/**
 * Try to connect to a running Prevue instance and send it abs_path.
 * Returns true if the message was delivered — caller should exit(0).
 * Returns false if no instance is running — caller should become the server.
 */
bool ipc_client_send(const char *abs_path);

/**
 * Same as ipc_client_send(), with an explicit service name/port and ACK
 * timeout (seconds). Returns as soon as the connection fails or closes,
 * so a missing or stale socket does not cost the full timeout.
 * Exposed for tests.
 */
bool ipc_client_send_to(const char *name, int port, const char *abs_path,
                        double timeout);

/**
 * Remove the LOCAL_SYSTEM socket file for name/port if it exists but
 * nothing is listening on it (left behind by a crashed instance).
 * Returns true if a stale file was removed. Exposed for tests.
 */
bool ipc_stale_socket_remove(const char *name, int port);

/**
 * Start the IPC server for this instance.
 * Incoming OPEN commands call image_replace() on app.
 */
void ipc_server_init(PrevueApp *app);

/**
 * Shut down the IPC server. Called from _win_del_cb.
 */
void ipc_server_shutdown(PrevueApp *app);

#endif /* IPC_H */