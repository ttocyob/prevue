/* Window-level tests (need a display; exit 77 = skipped otherwise).
 * argv[1]: a PNG image, argv[2]: an .edj with group "prevue/minimap". */

#include "prevue.h"
#include <unistd.h>
#include <stdlib.h>
#include <Ecore_Input.h>
#include <Ecore_Evas.h>
#include "image.h"
#include "minimap.h"

static int failures = 0;

#define CHECK(cond, ...) do {                                   \
    if (!(cond)) {                                              \
        failures++;                                             \
        fprintf(stderr, "FAIL %s:%d: ", __FILE__, __LINE__);    \
        fprintf(stderr, __VA_ARGS__);                           \
        fputc('\n', stderr);                                    \
    }                                                           \
} while (0)

static PrevueApp *
_app_new(void)
{
    PrevueApp *app = calloc(1, sizeof(PrevueApp));
    app->win = elm_win_add(NULL, "prevue-test", ELM_WIN_BASIC);
    evas_object_resize(app->win, 640, 480);
    evas_object_show(app->win);
    return app;
}

/* let the window get mapped/configured and the canvas settle */
static void
_settle(PrevueApp *app)
{
    Evas *e = evas_object_evas_get(app->win);
    for (int i = 0; i < 20; i++)
    {
        ecore_main_loop_iterate();
        evas_smart_objects_calculate(e);
        evas_norender(e);
    }
}

static void
_app_free(PrevueApp *app)
{
    minimap_free(app);
    image_free(app->img);
    evas_object_del(app->win);
    free(app);
}

/* One wheel notch must zoom exactly one ZOOM_STEP, no matter how many
 * images were loaded into the window before (image_replace). */
static void
test_wheel_after_replace(const char *png)
{
    PrevueApp *app = _app_new();
    Evas *e = evas_object_evas_get(app->win);

    CHECK(image_load(app, png), "load %s", png);
    image_window_fit(app);
    image_recalc(app);
    CHECK(image_replace(app, png), "replace 1");
    CHECK(image_replace(app, png), "replace 2");
    _settle(app);

    int w, h;
    evas_object_geometry_get(app->win, NULL, NULL, &w, &h);
    double before = app->img->zoom;

    /* Post the wheel notch the way real input arrives: an ecore input
     * event for this window, delivered through ecore_input_evas. */
    Ecore_Window xwin = ecore_evas_window_get(ecore_evas_ecore_evas_get(e));
    Ecore_Event_Mouse_Wheel *ev = calloc(1, sizeof(*ev));
    ev->window = ev->event_window = ev->root_window = xwin;
    ev->timestamp = (unsigned int)(ecore_loop_time_get() * 1000);
    ev->z = -1;                                       /* one notch in */
    ev->x = w / 2;  ev->y = h / 2;
    ev->root.x = w / 2;  ev->root.y = h / 2;
    ecore_event_add(ECORE_EVENT_MOUSE_WHEEL, ev, NULL, NULL);
    _settle(app);

    double delta = app->img->zoom - before;
    CHECK(fabs(delta - ZOOM_STEP) < 1e-9,
          "after 2 replaces one wheel notch zoomed by %.3f, want %.3f",
          delta, ZOOM_STEP);

    _app_free(app);
}

static void
test_edje_load(const char *edj)
{
    PrevueApp *app = _app_new();

    CHECK(image_load(app, edj), "load %s", edj);
    if (app->img)
    {
        CHECK(app->img->group && !strcmp(app->img->group, "prevue/minimap"),
              "group: %s", app->img->group ? app->img->group : "(null)");
        CHECK(app->img->orig_w == 90 && app->img->orig_h == 70,
              "edje min size: got %dx%d, want 90x70",
              app->img->orig_w, app->img->orig_h);

        const char *title = elm_win_title_get(app->win);
        CHECK(title && strstr(title, "[prevue/minimap]"), "title: %s", title);

        image_window_fit(app);
        image_recalc(app);
        /* zoom far past fit: builds the minimap with an edje thumbnail */
        image_zoom_by(app, ZOOM_MAX, 0, 0);
        CHECK(app->minimap && app->minimap->thumb, "minimap not created");
    }

    _app_free(app);
}

/* A config broadcast that doesn't change the scale must keep the user's
 * zoom; a real scale change re-fits. */
static void
test_scale_update_keeps_zoom(const char *png)
{
    PrevueApp *app = _app_new();
    app->scale = 1.0;

    CHECK(image_load(app, png), "load %s", png);
    image_window_fit(app);
    image_recalc(app);
    double fit = app->img->zoom;

    image_zoom_by(app, 1.0, 0, 0);
    double zoomed = app->img->zoom;
    CHECK(zoomed > fit, "zoom_by did not zoom in");

    CHECK(!image_scale_update(app, 1.0), "unchanged scale reported a change");
    CHECK(app->img->zoom == zoomed,
          "unchanged scale reset zoom %.3f -> %.3f", zoomed, app->img->zoom);

    CHECK(image_scale_update(app, 1.5), "scale change not applied");
    CHECK(app->img->zoom != zoomed, "scale change did not re-fit");

    image_scale_update(app, 1.0);   /* restore global edje scale */
    _app_free(app);
}

