#include <sys/stat.h>
#include "image.h"
#include "minimap.h"
#include "timing.h"

/* ------------------------------------------------------------------ */
/* Opt-in timing hooks (PREVUE_TIMING=1). Not registered otherwise.     */
/* ------------------------------------------------------------------ */

static void
_timing_render_post_cb(void *data, Evas *e, void *event_info EINA_UNUSED)
{
    timing_mark("first frame rendered with image");
    evas_event_callback_del_full(e, EVAS_CALLBACK_RENDER_POST,
                                 _timing_render_post_cb, data);
}

static void
_timing_load_ready_cb(void *data EINA_UNUSED, Evas_Object *obj,
                      void *event_info EINA_UNUSED)
{
    timing_mark("image decoded (load,ready)");
    evas_event_callback_add(evas_object_evas_get(obj),
                            EVAS_CALLBACK_RENDER_POST,
                            _timing_render_post_cb, NULL);
}

/* ------------------------------------------------------------------ */
/* Internal helpers                                                     */
/* ------------------------------------------------------------------ */

static double
_clamp(double v, double lo, double hi)
{
    if (v < lo) return lo;
    if (v > hi) return hi;
    return v;
}

/* Clamp pan so the image never leaves a gap at the window edge.
 * At zoom == fit_zoom the image fills the window exactly → pan must be 0.
 * As zoom increases beyond fit_zoom, the image is larger than the window
 * and pan can range up to ±(1 - fit_zoom/zoom) / 2 in each axis. */
static void
_clamp_pan(ImageState *img)
{
    double ratio = img->fit_zoom / img->zoom;   /* <1 when zoomed in */
    double half  = (1.0 - ratio) * 0.5;        /* max pan magnitude */

    if (half < 0.0) half = 0.0;

    img->pan_x = _clamp(img->pan_x, -half, half);
    img->pan_y = _clamp(img->pan_y, -half, half);
}

/* ------------------------------------------------------------------ */
/* Mouse callbacks (internal, registered by image_load)                */
/* ------------------------------------------------------------------ */

static void
_mouse_wheel_cb(void *data, Evas *e EINA_UNUSED,
                Evas_Object *obj EINA_UNUSED, void *event_info)
{
    PrevueApp *app = data;
    Evas_Event_Mouse_Wheel *ev = event_info;

    /* ev->z: +1 = scroll down (zoom out), -1 = scroll up (zoom in) */
    double delta = -ev->z * ZOOM_STEP;
    image_zoom_by(app, delta, ev->canvas.x, ev->canvas.y);
}

static void
_mouse_down_cb(void *data, Evas *e EINA_UNUSED,
               Evas_Object *obj EINA_UNUSED, void *event_info)
{
    PrevueApp *app = data;
    ImageState *img = app->img;
    Evas_Event_Mouse_Down *ev = event_info;

    if (ev->button != 1) return;

    img->dragging    = true;
    img->drag_ox     = ev->canvas.x;
    img->drag_oy     = ev->canvas.y;
    img->drag_pan_x  = img->pan_x;
    img->drag_pan_y  = img->pan_y;
}

static void
_mouse_move_cb(void *data, Evas *e EINA_UNUSED,
               Evas_Object *obj EINA_UNUSED, void *event_info)
{
    PrevueApp *app = data;
    ImageState *img = app->img;
    Evas_Event_Mouse_Move *ev = event_info;

    if (!img->dragging) return;

    int win_w, win_h;
    evas_object_geometry_get(app->win, NULL, NULL, &win_w, &win_h);

    double scaled_w = img->orig_w * img->zoom;
    double scaled_h = img->orig_h * img->zoom;

    int dx = ev->cur.canvas.x - img->drag_ox;
    int dy = ev->cur.canvas.y - img->drag_oy;

    img->pan_x = img->drag_pan_x + (double)dx / scaled_w;
    img->pan_y = img->drag_pan_y + (double)dy / scaled_h;

    _clamp_pan(img);
    image_recalc(app);
}

