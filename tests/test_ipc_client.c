/* Tests for ipc_client_send_to(): the single-instance probe must return
 * promptly when no instance is listening (missing or stale socket), must
 * still deliver and wait for an ACK from a live instance, and must keep
 * the ACK timeout for a live instance that never answers.
 *
 * Each test uses a unique LOCAL_SYSTEM service name so it never talks to
 * a real running prevue. */

#include <Ecore.h>
#include <Ecore_Ipc.h>
#include <Ecore_Con.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

#include "ipc.h"

/* ipc.c's server side references image_replace(); the client path under
 * test never calls it. */
bool image_replace(PrevueApp *app EINA_UNUSED, const char *p EINA_UNUSED)
{
    return false;
}

#define PORT 4242
#define TEST_TIMEOUT 1.0   /* ACK timeout used by these tests (s)   */
#define FAST         0.5   /* "returned promptly" threshold (s)     */

static int failures = 0;

#define CHECK(cond, ...) do {                                   \
    if (!(cond)) {                                              \
        failures++;                                             \
        fprintf(stderr, "FAIL %s:%d: ", __FILE__, __LINE__);    \
        fprintf(stderr, __VA_ARGS__);                           \
        fputc('\n', stderr);                                    \
    }                                                           \
} while (0)

typedef enum { SRV_ACK, SRV_SILENT, SRV_DROP } SrvMode;

typedef struct {
    SrvMode mode;
    char    received[PATH_MAX];
} FakeServer;

static void
_service_name(char *buf, size_t sz, const char *tag)
{
    snprintf(buf, sz, "prevue-test-%d-%s", (int)getpid(), tag);
}

static Eina_Bool
_fake_data_cb(void *data, int type EINA_UNUSED, void *event)
{
    FakeServer *fs = data;
    Ecore_Ipc_Event_Client_Data *e = event;

    if (e->major != IPC_CMD_OPEN) return ECORE_CALLBACK_PASS_ON;

    int n = e->size < (int)sizeof(fs->received) - 1
          ? e->size : (int)sizeof(fs->received) - 1;
    memcpy(fs->received, e->data, n);
    fs->received[n] = '\0';

    if (fs->mode == SRV_ACK)
        ecore_ipc_client_send(e->client, IPC_CMD_ACK, 0, 0, 0, 0, NULL, 0);
    else if (fs->mode == SRV_DROP)
        ecore_ipc_client_del(e->client);

    return ECORE_CALLBACK_PASS_ON;
}

static double
_timed_send(const char *name, const char *path, bool *result)
{
    double t0 = ecore_time_get();
    *result = ipc_client_send_to(name, PORT, path, TEST_TIMEOUT);
    return ecore_time_get() - t0;
}

static void
test_no_socket(void)
{
    char name[64];
    bool ok;
    _service_name(name, sizeof(name), "none");

    double dt = _timed_send(name, "/tmp/x.png", &ok);
    CHECK(!ok, "no socket: expected false");
    CHECK(dt < FAST, "no socket: took %.3fs, expected < %.1fs", dt, FAST);
    printf("no socket:      %s in %.1f ms\n", ok ? "true" : "false", dt * 1000);
}

static void
test_stale_socket(void)
{
    char name[64];
    bool ok;
    _service_name(name, sizeof(name), "stale");

    /* Leave a socket file behind with nobody listening, as a crashed
     * instance would. */
    char *path = ecore_con_local_path_new(EINA_TRUE, name, PORT);
    struct sockaddr_un sa = { .sun_family = AF_UNIX };
    snprintf(sa.sun_path, sizeof(sa.sun_path), "%s", path);
    unlink(path);
    int fd = socket(AF_UNIX, SOCK_STREAM, 0);
    CHECK(fd >= 0 && bind(fd, (struct sockaddr *)&sa, sizeof(sa)) == 0,
          "stale socket: could not create %s", path);
    close(fd);

    double dt = _timed_send(name, "/tmp/x.png", &ok);
    CHECK(!ok, "stale socket: expected false");
    CHECK(dt < FAST, "stale socket: took %.3fs, expected < %.1fs", dt, FAST);
    printf("stale socket:   %s in %.1f ms\n", ok ? "true" : "false", dt * 1000);

    unlink(path);
    free(path);
}

