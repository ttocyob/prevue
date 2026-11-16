/* Display-free tests: .edj detection and group picking, minimap sizing.
 * argv[1]: path to a compiled .edj with a single group "prevue/minimap". */

#include <Edje.h>
#include <unistd.h>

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

static void
test_is_edje(void)
{
    CHECK(image_is_edje("/a/b/theme.edj"), "theme.edj");
    CHECK(image_is_edje("THEME.EDJ"), "upper-case extension");
    CHECK(!image_is_edje("/a/b/photo.jpg"), "photo.jpg");
    CHECK(!image_is_edje("/a/edj"), "no dot");
    CHECK(!image_is_edje("/a/b.edj.png"), "edj not last");
    CHECK(!image_is_edje(NULL), "NULL");
}

static void
test_group_pick(const char *edj)
{
    char *g = image_edje_group_pick(edj);
    CHECK(g && !strcmp(g, "prevue/minimap"), "group of %s: got %s", edj, g ? g : "(null)");
    free(g);

    CHECK(image_edje_group_pick("/nonexistent/x.edj") == NULL, "missing file");

    /* a file that is not an eet/edje file at all */
    char tmpl[] = "/tmp/prevue-test-XXXXXX";
    int fd = mkstemp(tmpl);
    CHECK(fd >= 0, "mkstemp");
    if (fd >= 0)
    {
        CHECK(write(fd, "not an edje file", 16) == 16, "write");
        close(fd);
        CHECK(image_edje_group_pick(tmpl) == NULL, "garbage file");
        unlink(tmpl);
    }
}

static void
_size(int ow, int oh, int bw, int bh, int ew, int eh)
{
    int w = -1, h = -1;
    minimap_thumb_size(ow, oh, bw, bh, &w, &h);
    CHECK(w == ew && h == eh, "fit %dx%d in %dx%d: got %dx%d, want %dx%d",
          ow, oh, bw, bh, w, h, ew, eh);
}

static void
test_thumb_size(void)
{
    _size(8000, 6000, 90, 70, 90, 68);   /* 4:3, width-bound          */
    _size(1920, 1080, 90, 70, 90, 51);   /* 16:9                       */
    _size(600, 1200, 90, 70, 35, 70);    /* portrait, height-bound     */
    _size(90, 70, 90, 70, 90, 70);       /* exact                      */
    _size(100000, 10, 90, 70, 90, 1);    /* extreme: never below 1px   */
    _size(10, 100000, 90, 70, 1, 70);
}

int
main(int argc, char **argv)
{
    if (argc < 2) { fprintf(stderr, "usage: %s minimap.edj\n", argv[0]); return 2; }

    edje_init();
    test_is_edje();
    test_group_pick(argv[1]);
    test_thumb_size();
    edje_shutdown();

    if (failures) fprintf(stderr, "%d check(s) failed\n", failures);
    return failures ? 1 : 0;
}
