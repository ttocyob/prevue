#ifndef IMAGE_H
#define IMAGE_H

#include "prevue.h"

/**
 * Load an image file into app->image (elm_image).
 * Populates app->img (ImageState) with path and orig dimensions.
 * Does NOT resize or position — call image_window_fit() then image_recalc().
 *
 * @return true on success
 */
bool image_load(PrevueApp *app, const char *abs_path);

/**
 * True if Elementary will load path as an edje file (".edj" extension).
 */
bool image_is_edje(const char *path);

/**
 * Pick the group to preview from an .edj file: the first collection
 * listed in the file. Returns a malloc'd string, or NULL if the file has
 * no groups or cannot be read.
 */
char *image_edje_group_pick(const char *path);

/**
 * Resize the window to match the loaded image, respecting PREVIEW_MAX_W/H
 * and MIN_WIN_W/H. Images within the preview ceiling open at 1:1.
 * Larger images are scaled down proportionally to fit within the ceiling.
 * Called from elm_main() on first load and image_replace() on IPC load.
 */
void image_window_fit(PrevueApp *app);

/**
 * Recalculate fit_zoom from current window size, clamp zoom,
 * and reposition app->image on the canvas.
 * Safe to call from a resize callback.
 */
void image_recalc(PrevueApp *app);

/**
 * Apply a zoom delta (from mouse wheel) centred on canvas point (cx, cy).
 * Adjusts app->img->zoom and pan, then calls image_recalc.
 */
void image_zoom_by(PrevueApp *app, double delta, int cx, int cy);

/**
 * Free ImageState. The elm_image object is deleted separately
 * (by EFL on window close, or explicitly in image_replace).
 */
void image_free(ImageState *img);

/**
 * Apply a (clamped) UI scale from an Elementary config change. Re-fits the
 * window and resets zoom only if scale differs from app->scale; returns
 * whether it did.
 */
bool image_scale_update(PrevueApp *app, double scale);

/**
 * Check that a path names an existing regular file.
 * Follows symlinks. Returns false for directories, missing
 * paths, devices, sockets and broken links. Says nothing
 * about whether the file is a loadable image.
 */
bool image_path_is_file(const char *path);

/**
 * Replace the current image with a new file path.
 * Returns false and keeps the current image, minimap and title
 * if the path is not a regular file or image_load() cannot load
 * it. The new image is built first; only on success is the old
 * ImageState freed and the new one swapped in, the window fitted
 * and the view recalculated. Called by the IPC handler when a new
 * file arrives.
 */
bool image_replace(PrevueApp *app, const char *abs_path);

#endif /* IMAGE_H */