/* image_replace() on a path that is not a regular file must fail without
 * touching the image that is already showing. */
static void
test_replace_rejects_directory(const char *png)
{
    PrevueApp *app = _app_new();

    CHECK(image_load(app, png), "load %s", png);
    image_window_fit(app);
    image_recalc(app);
    _settle(app);

    Evas_Object *image = app->image;
    ImageState  *img   = app->img;
    double zoom = img->zoom, pan_x = img->pan_x, pan_y = img->pan_y;
    CHECK(image && img, "no image after load");

    char dir[] = "/tmp/prevue-test-dir-XXXXXX";
    CHECK(mkdtemp(dir) != NULL, "mkdtemp");

    CHECK(!image_replace(app, dir), "image_replace(directory) returned true");
    CHECK(app->image == image, "app->image changed: %p -> %p",
          (void *)image, (void *)app->image);
    CHECK(app->img == img, "app->img changed: %p -> %p",
          (void *)img, (void *)app->img);
    if (app->img == img)
    {
        CHECK(img->path && !strcmp(img->path, png), "path changed");
        CHECK(img->zoom == zoom && img->pan_x == pan_x && img->pan_y == pan_y,
              "view state changed");
    }
    CHECK(app->image && evas_object_evas_get(app->image),
          "app->image no longer a live object");

    rmdir(dir);
    _app_free(app);
}

/* A regular file that cannot be loaded (text, or a bogus .edj) must leave
 * the current image, title and view in place; a later good file still loads. */
static void
_write_file(const char *path, const char *text)
{
    FILE *f = fopen(path, "w");
    CHECK(f != NULL, "fopen %s", path);
    if (f) { fputs(text, f); fclose(f); }
}

static void
_check_replace_fails_keeps_old(PrevueApp *app, const char *bad, const char *png)
{
    Evas_Object *image = app->image;
    ImageState  *img   = app->img;
    double zoom = img->zoom, pan_x = img->pan_x, pan_y = img->pan_y;
    char *title = strdup(elm_win_title_get(app->win));

    CHECK(!image_replace(app, bad), "image_replace(%s) returned true", bad);
    CHECK(app->image == image, "%s: app->image changed", bad);
    CHECK(app->img == img, "%s: app->img changed", bad);
    if (app->img == img)
    {
        CHECK(img->path && !strcmp(img->path, png), "%s: path changed", bad);
        CHECK(img->zoom == zoom && img->pan_x == pan_x && img->pan_y == pan_y,
              "%s: view state changed", bad);
    }
    CHECK(!strcmp(elm_win_title_get(app->win), title), "%s: title changed", bad);
    CHECK(app->image && evas_object_visible_get(app->image),
          "%s: old image no longer visible", bad);
    free(title);
}

static void
test_replace_keeps_old_on_load_failure(const char *png)
{
    PrevueApp *app = _app_new();

    CHECK(image_load(app, png), "load %s", png);
    image_window_fit(app);
    image_recalc(app);
    _settle(app);

    char dir[] = "/tmp/prevue-test-bad-XXXXXX";
    CHECK(mkdtemp(dir) != NULL, "mkdtemp");
    char txt[256], edj[256];
    snprintf(txt, sizeof(txt), "%s/notes.txt", dir);
    snprintf(edj, sizeof(edj), "%s/bogus.edj", dir);
    _write_file(txt, "just some notes\n");
    _write_file(edj, "not an edje file\n");

    _check_replace_fails_keeps_old(app, txt, png);
    _check_replace_fails_keeps_old(app, edj, png);

    CHECK(image_replace(app, png), "replace with good file after failures");
    CHECK(app->image && app->img, "no image after good replace");

    unlink(txt);
    unlink(edj);
    rmdir(dir);
    _app_free(app);
}

int
main(int argc, char **argv)
{
    if (argc < 3) { fprintf(stderr, "usage: %s img.png file.edj\n", argv[0]); return 2; }
    if (!getenv("DISPLAY") && !getenv("WAYLAND_DISPLAY"))
    {
        fprintf(stderr, "no display: skipping\n");
        return 77;
    }

    elm_init(argc, argv);

    test_wheel_after_replace(argv[1]);
    test_edje_load(argv[2]);
    test_scale_update_keeps_zoom(argv[1]);
    test_replace_rejects_directory(argv[1]);
    test_replace_keeps_old_on_load_failure(argv[1]);

    elm_shutdown();

    if (failures) fprintf(stderr, "%d check(s) failed\n", failures);
    return failures ? 1 : 0;
}