static void
test_server(SrvMode mode, const char *tag)
{
    char name[64];
    bool ok;
    FakeServer fs = { .mode = mode };
    _service_name(name, sizeof(name), tag);

    char *sock = ecore_con_local_path_new(EINA_TRUE, name, PORT);
    unlink(sock);

    Ecore_Ipc_Server *srv =
        ecore_ipc_server_add(ECORE_IPC_LOCAL_SYSTEM, name, PORT, NULL);
    CHECK(srv != NULL, "%s: could not start fake server", tag);
    if (!srv) { free(sock); return; }

    Ecore_Event_Handler *h =
        ecore_event_handler_add(ECORE_IPC_EVENT_CLIENT_DATA, _fake_data_cb, &fs);

    const char *img = "/some/dir/with space/image.png";
    double dt = _timed_send(name, img, &ok);

    switch (mode)
    {
    case SRV_ACK:
        CHECK(ok, "ack: expected true");
        CHECK(!strcmp(fs.received, img), "ack: server got '%s'", fs.received);
        CHECK(dt < FAST, "ack: took %.3fs", dt);
        break;
    case SRV_SILENT:
        /* live instance that never answers: keep waiting for the timeout */
        CHECK(!ok, "silent: expected false");
        CHECK(!strcmp(fs.received, img), "silent: server got '%s'", fs.received);
        CHECK(dt >= TEST_TIMEOUT * 0.9, "silent: returned after %.3fs, before timeout", dt);
        break;
    case SRV_DROP:
        CHECK(!ok, "drop: expected false");
        CHECK(dt < FAST, "drop: took %.3fs", dt);
        break;
    }
    printf("%-15s %s in %.1f ms\n", tag, ok ? "true" : "false", dt * 1000);

    ecore_event_handler_del(h);
    ecore_ipc_server_del(srv);
    /* let the server object finish tearing down */
    ecore_main_loop_iterate();
    unlink(sock);
    free(sock);
}

static void
_make_stale(const char *path)
{
    struct sockaddr_un sa = { .sun_family = AF_UNIX };
    snprintf(sa.sun_path, sizeof(sa.sun_path), "%s", path);
    unlink(path);
    int fd = socket(AF_UNIX, SOCK_STREAM, 0);
    CHECK(fd >= 0 && bind(fd, (struct sockaddr *)&sa, sizeof(sa)) == 0,
          "could not create stale socket %s", path);
    close(fd);
}

/* ipc_stale_socket_remove(): removes a dead socket file so the server can
 * bind and receive forwards, and never touches a live one. */
static void
test_stale_socket_remove(void)
{
    char name[64];
    bool ok;
    _service_name(name, sizeof(name), "cleanup");
    char *path = ecore_con_local_path_new(EINA_TRUE, name, PORT);

    unlink(path);
    CHECK(!ipc_stale_socket_remove(name, PORT), "missing file: nothing to remove");

    _make_stale(path);
    CHECK(ipc_stale_socket_remove(name, PORT), "stale file: expected removal");
    CHECK(access(path, F_OK) != 0, "stale file still present");

    /* after cleanup a fresh server binds and receives forwards */
    FakeServer fs = { .mode = SRV_ACK };
    Ecore_Ipc_Server *srv =
        ecore_ipc_server_add(ECORE_IPC_LOCAL_SYSTEM, name, PORT, NULL);
    Ecore_Event_Handler *h =
        ecore_event_handler_add(ECORE_IPC_EVENT_CLIENT_DATA, _fake_data_cb, &fs);
    ecore_main_loop_iterate();

    /* live socket: must be left alone */
    CHECK(!ipc_stale_socket_remove(name, PORT), "live socket: must not remove");
    CHECK(access(path, F_OK) == 0, "live socket file was removed");

    _timed_send(name, "/tmp/after-cleanup.png", &ok);
    CHECK(ok, "forward after cleanup failed");

    ecore_event_handler_del(h);
    if (srv) ecore_ipc_server_del(srv);
    ecore_main_loop_iterate();
    unlink(path);
    free(path);
    printf("stale cleanup:  ok\n");
}

int
main(void)
{
    ecore_init();
    ecore_con_init();
    ecore_ipc_init();

    test_no_socket();
    test_stale_socket();
    test_server(SRV_ACK,    "ack server:");
    test_server(SRV_SILENT, "silent server:");
    test_server(SRV_DROP,   "drop server:");
    test_stale_socket_remove();

    ecore_ipc_shutdown();
    ecore_con_shutdown();
    ecore_shutdown();

    if (failures) fprintf(stderr, "%d check(s) failed\n", failures);
    return failures ? 1 : 0;
}