static void
_mouse_up_cb(void *data, Evas *e EINA_UNUSED,
             Evas_Object *obj EINA_UNUSED, void *event_info)
{
    PrevueApp *app = data;
    Evas_Event_Mouse_Up *ev = event_info;

    if (ev->button != 1) return;
    app->img->dragging = false;
}

/* ------------------------------------------------------------------ */
/* Public API                                                           */
/* ------------------------------------------------------------------ */

bool
image_path_is_file(const char *path)
{
    struct stat st;
    return (stat(path, &st) == 0) && S_ISREG(st.st_mode);
}

bool
image_is_edje(const char *path)
{
    /* same test Elementary uses to switch elm_image into edje mode */
    return path && eina_str_has_extension(path, ".edj");
}

char *
image_edje_group_pick(const char *path)
{
    Eina_List *groups = edje_file_collection_list(path);
    if (!groups) return NULL;

    char *group = strdup(eina_list_data_get(groups));
    edje_file_collection_list_free(groups);
    return group;
}

/* Native size of an edje group: its declared min size, else the size its
 * contents need, else a fixed fallback (groups may be fully scalable). */
static void
_edje_size_get(Evas_Object *img_obj, int *w, int *h)
{
    *w = *h = 0;
    elm_image_object_size_get(img_obj, w, h);
    if (*w > 0 && *h > 0) return;

    Evas_Object *edje = elm_image_object_get(img_obj);
    if (edje) edje_object_size_min_calc(edje, w, h);
    if (*w > 0 && *h > 0) return;

    *w = EDJE_DEFAULT_W;
    *h = EDJE_DEFAULT_H;
}

/* Everything that can fail. Builds a hidden elm_image and its ImageState
 * without touching app->image, app->img or the window. */
static bool
_image_build(PrevueApp *app, const char *abs_path,
             Evas_Object **obj_out, ImageState **state_out)
{
    char *group = NULL;

    if (image_is_edje(abs_path))
    {
        group = image_edje_group_pick(abs_path);
        if (!group)
        {
            fprintf(stderr, "image_load: no groups in edje file: %s\n", abs_path);
            return false;
        }
    }

    Evas_Object *img_obj = elm_image_add(app->win);
    if (!img_obj) { free(group); return false; }

    if (timing_enabled() && !group)
        evas_object_smart_callback_add(img_obj, "load,ready",
                                       _timing_load_ready_cb, NULL);

    timing_mark("image_load: elm_image_file_set start");
    if (!elm_image_file_set(img_obj, abs_path, group))
    {
        evas_object_del(img_obj);
        fprintf(stderr, "image_load: elm_image_file_set failed: %s\n", abs_path);
        free(group);
        return false;
    }

    timing_mark("image_load: elm_image_file_set done (header read)");
    /* edje files load synchronously: there is no "load,ready" to wait for */
    if (group && timing_enabled()) _timing_load_ready_cb(NULL, img_obj, NULL);

    elm_image_no_scale_set(img_obj, EINA_TRUE);
    elm_image_resizable_set(img_obj, EINA_TRUE, EINA_TRUE);

    int w = 0, h = 0;
    if (group)
        _edje_size_get(img_obj, &w, &h);
    else
    {
        elm_image_object_size_get(img_obj, &w, &h);
        if (w <= 0 || h <= 0)
        {
            Evas_Object *internal = elm_image_object_get(img_obj);
            if (internal)
                evas_object_image_size_get(internal, &w, &h);
        }
    }
    if (w <= 0 || h <= 0)
    {
        fprintf(stderr, "image_load: could not determine image size: %s\n", abs_path);
        free(group);
        evas_object_del(img_obj);
        return false;
    }

    ImageState *s = calloc(1, sizeof(ImageState));
    s->path   = strdup(abs_path);
    s->group  = group;
    s->zoom   = 1.0;
    s->pan_x  = 0.0;
    s->pan_y  = 0.0;
    s->orig_w = w;
    s->orig_h = h;

    *obj_out   = img_obj;
    *state_out = s;
    return true;
}

