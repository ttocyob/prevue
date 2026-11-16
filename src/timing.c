#include "timing.h"

#include <stdio.h>
#include <stdlib.h>
#include <time.h>

static int    _enabled = -1;
static double _t0      = 0.0;

static double
_now(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec + ts.tv_nsec / 1e9;
}

void
timing_init(void)
{
    const char *v = getenv("PREVUE_TIMING");
    _enabled = (v && v[0] && !(v[0] == '0' && v[1] == '\0'));
    _t0 = _now();
}

int
timing_enabled(void)
{
    return _enabled > 0;
}

void
timing_mark(const char *stage)
{
    if (_enabled <= 0) return;
    fprintf(stderr, "prevue-timing: %9.2f ms %s\n", (_now() - _t0) * 1000.0, stage);
}
