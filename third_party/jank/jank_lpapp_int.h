/* SPDX-License-Identifier: GPL-3.0-only */
/* Inside the Launchpad app (jank_lpapp.h), shared by its files: jank_lpapp.c (Note mode, the buttons, the lights) and the unit's Session page: jank_lpsessapp.c (the
 * Digitone's patterns, jank_lpsess.h) or jank_lpclips.c (clips, jank_lpunit.h JLAPP_CLIPS). Not for the firmware. */
#ifndef JANK_LPAPP_INT_H
#define JANK_LPAPP_INT_H
#include "jank_lpapp.h"

/* a message (jank_lpapp.h: upper case, at most JLAPP_MSG_MAX - 1 characters, the newest replaces one not taken); the format knows %s and %u only */
void jlapp_say(struct jlapp *a, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
/* why a press cannot do anything (no live control ...), at most every 2 s */
void jlapp_say_why_not(struct jlapp *a);

/* The Session page, the unit's: the clips (jank_lpclips.c, JLAPP_CL(a)) or the Digitone's patterns (jank_lpsessapp.c, a->sess), each with `half` (0: the top 8 rows of its 16,
 * 1: the others; up / down, jank_lpapp.c: JLAPP_SESS_HALF). Its hooks: _init; _open (live 1: the page is shown (again): everything is read again; 0: live control went away,
 * what it showed may not be true any more); _pad (a press, or a release: 0 acts and nothing done for a pad it does not hold); _frame (its 64 pads, led[JLX_PAD0 ..]).
 * One unit: jlapp_page_* are its file's; run time (JLAPP_UNIT_RT): a 2-way dispatch on the unit (jank_lpapp.c) */
#define JLAPP_HALF_NAME_CLIPS(h) ((h) ? "SLOTS 9-16" : "SLOTS 1-8")
#define JLAPP_HALF_NAME_PATS(h) ((h) ? "BANKS E-H" : "BANKS A-D")
#define JLAPP_HALF_NAME(a, h) (JLU_CLIPS(a) ? JLAPP_HALF_NAME_CLIPS(h) : JLAPP_HALF_NAME_PATS(h))
#if JLAPP_HAS_CLIPS
void jlapp_clips_init(struct jlapp *a);
void jlapp_clips_open(struct jlapp *a, int live);
size_t jlapp_clips_pad(struct jlapp *a, const struct jlx_ev *ev, struct jlapp_act *out, size_t max);
void jlapp_clips_frame(const struct jlapp *a, struct jlx_frame *f);
#endif
#if JLAPP_HAS_DN2
void jlapp_pats_init(struct jlapp *a);
void jlapp_pats_open(struct jlapp *a, int live);
size_t jlapp_pats_pad(struct jlapp *a, const struct jlx_ev *ev, struct jlapp_act *out, size_t max);
void jlapp_pats_frame(const struct jlapp *a, struct jlx_frame *f);
#endif
#if JLAPP_UNIT_RT
#define JLAPP_CL(a) ((a)->clips)
#define JLAPP_SESS_HALF(a) (*(JLU_CLIPS(a) ? &(a)->clips.half : &(a)->sess.half))
void jlapp_page_init(struct jlapp *a);
void jlapp_page_open(struct jlapp *a, int live);
size_t jlapp_session_pad(struct jlapp *a, const struct jlx_ev *ev, struct jlapp_act *out, size_t max);
void jlapp_page_frame(const struct jlapp *a, struct jlx_frame *f);
#elif JLAPP_CLIPS
#define JLAPP_CL(a) ((a)->sess)
#define JLAPP_SESS_HALF(a) ((a)->sess.half)
#define jlapp_page_init jlapp_clips_init
#define jlapp_page_open jlapp_clips_open
#define jlapp_session_pad jlapp_clips_pad
#define jlapp_page_frame jlapp_clips_frame
#else
#define JLAPP_SESS_HALF(a) ((a)->sess.half)
#define jlapp_page_init jlapp_pats_init
#define jlapp_page_open jlapp_pats_open
#define jlapp_session_pad jlapp_pats_pad
#define jlapp_page_frame jlapp_pats_frame
#endif
#endif
