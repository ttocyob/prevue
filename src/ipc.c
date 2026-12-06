#include "ipc.h"
#include "image.h"
#include <Ecore_Ipc.h>
#include <Ecore_Con.h>
#include <errno.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>
#include "timing.h"

typedef struct {
    Eina_Bool         *ack;
    Ecore_Timer      **timer;
    Ecore_Ipc_Server  *srv;   /* the connection we are waiting on        */
    Eina_Bool          gone;  /* dial failed / connection closed         */
} ClientWaitCtx;

static Ecore_Ipc_Server        *_server  = NULL;
static Ecore_Event_Handler     *_hdl_add = NULL;
static Ecore_Event_Handler     *_hdl_del = NULL;
static Ecore_Event_Handler     *_hdl_dat = NULL;

/* ------------------------------------------------------------------ */
/* Server-side callbacks                                                */
/* ------------------------------------------------------------------ */

static Eina_Bool
_client_add_cb(void *data EINA_UNUSED, int type EINA_UNUSED, void *event EINA_UNUSED)
{
    return ECORE_CALLBACK_PASS_ON;
}

static Eina_Bool
_client_del_cb(void *data EINA_UNUSED, int type EINA_UNUSED, void *event EINA_UNUSED)
{
    return ECORE_CALLBACK_PASS_ON;
}

static Eina_Bool
_client_data_cb(void *data, int type EINA_UNUSED, void *event)
{
    PrevueApp *app = data;
    Ecore_Ipc_Event_Client_Data *e = event;

    if (e->major != IPC_CMD_OPEN) return ECORE_CALLBACK_PASS_ON;
    if (!e->data || e->size <= 0)  return ECORE_CALLBACK_PASS_ON;

    /* Ensure NUL-terminated path */
    char *path = malloc(e->size + 1);
    if (!path) return ECORE_CALLBACK_PASS_ON;
    memcpy(path, e->data, e->size);
    path[e->size] = '\0';

    fprintf(stdout, "prevue: IPC received: %s\n", path);

    timing_mark("ipc: open request received");
    if (image_replace(app, path))
    {
        timing_mark("ipc: image_replace done (image pending decode/render)");

        /* Raise the window to the top — the sender is waiting for us to appear.
         * Skipped on failure: the window still shows the old image. */
        elm_win_raise(app->win);
    }
    else
        fprintf(stderr, "prevue: cannot open: %s\n", path);

    /* ACK — unblocks the client's main loop */
    ecore_ipc_client_send(e->client, IPC_CMD_ACK, 0, 0, 0, 0, NULL, 0);

    free(path);
    return ECORE_CALLBACK_PASS_ON;
}

/* ------------------------------------------------------------------ */
/* Client-side callbacks                                                */
/* ------------------------------------------------------------------ */

static Eina_Bool
_server_data_cb(void *data, int type EINA_UNUSED, void *event)
{
    ClientWaitCtx *ctx = data;
    Ecore_Ipc_Event_Server_Data *e = event;

    if (e->major == IPC_CMD_ACK)
    {
        *(ctx->ack) = EINA_TRUE;
        ecore_main_loop_quit();
    }
    return ECORE_CALLBACK_PASS_ON;
}

/* ecore_ipc_server_connect() dials asynchronously: for LOCAL_SYSTEM it
 * returns a handle even when no instance is listening, and reports the
 * failed dial later as SERVER_DEL. Without this handler the client would
 * sit out the full ACK timeout on every cold start. */
static Eina_Bool
_server_del_cb(void *data, int type EINA_UNUSED, void *event)
{
    ClientWaitCtx *ctx = data;
    Ecore_Ipc_Event_Server_Del *e = event;

    if (e->server != ctx->srv) return ECORE_CALLBACK_PASS_ON;

    ctx->gone = EINA_TRUE;
    ecore_main_loop_quit();
    return ECORE_CALLBACK_PASS_ON;
}

static Eina_Bool
_timeout_cb(void *data)
{
    Ecore_Timer **timer = data;
    *timer = NULL;   /* Ecore deletes this timer itself once we return
                       * ECORE_CALLBACK_CANCEL — null the caller's handle
                       * so ipc_client_send() doesn't try to delete it again. */
    ecore_main_loop_quit();
    return ECORE_CALLBACK_CANCEL;
}

/* ------------------------------------------------------------------ */
/* Public API                                                           */
/* ------------------------------------------------------------------ */

bool
ipc_client_send(const char *abs_path)
{
    return ipc_client_send_to(IPC_SERVER_NAME, IPC_PORT, abs_path,
                              IPC_ACK_TIMEOUT);
}

