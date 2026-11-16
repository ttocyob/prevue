/* timing.c must print nothing unless PREVUE_TIMING is set (and not "0"). */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "timing.h"

static int failures = 0;

/* Run timing_init()+timing_mark() with stderr redirected to a temp file
 * and return how many bytes were written. */
static long
_output_len(const char *env)
{
    if (env) setenv("PREVUE_TIMING", env, 1);
    else     unsetenv("PREVUE_TIMING");

    fflush(stderr);
    int saved = dup(STDERR_FILENO);
    FILE *tmp = tmpfile();
    dup2(fileno(tmp), STDERR_FILENO);

    timing_init();
    timing_mark("stage");
    fflush(stderr);

    dup2(saved, STDERR_FILENO);
    close(saved);
    fseek(tmp, 0, SEEK_END);
    long len = ftell(tmp);
    fclose(tmp);
    return len;
}

static void
_expect(const char *env, int want_output, int want_enabled)
{
    long len = _output_len(env);
    int enabled = timing_enabled();
    if ((len > 0) != want_output || enabled != want_enabled)
    {
        failures++;
        fprintf(stderr, "FAIL PREVUE_TIMING=%s: output=%ld enabled=%d\n",
                env ? env : "(unset)", len, enabled);
    }
}

int
main(void)
{
    /* before timing_init() nothing is enabled */
    if (timing_enabled()) { failures++; fprintf(stderr, "FAIL enabled before init\n"); }

    _expect(NULL, 0, 0);
    _expect("",   0, 0);
    _expect("0",  0, 0);
    _expect("1",  1, 1);
    _expect("yes", 1, 1);

    return failures ? 1 : 0;
}