/* Cannot fail: wire the built object into the window and make it current. */
static void
_image_commit(PrevueApp *app, Evas_Object *img_obj, ImageState *s)
{
    /* The wheel callback lives on the window, which outlives each image:
     * drop any previous registration so image_replace() doesn't stack
     * them (N stacked callbacks = N zoom steps per wheel notch). */
    evas_object_event_callback_del_full(app->win, EVAS_CALLBACK_MOUSE_WHEEL,
                                        _mouse_wheel_cb, app);
    evas_object_event_callback_add(app->win, EVAS_CALLBACK_MOUSE_WHEEL,
                               _mouse_wheel_cb, app);
    evas_object_event_callback_add(img_obj, EVAS_CALLBACK_MOUSE_DOWN,
                                   _mouse_down_cb, app);
    evas_object_event_callback_add(img_obj, EVAS_CALLBACK_MOUSE_MOVE,
                                   _mouse_move_cb, app);
    evas_object_event_callback_add(img_obj, EVAS_CALLBACK_MOUSE_UP,
                                   _mouse_up_cb, app);

    evas_object_show(img_obj);

    app->image = img_obj;
    app->img   = s;

    const char *base = strrchr(s->path, '/');
    char title[PATH_MAX * 2 + 32];
    if (s->group)
        snprintf(title, sizeof(title), "(%dx%d) %s [%s]", s->orig_w, s->orig_h,
                 base ? base + 1 : s->path, s->group);
    else
        snprintf(title, sizeof(title), "(%dx%d) %s", s->orig_w, s->orig_h,
                 base ? base + 1 : s->path);
    elm_win_title_set(app->win, title);
}

bool
image_load(PrevueApp *app, const char *abs_path)
{
    Evas_Object *obj;
    ImageState  *s;

    if (!_image_build(app, abs_path, &obj, &s)) return false;
    _image_commit(app, obj, s);
    return true;
}

void
image_window_fit(PrevueApp *app)
{
    double scale = elm_config_scale_get();
    if (scale < 1.0 || scale > 2.0) scale = 1.0;

    int max_w = (int)(PREVIEW_MAX_W * scale);
    int max_h = (int)(PREVIEW_MAX_H * scale);

    /* baseline: native size times E's scale factor */
    double fit_scale = scale;
    double scaled_w  = app->img->orig_w * fit_scale;
    double scaled_h  = app->img->orig_h * fit_scale;

    /* scale further down only if it overflows the ceiling */
    if (scaled_w > max_w || scaled_h > max_h)
    {
        double down_w = (double)max_w / app->img->orig_w;
        double down_h = (double)max_h / app->img->orig_h;
        fit_scale = (down_w < down_h) ? down_w : down_h;
    }

    int new_w = MAX((int)(app->img->orig_w * fit_scale), MIN_WIN_W);
    int new_h = MAX((int)(app->img->orig_h * fit_scale), MIN_WIN_H);
    evas_object_resize(app->win, new_w, new_h);
}