bool
ipc_client_send_to(const char *name, int port, const char *abs_path,
                   double timeout)
{
    Eina_Bool ack_received = EINA_FALSE;

    ecore_ipc_init();

    Ecore_Ipc_Server *srv =
        ecore_ipc_server_connect(ECORE_IPC_LOCAL_SYSTEM,
                                 (char *)name, port, NULL);
    if (!srv)
    {
        ecore_ipc_shutdown();
        return false;   /* no instance running */
    }

    Ecore_Timer *timer = NULL;
    ClientWaitCtx ctx = { .ack = &ack_received, .timer = &timer,
                          .srv = srv, .gone = EINA_FALSE };

    /* Register before the first iteration: a failed dial can be
     * reported (as SERVER_DEL) while flushing the connection below. */
    Ecore_Event_Handler *hdl_dat =
        ecore_event_handler_add(ECORE_IPC_EVENT_SERVER_DATA,
                                _server_data_cb, &ctx);
    Ecore_Event_Handler *hdl_del =
        ecore_event_handler_add(ECORE_IPC_EVENT_SERVER_DEL,
                                _server_del_cb, &ctx);

    /* Flush the connection before sending */
    ecore_main_loop_iterate();

    if (!ctx.gone)
    {
        int len = (int)strlen(abs_path);
        ecore_ipc_server_send(srv, IPC_CMD_OPEN, 0, 0, 0, 0, abs_path, len);

        /* Block until ACK, connection loss, or timeout */
        timer = ecore_timer_add(timeout, _timeout_cb, &timer);

        timing_mark("ipc probe: connect returned a server handle, waiting for ACK");
        ecore_main_loop_begin();
    }

    ecore_event_handler_del(hdl_dat);
    ecore_event_handler_del(hdl_del);
    if (timer) ecore_timer_del(timer);   /* NULL if _timeout_cb already
                                           * self-cancelled it via CANCEL */
    ecore_ipc_server_del(srv);
    ecore_ipc_shutdown();

    return (bool)ack_received;
}

bool
ipc_stale_socket_remove(const char *name, int port)
{
    bool removed = false;
    char *path = ecore_con_local_path_new(EINA_TRUE, name, port);
    if (!path) return false;

    struct stat st;
    struct sockaddr_un sa = { .sun_family = AF_UNIX };
    if (stat(path, &st) == 0 && S_ISSOCK(st.st_mode) &&
        strlen(path) < sizeof(sa.sun_path))
    {
        strcpy(sa.sun_path, path);
        int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
        if (fd >= 0)
        {
            /* Only a socket nobody is listening on refuses connections */
            if (connect(fd, (struct sockaddr *)&sa, sizeof(sa)) != 0 &&
                errno == ECONNREFUSED)
                removed = (unlink(path) == 0);
            close(fd);
        }
    }
    free(path);
    return removed;
}

void
ipc_server_init(PrevueApp *app)
{
    ecore_ipc_init();

    /* A crashed/killed instance leaves its socket file behind. EFL's unix
     * server is meant to replace such a file, but on Linux its bind loop
     * gives up after unlinking it, leaving this instance silently not
     * listening (so later launches can't forward to it). Clear it first. */
    ipc_stale_socket_remove(IPC_SERVER_NAME, IPC_PORT);

    _server = ecore_ipc_server_add(ECORE_IPC_LOCAL_SYSTEM,
                                   IPC_SERVER_NAME, IPC_PORT, app);
    if (!_server)
    {
        fprintf(stderr, "prevue: warning: could not start IPC server\n");
        ecore_ipc_shutdown();
        return;
    }

    _hdl_add = ecore_event_handler_add(ECORE_IPC_EVENT_CLIENT_ADD,
                                       _client_add_cb, app);
    _hdl_del = ecore_event_handler_add(ECORE_IPC_EVENT_CLIENT_DEL,
                                       _client_del_cb, app);
    _hdl_dat = ecore_event_handler_add(ECORE_IPC_EVENT_CLIENT_DATA,
                                       _client_data_cb, app);
}

void
ipc_server_shutdown(PrevueApp *app EINA_UNUSED)
{
    if (_hdl_add) { ecore_event_handler_del(_hdl_add); _hdl_add = NULL; }
    if (_hdl_del) { ecore_event_handler_del(_hdl_del); _hdl_del = NULL; }
    if (_hdl_dat) { ecore_event_handler_del(_hdl_dat); _hdl_dat = NULL; }

    if (_server)
    {
        ecore_ipc_server_del(_server);
        _server = NULL;
    }

    ecore_ipc_shutdown();
}