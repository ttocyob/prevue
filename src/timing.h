#ifndef PREVUE_TIMING_H
#define PREVUE_TIMING_H

/**
 * Opt-in stage timing diagnostics.
 *
 * Enabled only when the environment variable PREVUE_TIMING is set to a
 * non-empty value other than "0". When disabled every call is a cheap
 * early return and nothing is printed.
 *
 * Output goes to stderr, one line per mark:
 *   prevue-timing: <ms since timing_init> <stage>
 */

void timing_init(void);
int  timing_enabled(void);
void timing_mark(const char *stage);

#endif /* PREVUE_TIMING_H */