void
image_recalc(PrevueApp *app)
{
    if (!app->img || !app->image) return;

    ImageState *s = app->img;

    int win_w, win_h;
    evas_object_geometry_get(app->win, NULL, NULL, &win_w, &win_h);
    if (win_w <= 0 || win_h <= 0) return;

    double fit_w = (double)win_w / s->orig_w;
    double fit_h = (double)win_h / s->orig_h;
    s->fit_zoom = (fit_w < fit_h) ? fit_w : fit_h;
    /* no longer clamped to 1.0 — image_window_fit() can legitimately
     * size the window larger than the image (E scale > 1.0), and
     * fit_zoom must be able to represent that, or zoom snaps to 1.0
     * instead of following the window. */

    if (!s->fit_applied)
    {
        s->zoom = (s->fit_zoom > 1.0) ? 1.0 : s->fit_zoom;
        s->fit_applied = true;
    }

    s->zoom = _clamp(s->zoom, ZOOM_MIN, ZOOM_MAX);

    _clamp_pan(s);

    int img_w = (int)round(s->orig_w * s->zoom);
    int img_h = (int)round(s->orig_h * s->zoom);

    int img_x = (win_w - img_w) / 2 + (int)round(s->pan_x * img_w);
    int img_y = (win_h - img_h) / 2 + (int)round(s->pan_y * img_h);

    evas_object_move(app->image, img_x, img_y);
    evas_object_resize(app->image, img_w, img_h);

    /* Pixel mode: disable smooth scaling only when zoomed in beyond fit.
     * fit_zoom can legitimately exceed 1.0 (E scale factor > 1.0), so
     * comparing against a hardcoded 1.0 here would wrongly trigger
     * nearest-neighbour on a freshly-opened image at high E-scale. */
    Evas_Object *internal = elm_image_object_get(app->image);
    if (internal && !s->group)   /* edje objects have no smooth scaling */
    {
        Eina_Bool smooth = (s->zoom <= s->fit_zoom + 0.001) ? EINA_TRUE : EINA_FALSE;
        evas_object_image_smooth_scale_set(internal, smooth);
    }

    if (s->zoom > s->fit_zoom + 0.001)
        minimap_update(app);
    else
        minimap_hide(app);
}

void
image_zoom_by(PrevueApp *app, double delta, int cx, int cy)
{
    if (!app->img) return;

    ImageState *s = app->img;

    int win_w, win_h;
    evas_object_geometry_get(app->win, NULL, NULL, &win_w, &win_h);

    double old_zoom = s->zoom;
    double new_zoom = _clamp(old_zoom + delta, ZOOM_MIN, ZOOM_MAX);
    if (new_zoom == old_zoom) return;

    double cur_nx = (cx - win_w * 0.5) / (s->orig_w * old_zoom) + s->pan_x;
    double cur_ny = (cy - win_h * 0.5) / (s->orig_h * old_zoom) + s->pan_y;

    s->zoom  = new_zoom;
    s->pan_x = cur_nx - (cx - win_w * 0.5) / (s->orig_w * new_zoom);
    s->pan_y = cur_ny - (cy - win_h * 0.5) / (s->orig_h * new_zoom);

    _clamp_pan(s);
    image_recalc(app);
}

void
image_free(ImageState *img)
{
    if (!img) return;
    free(img->path);
    free(img->group);
    free(img);
}

bool
image_scale_update(PrevueApp *app, double scale)
{
    /* Elementary re-broadcasts CONFIG_ALL_CHANGED without any real change
     * (e.g. a few seconds after startup); only an actual scale change may
     * re-fit, or the user's zoom gets thrown away. */
    if (scale == app->scale) return false;
    app->scale = scale;

    edje_scale_set(scale);
    if (app->img)
    {
        app->img->fit_applied = false;   /* force re-snap to new fit_zoom */
        image_window_fit(app);
        image_recalc(app);
    }
    return true;
}

bool
image_replace(PrevueApp *app, const char *abs_path)
{
    if (!image_path_is_file(abs_path)) return false;

    /* Build the new image first: if it fails, the old one stays untouched. */
    Evas_Object *obj;
    ImageState  *s;
    if (!_image_build(app, abs_path, &obj, &s)) return false;

    if (app->image)
    {
        evas_object_del(app->image);
        app->image = NULL;
    }
    image_free(app->img);
    app->img = NULL;

    minimap_free(app);   /* important: destroy old minimap before showing new image */

    _image_commit(app, obj, s);

    app->img->zoom  = 1.0;
    app->img->pan_x = 0.0;
    app->img->pan_y = 0.0;

    image_window_fit(app);
    image_recalc(app);
    return true;
}
