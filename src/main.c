#include <sys/stat.h>
#include <Elementary.h>
#include <Ecore_File.h>
#include "prevue.h"
#include "prevue_version.h"
#include "image.h"
#include "ipc.h"
#include "minimap.h"
#include "timing.h"

static Eina_Bool
_path_is_file(const char *path)
{
    struct stat st;
    return (stat(path, &st) == 0) && S_ISREG(st.st_mode);
}

static void
_timing_first_render_cb(void *data, Evas *e, void *event_info EINA_UNUSED)
{
    timing_mark("first canvas frame rendered (any content)");
    evas_event_callback_del_full(e, EVAS_CALLBACK_RENDER_POST,
                                 _timing_first_render_cb, data);
}

static void
_win_del_cb(void *data, Evas_Object *obj EINA_UNUSED, void *event_info EINA_UNUSED)
{
    PrevueApp *app = data;

    ipc_server_shutdown(app);
    image_free(app->img);
    minimap_free(app);
    free(app);

    elm_exit();
}

static void
_key_down_cb(void *data, Evas *e EINA_UNUSED,
             Evas_Object *obj EINA_UNUSED, void *event_info)
{
    PrevueApp *app = data;
    Evas_Event_Key_Down *ev = event_info;

    if (!strcmp(ev->key, "Escape"))
        evas_object_smart_callback_call(app->win, "delete,request", NULL);
}

static void
_win_resize_cb(void *data, Evas *e EINA_UNUSED,
               Evas_Object *obj EINA_UNUSED, void *event_info EINA_UNUSED)
{
    PrevueApp *app = data;
    if (!app->img) return;
    image_recalc(app);
}

static Eina_Bool
_config_changed_cb(void *data, int type EINA_UNUSED, void *event EINA_UNUSED)
{
    PrevueApp *app = data;

    double scale = elm_config_scale_get();
    if (scale < 1.0 || scale > 2.0) scale = 1.0;
    image_scale_update(app, scale);

    return ECORE_CALLBACK_PASS_ON;
}

EAPI_MAIN int
elm_main(int argc, char **argv)
{
    char abs_path[PATH_MAX] = {0};

    timing_init();
    timing_mark("main entered");

    for (int i = 1; i < argc; i++)
    {
        if (!strcmp(argv[i], "--version") || !strcmp(argv[i], "-v"))
        {
            puts("prevue " PREVUE_VERSION);
            return 0;
        }
    }

    if (argc > 1 && !_path_is_file(argv[1]))
    {
         fprintf(stderr, "prevue: not a file: %s\n", argv[1]);
         return 1;
    }

    /* if path is given, resolve it and try to forward to a running instance */
    if (argc >= 2)
    {
        if (!realpath(argv[1], abs_path))
        {
            fprintf(stderr, "prevue: cannot resolve path: %s\n", argv[1]);
            return 1;
        }

        timing_mark("ipc probe start");
        if (ipc_client_send(abs_path))
        {
            timing_mark("ipc probe: forwarded to running instance");
            return 0;
        }
        timing_mark("ipc probe: no running instance");
    }

    /* no running instance - initiate it */
    elm_init(argc, argv);
    timing_mark("elm_init done");

double scale = elm_config_scale_get();
if (scale < 1.0 || scale > 2.0) scale = 1.0;
edje_scale_set(scale);

    elm_policy_set(ELM_POLICY_QUIT, ELM_POLICY_QUIT_LAST_WINDOW_CLOSED);

    PrevueApp *app = calloc(1, sizeof(PrevueApp));
    app->scale = scale;   /* what edje_scale_set() got above */

    /* Window */
    app->win = elm_win_add(NULL, "prevue", ELM_WIN_BASIC);
    elm_win_title_set(app->win, "Prevue");
    elm_win_autodel_set(app->win, EINA_TRUE);
    evas_object_size_hint_min_set(app->win, MIN_WIN_W, MIN_WIN_H);
    evas_object_smart_callback_add(app->win, "delete,request", _win_del_cb, app);
    if (timing_enabled())
        evas_event_callback_add(evas_object_evas_get(app->win),
                                EVAS_CALLBACK_RENDER_POST,
                                _timing_first_render_cb, NULL);
ecore_event_handler_add(ELM_EVENT_CONFIG_ALL_CHANGED, _config_changed_cb, app);

    /* set the canvas bg: there must be another way to override elm_bg than using a rect */
    Evas_Object *bg = evas_object_rectangle_add(evas_object_evas_get(app->win));
    evas_object_color_set(bg, 32, 32, 32, 255);
    evas_object_size_hint_weight_set(bg, EVAS_HINT_EXPAND, EVAS_HINT_EXPAND);
    elm_win_resize_object_add(app->win, bg);
    evas_object_show(bg);

    if (abs_path[0])
    {
        /* load the image and size the window to match */
        if (!image_load(app, abs_path))
        {
            fprintf(stderr, "prevue: failed to load: %s\n", abs_path);
            free(app);
            elm_shutdown();
            return 1;
        }

        image_window_fit(app);
        evas_object_show(app->win);
elm_win_center(app->win, EINA_TRUE, EINA_TRUE);
        image_recalc(app);
        timing_mark("window shown (image pending decode/render)");
    }
    else
    {
        /* no image - open at minimum size, IPC ready */
        evas_object_resize(app->win, MIN_WIN_W, MIN_WIN_H);
        evas_object_show(app->win);
elm_win_center(app->win, EINA_TRUE, EINA_TRUE);
    }

    /* escape key to close app */
    evas_object_event_callback_add(app->win, EVAS_CALLBACK_KEY_DOWN,
                               _key_down_cb, app);

    /* resize callback */
    evas_object_event_callback_add(app->win, EVAS_CALLBACK_RESIZE,
                                   _win_resize_cb, app);

    /* initiate the IPC server */
    ipc_server_init(app);
    timing_mark("ipc server up, entering main loop");

    elm_run();
    elm_shutdown();
    return 0;
}
ELM_MAIN()