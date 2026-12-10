/* SPDX-License-Identifier: GPL-3.0-only */
/* One Launchpad, two units (the User 2026-12-04: the FM-1 hosts a Launchpad X and a Digitone II, and the Launchpad drives EITHER, each unit a struct jlapp of its own, JLAPP_UNIT_RT):
 * the switch in front of jlapp_on_lpx_acts. Session HELD + scene 1 is unit 0 (the FM-1), + scene 2 unit 1 (the Digitone); the scene press is eaten (and its release), scenes 3-8 pass
 * through. While Session is held scene 1 is lit 49 and scene 2 36 over the unit's frame, scenes 3-8 dark. A switch: the old unit's Session press opens nothing at its release (jlapp_session_cancel:
 * no page, no colour chart; a chart already open closes), its held notes, Mute, Delete, the Record ring and the mixer's slides end through ITS output (the acts come back marked
 * as its), the new unit says its name and is painted whole (jlsw_take_repaint: the platform forgets what the Launchpad shows). Each unit keeps its own state. A pad down at the
 * switch sends its release to the new unit (which has nothing to end); a top or scene button held through it ends on the unit that had its press. Only with both units attached:
 * with one, every event and every frame is that unit's own (no overlay, no gesture). The unit in use leaving: back to the other one, which says so. Pure, host-tested
 * (tests/test_lpswitch.c). */
#ifndef JANK_LPSWITCH_H
#define JANK_LPSWITCH_H
#include <stddef.h>
#include <stdint.h>
#include "jank_lpapp.h"

#define JLSW_UNITS 2u
#define JLSW_COLOR_UNIT0 49u           /* scene 1 while Session is held: the FM-1 (PURPLE_HALF) */
#define JLSW_COLOR_UNIT1 36u           /* scene 2: the Digitone (LIGHT_BLUE_HALF's neighbour, 36) */
#define JLSW_ACTS_MAX (JLAPP_PADS + JLN_TRACKS + 2u + 2u * JLST_KEYS)   /* the room jlsw_on_lpx needs: a switch ends everything the old unit holds */

struct jlsw {
    struct jlapp *unit[JLSW_UNITS];
    const char *name[JLSW_UNITS];      /* what a unit says when it becomes the one in use */
    uint8_t attached[JLSW_UNITS];      /* unit 0 from the start, unit 1 when jlsw_set_attached says */
    uint8_t active;
    uint8_t sess_held;                 /* the Session button is down */
    uint8_t repaint;                   /* the unit in use changed: the whole frame again */
    uint8_t top_down, top_owner;       /* bit i: top button i is down; its press went to unit 1 */
    uint8_t side_down, side_owner;     /* the same for the scene buttons */
    uint8_t side_eaten;                /* bit i: scene i's press was the gesture: its release is eaten too */
};

/* unit 0 (attached from the start, the one in use) and unit 1 (not attached yet), with the names they say */
void jlsw_init(struct jlsw *s, struct jlapp *u0, const char *name0, struct jlapp *u1, const char *name1);
/* a unit came or went; the unit in use going: the other one takes over, and the ends of what the one that went held come back as acts of *unit (at most max) */
size_t jlsw_set_attached(struct jlsw *s, unsigned unit, int present, struct jlapp_act *out, size_t max, uint8_t *unit_out);
/* a Launchpad event: acts, at most max (JLSW_ACTS_MAX: a switch ends what the old unit holds), all of them for unit *unit_out */
size_t jlsw_on_lpx(struct jlsw *s, const struct jlx_ev *ev, struct jlapp_act *out, size_t max, uint8_t *unit_out);
/* the unit in use (the one to tick, pump and draw) */
struct jlapp *jlsw_active(const struct jlsw *s);
/* 1 once after a switch: forget what the Launchpad shows (jlx_forget) and send the whole frame */
int jlsw_take_repaint(struct jlsw *s);
/* what the Launchpad shows: the unit in use's frame, and the two scenes while Session is held */
void jlsw_frame(const struct jlsw *s, struct jlx_frame *f);
#endif
