/* SPDX-License-Identifier: GPL-3.0-only */
/* tests/editor_sync_test.c with FELUCCA_LAUNCHPAD=1: a Launchpad X on the USB host plays and edits the FM-1 (firmware/src/io/launchpad/:
 * jank's app, third_party/jank, with the FM-1 as its unit, lp_unit.c). The test is the Launchpad: it takes the packets the app sends
 * (lp_out) and gives it what a Launchpad X sends (lp_in): Programmer mode's answer, pad presses. Included after editor_v14.h (its
 * v14_blocks: the audio interrupt's events and render). */
static uint8_t lpt_sel_calls;
static void track_select(uint32_t i) { song.sel = (uint8_t)i; lpt_sel_calls++; }   /* (op_input.c's: what it does to the model) */
static char lpt_said[32];
static void ui_lpmsg(const char *m) { str_cpy(lpt_said, m, sizeof lpt_said); }   /* (the UI's full-screen Launchpad message: ui/optimist/op_state.c) */
static struct { uint8_t on, ring, trk, knob, kdone, motion, scn, lp; int8_t lane; uint32_t t1; } rh;   /* (the UI's REC hold state: ui/optimist/op_state.c) */
static void rh_ring_go(void) { rh.ring = 1; rh.t1 = fm1_ms; rh.trk = song.sel; rh.lane = -1; }
static uint32_t lpt_clears, lpt_clear_k, lpt_clear_lane_n, lpt_clear_lane;   /* what the panel's clears were asked: op_clear_track, op_clear_lane (op_screens.c) */
static void op_clear_track(uint32_t i) { lpt_clears++; lpt_clear_k = i; }
static void op_clear_lane(uint32_t l) { lpt_clear_lane_n++; lpt_clear_lane = l; }
#include "../firmware/src/io/launchpad/launchpad.c"

static uint32_t lpt_sysex, lpt_lights, lpt_other;  /* what the app sent since lpt_take's last reset */
static uint8_t lpt_first[12];                       /* the first SysEx's first bytes */
static void lpt_take(void)                         /* the Launchpad reads what the app sent */
{
    uint32_t p, k = 0;
    lpt_sysex = lpt_lights = lpt_other = 0;
    while (lp_out(&p)) {
        uint32_t cin = p & 15u;
        if (cin >= 4u && cin <= 7u) {
            if (lpt_sysex < 4u)
                for (uint32_t j = 1; j < 4u && k < sizeof lpt_first; j++)
                    lpt_first[k++] = (uint8_t)(p >> (8u * j));
            lpt_sysex++;
        } else if (cin == 9u || cin == 0xBu) {
            lpt_lights++;
        } else {
            lpt_other++;
        }
    }
}
static void lpt_steps(uint32_t ms)                 /* the main loop for ms: the app's step every 10 ms, the audio blocks between */
{
    for (uint32_t t = 0; t < ms; t += 10u) {
        fm1_ms += 10u;
        lp_step(fm1_ms);
        v14_blocks(2);
    }
}
static void lpt_pad(uint32_t row, uint32_t col, uint32_t vel)   /* a pad (row 0 the bottom) as the X sends it in Programmer mode */
{
    uint32_t note = 10u * (row + 1u) + col + 1u;
    lp_in(0x19u | (vel ? 0x90u : 0x80u) << 8 | note << 16 | vel << 24);   /* (cable 1, CIN 9 / 8) */
}

static void lpt_cc(uint32_t cc, uint32_t val)      /* a top button (CC 91..98: up down left right Session Note Custom Capture) or a scene button (CC 19 = scene 8, the bottom one) */
{
    lp_in(0x1Bu | 0xB0u << 8 | cc << 16 | val << 24);   /* (cable 1, CIN B) */
}


/* The loop selector on the FM-1 (the User 2026-11-29: "the loop selector in lower right quadrant is bugged. double tap on pad one should loop on the 1st 8 steps. pressing pad one and 2 should loop on
 * two rows"): the exact presses of a hand, with the delivery the FM-1 has: the Launchpad's events wait in the USB ring and lp_in handles them all at the next main-loop pass (opt_lp_poll), stamped with
 * fm1_ms of that pass. `pass` is the ms between two passes (16: a frame; 60 and 120: a long one: the SD, a redraw, the radio). */
struct lpt_ev { uint32_t at; uint8_t pad; uint8_t vel; };
static void lpt_play(const struct lpt_ev *e, uint32_t n, uint32_t pass)
{
    uint32_t t0 = fm1_ms, i = 0, end = e[n - 1u].at + pass;
    for (uint32_t t = 0; t <= end; t += pass) {
        while (i < n && e[i].at <= t) {          /* what came in during this pass is handled in its next pass */
            lpt_pad(3u - e[i].pad / 4u, 4u + e[i].pad % 4u, e[i].vel);
            i++;
        }
        fm1_ms = t0 + t;
        lp_step(fm1_ms);
        v14_blocks(1);
    }
}
static uint32_t lpt_loop_col(uint32_t i)
{
    struct jlx_frame f;
    jlapp_frame(&lp.app, &f);
    return f.led[JLX_PAD0 + (3u - i / 4u) * 8u + 4u + i % 4u].color;
}
static void lpt_loop_map(char m[9])                /* blocks 0..7: '.' dark, 'G' WHITE (the active section: the User 2026-11-29), '?' other */
{
    for (uint32_t i = 0; i < 8u; i++) {
        uint32_t c = lpt_loop_col(i);
        m[i] = c == 0u ? '.' : c == JLST_COLOR_SECTION ? 'G' : '?';
    }
    m[8] = 0;
}
static void lpt_loop_clip(uint32_t len)            /* T1 is the track shown, a clip of len steps, no loop, in the step mode */
{
    char m[9];
    trk[0].p[P_SLEN] = (int16_t)len;
    trk[0].lp_len = 0;
    trk[0].lp_start = 0;
    lp.app.n.track = 0;
    song.sel = 0;
    if (lp.app.mode != JLAPP_MODE_STEP) {
        lpt_cc(97, 127);
        lpt_cc(97, 0);
    }
    lpt_steps(1500);                                 /* (the pages are read, the view is page 0, the settle is over) */
    lpt_loop_map(m);
}
static void lpt_loop_expect(const char *what, uint32_t start, uint32_t len, const char *map)
{
    char m[9];
    char msg[160];
    lpt_steps(1200);                                 /* (the unit's read replaces what the gesture showed: the lights are the unit's) */
    lpt_loop_map(m);
    snprintf(msg, sizeof msg, "launchpad loop: %s: the track loops %u+%u (got %u+%u), the pads read %s (got %s)", what, (unsigned)start, (unsigned)len, (unsigned)trk[0].lp_start, (unsigned)trk[0].lp_len, map, m);
    check((len == 0u || trk[0].lp_start == start) && trk[0].lp_len == len && !strcmp(m, map), msg);   /* (no loop: lp_start is not looked at) */
}
static void lpt_loop_tests(void)
{
    static const uint32_t passes[] = {16u, 60u, 120u};
    static const uint32_t lens[] = {16u, 48u, 64u};
    uint32_t p, l, k;
    for (p = 0; p < 3u; p++)
        for (l = 0; l < 3u; l++) {
            uint32_t pass = passes[p], len = lens[l];
            const char *dt = len == 16u ? "GG......" : len == 48u ? "GGGGGG.." : "GGGGGGGG";   /* (no loop) */
            const char *d8 = len == 16u ? "G......." : len == 48u ? "G......." : "G.......";    /* steps 1-8 */
            char what[64];
            lpt_loop_clip(len);
            {   char m[9]; lpt_loop_map(m); check(!strcmp(m, dt), "launchpad loop: a clip with no loop: its blocks lit, the view bright, the rest of what can be made dim"); }
            /* double tap on pad 1, 300 ms press to press (a hand), the first press 80 ms long */
            {   struct lpt_ev e[] = {{0, 0, 100}, {80, 0, 0}, {300, 0, 100}, {380, 0, 0}};
                lpt_play(e, 4, pass);
                snprintf(what, sizeof what, "%u steps, pass %u: double tap pad 1", (unsigned)len, (unsigned)pass);
                lpt_loop_expect(what, 0, 8, d8);
            }
            /* pad 1 and pad 2 together, either order, either release first */
            for (k = 0; k < 4u; k++) {
                uint32_t a = k & 1u, b = 1u - a;
                lpt_loop_clip(len);
                {   struct lpt_ev e[] = {{0, (uint8_t)a, 100}, {40, (uint8_t)b, 100}, {200, (uint8_t)(k & 2u ? a : b), 0}, {230, (uint8_t)(k & 2u ? b : a), 0}};
                    lpt_play(e, 4, pass);
                    snprintf(what, sizeof what, "%u steps, pass %u: pads 1+2 (order %u)", (unsigned)len, (unsigned)pass, (unsigned)k);
                    lpt_loop_expect(what, 0, len == 16u ? 0u : 16u, len == 16u ? dt : len == 48u ? "GG......" : "GG......");
                }
            }
            /* pad 1 and pad 3: three rows */
            lpt_loop_clip(len);
            {   struct lpt_ev e[] = {{0, 0, 100}, {50, 2, 100}, {250, 2, 0}, {280, 0, 0}};
                lpt_play(e, 4, pass);
                snprintf(what, sizeof what, "%u steps, pass %u: pads 1+3", (unsigned)len, (unsigned)pass);
                if (len == 16u)                      /* pad 3 is past the clip: it becomes 24 steps (the whole of it: no loop) */
                    lpt_loop_expect(what, 0, 0, "GGG....."), check(trk[0].p[P_SLEN] == 24, "launchpad loop: pads 1+3 on a 16-step clip lengthen it to 24 steps");
                else
                    lpt_loop_expect(what, 0, 24, len == 48u ? "GGG....." : "GGG.....");
            }
            /* pad 2 alone, then a double tap on pad 2: steps 9-16 */
            lpt_loop_clip(len);
            {   struct lpt_ev e[] = {{0, 1, 100}, {70, 1, 0}, {1000, 1, 100}, {1080, 1, 0}, {1300, 1, 100}, {1380, 1, 0}};
                lpt_play(e, 6, pass);
                snprintf(what, sizeof what, "%u steps, pass %u: pad 2 alone, then a double tap on it", (unsigned)len, (unsigned)pass);
                lpt_loop_expect(what, 8, 8, len == 16u ? ".G......" : len == 48u ? ".G......" : ".G......");
            }
        }
    /* an extension past the end: a 16-step clip, pads 3 + 4 (steps 17-32), then a double tap on pad 6 (steps 41-48) */
    lpt_loop_clip(16);
    {   struct lpt_ev e[] = {{0, 2, 100}, {40, 3, 100}, {200, 3, 0}, {240, 2, 0}};
        lpt_play(e, 4, 16);
        lpt_loop_expect("16 steps, pads 3+4: the clip becomes 32 and loops 17-32", 16, 16, "..GG....");
        check(trk[0].p[P_SLEN] == 32, "launchpad loop: the clip is 32 steps now");
    }
    {   struct lpt_ev e[] = {{0, 5, 100}, {70, 5, 0}, {250, 5, 100}, {320, 5, 0}};
        lpt_play(e, 4, 16);
        lpt_loop_expect("a double tap on pad 6 past the end: the clip becomes 48, loops 41-48", 40, 8, ".....G..");
        check(trk[0].p[P_SLEN] == 48, "launchpad loop: the clip is 48 steps now");
    }
    /* the whole clip clears the loop; the DN2-style flag off is jank's tests' */
    {   struct lpt_ev e[] = {{0, 0, 100}, {40, 5, 100}, {200, 5, 0}, {240, 0, 0}};
        lpt_play(e, 4, 16);
        lpt_loop_expect("pads 1+6 on a 48-step clip: all of it: no loop", 0, 0, "GGGGGG..");
    }
    trk[0].lp_len = 0;
    trk[0].p[P_SLEN] = 16;
}

/* the active section is the view (the User 2026-11-29): the top left step pad is the section's first step; a single short press on a loop pad changes nothing; the quadrant is white */
static void lpt_toggle(uint32_t row, uint32_t col)   /* a step pad pressed and let go */
{
    lpt_pad(row, col, 100);
    lpt_pad(row, col, 0);
}
static void lpt_view_tests(void)
{
    char m[9];
    uint32_t i;
    lpt_loop_clip(48);
    for (i = 0; i < NSTEP; i++)
        trk[0].step[i].n = 0, trk[0].step[i].time = ST_REST;
    {   struct lpt_ev e[] = {{0, 1, 100}, {40, 2, 100}, {200, 2, 0}, {240, 1, 0}};
        lpt_play(e, 4, 16);                      /* pads 2 + 3: steps 9-24 */
    }
    lpt_steps(1500);
    lpt_loop_map(m);
    check(trk[0].lp_start == 8u && trk[0].lp_len == 16u && !strcmp(m, ".GG....."), "launchpad view: pads 2+3 loop steps 9-24, the quadrant shows only those two blocks, in white");
    lpt_toggle(7, 0);                            /* the top left step pad */
    check(trk[0].step[8].n == 1u && trk[0].step[0].n == 0u, "launchpad view: the top left pad is step 9 (the section's first step)");
    lpt_toggle(7, 7);
    lpt_toggle(6, 7);
    check(trk[0].step[15].n == 1u && trk[0].step[23].n == 1u, "launchpad view: the top row is steps 9-16, the second row 17-24");
    lpt_toggle(5, 0);                            /* step 25: outside the section, a dark pad */
    lpt_toggle(4, 7);
    check(trk[0].step[24].n == 0u && trk[0].step[39].n == 0u, "launchpad view: the pads past the section (steps 25-40) are dark and do nothing");
    lpt_pad(2, 7, 100);                          /* a single short press on pad 8 (block 7): nothing at all */
    lpt_steps(80);
    lpt_pad(2, 7, 0);
    lpt_steps(1500);
    lpt_loop_map(m);
    lpt_toggle(7, 0);
    check(trk[0].lp_start == 8u && trk[0].lp_len == 16u && !strcmp(m, ".GG.....") && trk[0].step[8].n == 0u, "launchpad view: a single short press on a loop pad changes nothing (no loop change, no paging: the top left pad is still step 9)");
    {   struct lpt_ev e[] = {{0, 0, 100}, {40, 7, 100}, {200, 7, 0}, {240, 0, 0}};
        lpt_play(e, 4, 16);                      /* pads 1 + 8: the whole clip's blocks 0..7, on a clip of 48 steps: all of it: the loop clears (and the clip is lengthened to 64) */
    }
    lpt_steps(1500);
    check(trk[0].lp_len == 0u, "launchpad view: no loop again");
    lpt_toggle(7, 0);
    check(trk[0].step[0].n == 1u, "launchpad view: no loop: the top left pad is step 1");
    trk[0].step[0].n = 0;
    /* a section longer than 32 steps shows its first 32; the rest is reached by looping it */
    lpt_loop_clip(64);
    {   struct lpt_ev e[] = {{0, 1, 100}, {40, 7, 100}, {200, 7, 0}, {240, 1, 0}};
        lpt_play(e, 4, 16);                      /* pads 2..8: steps 9-64, 56 steps */
    }
    lpt_steps(1500);
    lpt_toggle(7, 0);
    lpt_toggle(4, 7);
    check(trk[0].lp_start == 8u && trk[0].lp_len == 56u && trk[0].step[8].n == 1u && trk[0].step[39].n == 1u, "launchpad view: a 56-step section: its first step top left, 32 steps visible (9-40)");
    for (i = 0; i < NSTEP; i++)
        trk[0].step[i].n = 0;
    trk[0].lp_len = 0;
    trk[0].p[P_SLEN] = 16;
    lpt_steps(1500);
}

/* Delete (scene 4, CC 59), Undo (scene 1, CC 89) and Redo (scene 2, CC 79) on the FM-1 (the User 2026-11-29) */
static uint32_t lpt_side(uint32_t i)
{
    struct jlx_frame f;
    jlapp_frame(&lp.app, &f);
    return f.led[JLX_SIDE0 + i].color;
}
static void lpt_delete_undo_tests(void)
{
    uint32_t k;
    lp.app.n.track = 1;
    song.sel = 1;
    lpt_cc(97, 127);
    lpt_cc(97, 0);
    lpt_steps(1500);
    check(lpt_side(JLAPP_SIDE_DELETE) == JLAPP_PINK_THIRD && lpt_side(JLAPP_SIDE_UNDO) == JLAPP_COLOR_UNDO_DIM && lpt_side(JLAPP_SIDE_REDO) == JLAPP_COLOR_REDO_DIM && lpt_side(2) == JLAPP_COLOR_GRID_DIM && lpt_side(5) == JLAPP_COLOR_MUTE_DIM && lpt_side(6) == JLAPP_COLOR_SOLO_DIM,
          "launchpad: scene 4 Delete dim pink, scenes 1 and 2 Undo and Redo dim, 3 grid speed, 6 Mute and 7 Solo dim");
    lpt_cc(59, 127);                             /* Delete held on a part: the sequencer wipes that track (seq.c seq_wipe_ext), all its notes */
    check(!strcmp(lpt_said, "DELETE NOTE UNDER PLAYHEAD"), "launchpad: Delete held says DELETE NOTE UNDER PLAYHEAD (the FM-1's text, 26 characters: its message buffer is 32)");
    check(lp.app.erase_on && wipe_ext_on == 1u && wipe_ext_trk == 1u && wipe_ext_lanes == ~0u && lpt_side(JLAPP_SIDE_DELETE) == JLAPP_PINK, "launchpad: Delete held on part 2: the wipe is asked for that track, the button is bright pink");
    lpt_cc(59, 0);
    check(!lp.app.erase_on && wipe_ext_on == 0u && lpt_side(JLAPP_SIDE_DELETE) == JLAPP_PINK_THIRD, "launchpad: Delete let go: the wipe is not asked any more");
    lp.app.n.track = LU_LANE0 + 2u;              /* a lane: that lane's hits only */
    lpt_steps(30);
    lpt_cc(59, 127);
    check(wipe_ext_on == 1u && wipe_ext_trk == TRK_DRUM && wipe_ext_lanes == 1u << 2 && song.sel == TRK_DRUM, "launchpad: Delete held on lane 3: the drum track's lane 3 alone");
    lpt_cc(59, 0);
    lp.app.n.track = TRK_DRUM;                   /* the drum track as a whole: every lane */
    lpt_steps(30);
    lpt_cc(59, 127);
    check(wipe_ext_on == 1u && wipe_ext_trk == TRK_DRUM && wipe_ext_lanes == ~0u, "launchpad: Delete held on the drum track: all its lanes");
    lp_detach();                                 /* the Launchpad goes away with Delete held: it ends */
    check(wipe_ext_on == 0u, "launchpad: unplugged with Delete held: the wipe ends");
    lp_attach("Launchpad X");
    lpt_steps(1500);
    /* undo and redo: the panel's history; one level a pad gesture */
    lp.app.n.track = 1;
    song.sel = 1;
    lpt_cc(97, 127);
    lpt_cc(97, 0);
    lpt_steps(1500);
    for (k = 0; k < NSTEP; k++)
        trk[1].step[k].n = 0, trk[1].step[k].time = ST_REST;
    while (undo_can(0))
        undo_apply(0);
    lpt_steps(30);                               /* (the app learns the history is empty at its next pass) */
    lpt_cc(89, 127);
    check(!strcmp(lpt_said, "EMPTY") && lpt_side(JLAPP_SIDE_UNDO) == JLAPP_COLOR_UNDO_DIM, "launchpad: Undo with nothing to undo: EMPTY, no flash");
    lpt_cc(89, 0);
    lpt_toggle(7, 1);                            /* two step presses within 800 ms: two levels */
    lpt_toggle(7, 2);
    check(trk[1].step[1].n == 1u && trk[1].step[2].n == 1u, "launchpad: two step presses set two steps");
    lpt_cc(89, 127);
    lpt_cc(89, 0);
    check(trk[1].step[1].n == 1u && trk[1].step[2].n == 0u && !strcmp(lpt_said, "UNDO"), "launchpad: Undo (scene 1): the last pad gesture only, UNDO said");
    lpt_cc(89, 127);
    lpt_cc(89, 0);
    check(trk[1].step[1].n == 0u && trk[1].step[2].n == 0u, "launchpad: Undo again: the one before");
    check(lpt_side(JLAPP_SIDE_UNDO) == JLAPP_COLOR_UNDO, "launchpad: the Undo button flashes bright after a press that did something");
    lpt_steps(200);
    check(lpt_side(JLAPP_SIDE_UNDO) == JLAPP_COLOR_UNDO_DIM, "launchpad: the Undo light is dim again after its flash");
    lpt_cc(79, 127);
    check(trk[1].step[1].n == 1u && trk[1].step[2].n == 0u && !strcmp(lpt_said, "REDO") && lpt_side(JLAPP_SIDE_REDO) == JLAPP_COLOR_REDO, "launchpad: Redo (scene 2): brings it back, REDO said, the button flashes");
    lpt_cc(79, 0);
    lpt_steps(200);
    check(lpt_side(JLAPP_SIDE_REDO) == JLAPP_COLOR_REDO_DIM, "launchpad: ... for a moment only");
    lpt_cc(79, 127);
    lpt_cc(79, 0);
    check(trk[1].step[2].n == 1u, "launchpad: Redo again");
    lpt_steps(30);
    lpt_cc(79, 127);
    lpt_cc(79, 0);
    check(!strcmp(lpt_said, "EMPTY"), "launchpad: Redo with nothing to redo: EMPTY");
    /* a clip lengthening is one level: undone, the length returns */
    trk[1].p[P_SLEN] = 16;
    lp_act(&(struct jlapp_act){JLAPP_ACT_LOOP, 1, 16, 16, 0, 1, 32});
    check(trk[1].p[P_SLEN] == 32, "launchpad: a range past the clip lengthens it");
    lpt_steps(30);
    lpt_cc(89, 127);
    lpt_cc(89, 0);
    check(trk[1].p[P_SLEN] == 16, "launchpad: Undo: the clip's length returns");
    lpt_cc(79, 127);
    lpt_cc(79, 0);
    check(trk[1].p[P_SLEN] == 32, "launchpad: Redo: the longer clip again");
    trk[1].lp_len = 0;
    trk[1].p[P_SLEN] = 16;
    for (k = 0; k < NSTEP; k++)
        trk[1].step[k].n = 0, trk[1].step[k].time = ST_REST;
    lp.app.n.track = 0;
    song.sel = 0;
    lpt_steps(1500);
}

/* The chord gesture (the User 2026-11-29: hold a step, the keys show its notes, a key toggles its note) */
static uint32_t lpt_color(uint32_t row, uint32_t col);
static uint8_t lpt_key_note(uint32_t row, uint32_t col)   /* the note of a key of the melodic keyboard (row 0 the bottom) */
{
    struct jln_pad p;
    jln_key(&lp.app.n, lp.app.scale, row * 4u + col, &p);
    return (uint8_t)p.note;
}
static void lpt_chord_tests(void)
{
    uint32_t k;
    uint8_t n0 = lpt_key_note(0, 0), n1 = lpt_key_note(0, 1), n2 = lpt_key_note(0, 2), n3 = lpt_key_note(0, 3);   /* the notes of the keys in the bottom row (row 0, columns 0..3) */
    lpt_loop_clip(16);
    trk[0].p[P_VOICE] = V_POLY;
    for (k = 0; k < NSTEP; k++)
        memset(&trk[0].step[k], 0, sizeof trk[0].step[k]), trk[0].step[k].time = ST_REST;
    trk[0].step[2] = (step_t){{n0, n2, n3}, 3, ST_NOTE, SF_ACCENT, 90, 0, 0, {0}};   /* step 3: a three-note chord, accented */
    while (undo_can(0))
        undo_apply(0);
    lpt_steps(300);
    lpt_pad(7, 2, 100);                          /* the step held */
    lpt_steps(60);
    check(lpt_color(0, 0) == JLST_COLOR_CHORD && lpt_color(0, 2) == JLST_COLOR_CHORD && lpt_color(0, 3) == JLST_COLOR_CHORD && lpt_color(0, 1) != JLST_COLOR_CHORD,
          "launchpad chord: a held step lights its three notes (keys 0, 2, 3) PINK on the keys");
    check(trk[0].step[2].n == 3u, "launchpad chord: holding writes nothing");
    lpt_pad(0, 0, 100);                          /* a lit key: out */
    lpt_pad(0, 0, 0);
    lpt_pad(0, 1, 100);                          /* an unlit key: in */
    lpt_pad(0, 1, 0);
    lpt_steps(60);
    check(trk[0].step[2].n == 3u && trk[0].step[2].note[0] == n2 && trk[0].step[2].note[1] == n3 && trk[0].step[2].note[2] == n1 && (trk[0].step[2].flags & SF_ACCENT), "launchpad chord: key 0 out, key 1 in; the rest of the step is as it was");
    check(lpt_color(0, 0) != JLST_COLOR_CHORD && lpt_color(0, 1) == JLST_COLOR_CHORD, "launchpad chord: the lights follow what is stored");
    lpt_pad(7, 2, 0);
    lpt_steps(60);
    check(lpt_color(0, 1) != JLST_COLOR_CHORD && lp.app.step.note == -1, "launchpad chord: let go: the lights are back, no picked key");
    lpt_cc(89, 127);                             /* ONE undo for the whole hold */
    lpt_cc(89, 0);
    check(trk[0].step[2].n == 3u && trk[0].step[2].note[0] == n0 && trk[0].step[2].note[1] == n2 && trk[0].step[2].note[2] == n3, "launchpad chord: one Undo brings the step back as it was before the hold");
    lpt_cc(79, 127);
    lpt_cc(79, 0);
    check(trk[0].step[2].note[0] == n2 && trk[0].step[2].note[2] == n1, "launchpad chord: Redo: the edit again");
    trk[0].step[4] = (step_t){{n3}, 1, ST_NOTE, 0, 90, 0, 0, {0}};
    lpt_steps(300);
    lpt_pad(7, 4, 100);
    lpt_pad(0, 3, 100);
    lpt_pad(0, 3, 0);
    lpt_pad(7, 4, 0);
    lpt_steps(60);
    check(trk[0].step[4].n == 0u && trk[0].step[4].time == ST_REST, "launchpad chord: the last note removed: the trig is gone");
    lpt_pad(7, 6, 100);
    for (k = 0; k < 5u; k++) {
        lpt_pad(k % 4u, k / 4u, 100);
        lpt_pad(k % 4u, k / 4u, 0);
    }
    lpt_pad(7, 6, 0);
    lpt_steps(60);
    check(trk[0].step[6].n == 4u && !strcmp(lpt_said, "CHORD FULL"), "launchpad chord: an empty step, five keys: four notes and CHORD FULL");
    lpt_toggle(7, 5);
    check(trk[0].step[5].n == 1u && trk[0].step[5].time == ST_NOTE, "launchpad chord: a step press with no key is the toggle, as it was");
    lpt_toggle(7, 5);
    check(trk[0].step[5].n == 0u, "launchpad chord: ... and off again");
    trk[0].p[P_VOICE] = V_MONO;
    lpt_pad(7, 7, 100);
    lpt_pad(0, 0, 100);
    lpt_pad(0, 0, 0);
    lpt_pad(0, 2, 100);
    lpt_pad(0, 2, 0);
    lpt_pad(7, 7, 0);
    check(trk[0].step[7].n == 1u && !strcmp(lpt_said, "NEEDS POLY"), "launchpad chord: a MONO track: the first key is the step's note, the second says NEEDS POLY");
    trk[0].p[P_VOICE] = V_POLY;
    for (k = 0; k < NSTEP; k++)
        memset(&trk[0].step[k], 0, sizeof trk[0].step[k]), trk[0].step[k].time = ST_REST;
    lpt_steps(300);
}

/* GRID SPEED (scene 3, CC 69), MUTE (scene 6, CC 39, held + a pad) and SOLO (scene 7, CC 29) on the FM-1 (the User 2026-11-29) */
static uint32_t lpt_color(uint32_t row, uint32_t col)
{
    struct jlx_frame f;
    jlapp_frame(&lp.app, &f);
    return f.led[JLX_PAD0 + row * 8u + col].color;
}
static void lpt_note_mode(void)
{
    lpt_cc(96, 127);
    lpt_cc(96, 0);
}
static void lpt_grid_mute_solo_tests(void)
{
    uint32_t k;
    lpt_note_mode();
    lp.app.n.track = 1;
    song.sel = 1;
    song.solo = 0;
    trk[1].p[P_SDIV] = DUR_DEF_16;
    lpt_steps(1500);
    check(lpt_side(2) == JLAPP_COLOR_GRID_DIM && lpt_side(5) == JLAPP_COLOR_MUTE_DIM && lpt_side(6) == JLAPP_COLOR_SOLO_DIM, "launchpad: scenes 3, 6 and 7 lit dim: grid speed purple, Mute red, Solo blue");
    /* grid speed: the current track's SEQ DIV, 1/4 1/8 1/16 1/32 round (DUR indices 10 13 16 19); 1/16 is the default */
    lpt_cc(69, 127);
    check(trk[1].p[P_SDIV] == 19 && !strcmp(lpt_said, "GRID 1/32") && lpt_side(2) == JLAPP_COLOR_GRID, "launchpad: Grid speed: 1/16 -> 1/32 (DIV index 19), GRID 1/32 said, the button flashes bright");
    lpt_cc(69, 0);
    lpt_steps(200);
    check(lpt_side(2) == JLAPP_COLOR_GRID_DIM, "launchpad: ... for a moment only");
    lpt_cc(69, 127);
    lpt_cc(69, 0);
    check(trk[1].p[P_SDIV] == 10 && !strcmp(lpt_said, "GRID 1/4") && trk[0].p[P_SDIV] == DUR_DEF_16, "launchpad: 1/32 -> 1/4 (DIV index 10), the other tracks unchanged");
    lpt_cc(69, 127);
    lpt_cc(69, 0);
    check(trk[1].p[P_SDIV] == 13 && !strcmp(lpt_said, "GRID 1/8"), "launchpad: 1/4 -> 1/8 (index 13)");
    lpt_cc(69, 127);
    lpt_cc(69, 0);
    check(trk[1].p[P_SDIV] == 16 && !strcmp(lpt_said, "GRID 1/16"), "launchpad: 1/8 -> 1/16 (index 16)");
    trk[1].p[P_SDIV] = 15;                       /* a triplet (1/8T: index 15): none of the four, the next press is 1/16 */
    lpt_cc(69, 127);
    lpt_cc(69, 0);
    check(trk[1].p[P_SDIV] == 16 && !strcmp(lpt_said, "GRID 1/16"), "launchpad: a division that is none of the four goes to 1/16");
    lpt_steps(30);                               /* one undo level: the panel's undo gives the division back */
    lpt_cc(69, 127);
    lpt_cc(69, 0);
    check(trk[1].p[P_SDIV] == 19, "launchpad: Grid: 1/16 -> 1/32 again");
    lpt_steps(30);
    lpt_cc(89, 127);
    lpt_cc(89, 0);
    check(trk[1].p[P_SDIV] == 16, "launchpad: Undo gives the division back (one level a press)");
    trk[1].p[P_SDIV] = DUR_DEF_16;
    lp.app.n.track = LU_LANE0 + 3u;              /* a lane: the drum track's division, every lane's */
    lpt_steps(30);
    lpt_cc(69, 127);
    lpt_cc(69, 0);
    check(trk[TRK_DRUM].p[P_SDIV] == 19 && trk[1].p[P_SDIV] == DUR_DEF_16 && trk[0].p[P_SDIV] == DUR_DEF_16, "launchpad: on a lane the press sets the drum track's division (all its lanes), not a part's");
    trk[TRK_DRUM].p[P_SDIV] = DUR_DEF_16;
    lp.app.n.track = 1;
    lpt_steps(30);
    /* Mute held in Note mode: the bottom row of the 4 tracks are the track pads; a press toggles that track's sound mute (P_MUTE) */
    lpt_cc(39, 127);
    check(lp.app.mute_on && lpt_side(5) == JLAPP_COLOR_MUTE && lpt_color(1, 0) != 0u && lpt_color(1, 3) != 0u && lpt_color(1, 4) == 0u, "launchpad: Mute held: bright, the four tracks' pads on the second row from the bottom");
    lpt_pad(1, 2, 100);
    lpt_pad(1, 2, 0);
    check(trk[2].p[P_MUTE] == 1 && !trk[1].p[P_MUTE] && !strcmp(lpt_said, "MUTE TRACK 3") && lu.nheld == 0u, "launchpad: Mute + the track 3 pad: T3 muted, MUTE TRACK 3 said, nothing plays");
    lpt_steps(30);
    check(lpt_color(1, 2) == JLAPP_COLOR_MUTED_PAD, "launchpad: the muted track's pad is dim red");
    lpt_cc(39, 0);
    check(!lp.app.mute_on && lpt_side(5) == JLAPP_COLOR_MUTE && trk[2].p[P_MUTE] == 1, "launchpad: Mute let go: the mute stays as set (scene 6 full red while a track is muted, jank f9fb239)");
    lpt_cc(39, 127);
    lpt_pad(1, 2, 100);
    lpt_pad(1, 2, 0);
    check(trk[2].p[P_MUTE] == 0 && !strcmp(lpt_said, "UNMUTE TRACK 3"), "launchpad: the pad again: unmuted");
    lpt_pad(1, 3, 100);                          /* the drum track as a whole (track 4: the pad of its own) */
    lpt_pad(1, 3, 0);
    check(trk[TRK_DRUM].p[P_MUTE] == 1 && !strcmp(lpt_said, "MUTE DRUM"), "launchpad: the drum track's pad mutes the drum track");
    trk[TRK_DRUM].p[P_MUTE] = 0;
    lpt_cc(39, 0);
    /* the drum track in Note mode: Mute held + a lane pad mutes that lane (the mixer's lane mute) */
    lp.app.n.track = TRK_DRUM;
    song.sel = TRK_DRUM;
    lpt_steps(30);
    lpt_cc(39, 127);
    lpt_pad(0, 2, 100);
    lpt_pad(0, 2, 0);
    check(dlm_muted(2) && !dlm_muted(1) && !strcmp(lpt_said, "MUTE LANE 3") && lu.nheld == 0u, "launchpad: Mute + a lane pad: that lane muted (MUTE LANE 3), it does not play");
    lpt_steps(30);
    check(lpt_color(0, 2) == JLAPP_COLOR_MUTED_PAD, "launchpad: the muted lane's pad is dim red");
    lpt_cc(39, 0);
    lpt_pad(0, 2, 100);
    check(lu.nheld == 1u, "launchpad: Mute let go: the muted lane's pad plays again (a muted lane is silent in the mix)");
    lpt_pad(0, 2, 0);
    lpt_cc(39, 127);
    lpt_pad(0, 2, 100);
    lpt_pad(0, 2, 0);
    lpt_cc(39, 0);
    check(!dlm_muted(2), "launchpad: unmuted again");
    /* the drum step mode: a lane pad mutes the lane, it does not select it */
    lpt_cc(97, 127);
    lpt_cc(97, 0);
    lpt_steps(30);
    lpt_cc(39, 127);
    lpt_pad(1, 1, 100);
    lpt_pad(1, 1, 0);
    check(dlm_muted(5) && lp.app.n.track == TRK_DRUM && !strcmp(lpt_said, "MUTE LANE 6") && lpt_color(1, 1) == JLST_COLOR_MUTED, "launchpad: drum step mode: Mute + a lane pad mutes the lane, the track chosen stays, the pad is dim red");
    lpt_pad(1, 1, 100);
    lpt_pad(1, 1, 0);
    lpt_cc(39, 0);
    check(!dlm_muted(5), "launchpad: ... and back");
    /* Solo: a tap, the current track; a lane when a lane is the current track */
    lpt_note_mode();
    lp.app.n.track = 2;
    song.sel = 2;
    lpt_steps(30);
    lpt_cc(29, 127);
    lpt_cc(29, 0);
    check((song.solo >> 2 & 1u) && !strcmp(lpt_said, "SOLO TRACK 3") && lpt_side(6) == JLAPP_COLOR_SOLO, "launchpad: Solo: T3 soloed, SOLO TRACK 3 said, the button blue");
    lpt_cc(29, 127);
    lpt_cc(29, 0);
    check(!(song.solo >> 2 & 1u) && !strcmp(lpt_said, "UNSOLO TRACK 3") && lpt_side(6) == JLAPP_COLOR_SOLO_DIM, "launchpad: Solo again: off");
    lp.app.n.track = TRK_DRUM;
    lpt_steps(30);
    lpt_cc(29, 127);
    lpt_cc(29, 0);
    check((song.solo >> TRK_DRUM & 1u) && !strcmp(lpt_said, "SOLO DRUM"), "launchpad: Solo in Note mode on the drum track: the whole drum track");
    lpt_cc(29, 127);
    lpt_cc(29, 0);
    lpt_cc(97, 127);
    lpt_cc(97, 0);
    lp.app.n.track = LU_LANE0 + 4u;              /* a lane is the current track in the drum step mode: that lane */
    lpt_steps(30);
    lpt_cc(29, 127);
    lpt_cc(29, 0);
    check(dlm_solo >> 4 & 1u && !(song.solo >> TRK_DRUM & 1u) && !strcmp(lpt_said, "SOLO LANE 5") && lpt_side(6) == JLAPP_COLOR_SOLO, "launchpad: Solo in the drum step mode: that lane (the unit has lane solo)");
    lpt_cc(29, 127);
    lpt_cc(29, 0);
    check(!(dlm_solo >> 4 & 1u), "launchpad: ... and off");
    /* the panel's own mute moves what the next Mute press writes from (a whole mask is written: stale ones would clobber it) */
    trk[0].p[P_MUTE] = 1;
    lpt_note_mode();
    lp.app.n.track = 1;
    lpt_steps(30);
    lpt_cc(39, 127);
    lpt_pad(1, 1, 100);
    lpt_pad(1, 1, 0);
    lpt_cc(39, 0);
    check(trk[0].p[P_MUTE] == 1 && trk[1].p[P_MUTE] == 1, "launchpad: a mute set at the panel is kept when the Launchpad mutes another track");
    trk[0].p[P_MUTE] = 0;
    trk[1].p[P_MUTE] = 0;
#if FELUCCA_AUTO
    /* a step's mute (the store's mute event, as the panel's SAVE held on the note): the step keeps its note, shows dim red, does not play; clearing the step drops it */
    lp.app.n.track = 1;
    song.sel = 1;
    for (k = 0; k < NSTEP; k++)
        trk[1].step[k].n = 0, trk[1].step[k].time = ST_REST;
    trk[1].step[0] = (step_t){{60}, 1, ST_NOTE, 0, 100, 0, 0, {0}};
    lpt_cc(97, 127);
    lpt_cc(97, 0);
    lpt_steps(300);
    check(lpt_color(7, 0) == JLST_COLOR_ON, "launchpad: step mute: the note's step is green");
    lpt_cc(39, 127);
    lpt_said[0] = 0;
    lpt_pad(7, 0, 100);
    lpt_pad(7, 0, 0);
    lpt_cc(39, 0);
    check(step_muted(&trk[1], 0, 0) && trk[1].step[0].n == 1u && trk[1].step[0].time == ST_NOTE && !lpt_said[0], "launchpad: Mute + a step pad: the step's mute set, its note kept, nothing said (the pad colour is the feedback)");
    lpt_steps(300);
    check(lpt_color(7, 0) == JLST_COLOR_MUTED, "launchpad: the muted step is dim red");
    lpt_cc(89, 127);
    lpt_cc(89, 0);
    check(!step_muted(&trk[1], 0, 0), "launchpad: Undo takes the step mute back (one level)");
    lpt_cc(79, 127);
    lpt_cc(79, 0);
    check(step_muted(&trk[1], 0, 0), "launchpad: Redo puts it back");
    lpt_cc(39, 127);
    lpt_pad(7, 1, 100);                          /* an empty step: nothing to mute, and Mute never sets a note */
    lpt_pad(7, 1, 0);
    check(trk[1].step[1].n == 0u && !step_muted(&trk[1], 1, 0), "launchpad: Mute + an empty step: nothing");
    lpt_said[0] = 0;
    lpt_pad(7, 0, 100);
    lpt_pad(7, 0, 0);
    lpt_cc(39, 0);
    check(!step_muted(&trk[1], 0, 0) && trk[1].step[0].n == 1u && !lpt_said[0], "launchpad: the pad again: the step plays again, nothing said");
    lpt_cc(39, 127);
    lpt_pad(7, 0, 100);
    lpt_pad(7, 0, 0);
    lpt_cc(39, 0);
    lpt_toggle(7, 0);                            /* a plain press on a muted step clears it, and its mute with it (the panel's step_wipe) */
    check(trk[1].step[0].n == 0u && !step_muted(&trk[1], 0, 0), "launchpad: a step press (no Mute) clears a muted step and drops its mute");
    {                                            /* the act itself (the sequencer plays around a muted step: seq.c, auto.c auto_muted) */
        trk[1].step[0] = (step_t){{60}, 1, ST_NOTE, 0, 100, 0, 0, {0}};
        lp_act(&(struct jlapp_act){JLAPP_ACT_STEP_MUTE, 1, 0, 0, 0, 1, 0});
        check(step_muted(&trk[1], 0, 0), "launchpad: JLAPP_ACT_STEP_MUTE op 1 sets the mute");
        lp_act(&(struct jlapp_act){JLAPP_ACT_STEP_MUTE, 1, 0, 0, 0, 0, 0});
        check(!step_muted(&trk[1], 0, 0), "launchpad: op 0 clears it");
        trk[1].step[0].n = 0;
        trk[1].step[0].time = ST_REST;
    }
    /* a drum lane's hit */
    lp.app.n.track = LU_LANE0 + 1u;
    song.sel = TRK_DRUM;
    dstep_set(&trk[TRK_DRUM].dstep[2], 1, LV_NORM, 0);
    lpt_steps(300);
    lpt_cc(39, 127);
    lpt_pad(7, 2, 100);
    lpt_pad(7, 2, 0);
    lpt_cc(39, 0);
    check(step_muted(&trk[TRK_DRUM], 2, 1) && !step_muted(&trk[TRK_DRUM], 2, 0) && (dstep_mask(&trk[TRK_DRUM].dstep[2]) >> 1 & 1u), "launchpad: drum step mode: Mute + a step pad mutes that lane's hit, the hit stays");
    lp_act(&(struct jlapp_act){JLAPP_ACT_STEP, LU_LANE0 + 1u, 0, 255, 2, JDL_STEP_CLEAR, 255});
    check(!step_muted(&trk[TRK_DRUM], 2, 1) && !(dstep_mask(&trk[TRK_DRUM].dstep[2]) >> 1 & 1u), "launchpad: clearing the hit drops its mute");
    lp.app.n.track = TRK_DRUM;                   /* the drum track as a whole has no hit to name */
    lpt_steps(30);
    dstep_set(&trk[TRK_DRUM].dstep[3], 1, LV_NORM, 0);
    lp_act(&(struct jlapp_act){JLAPP_ACT_STEP_MUTE, TRK_DRUM, 0, 0, 3, 1, 0});
    check(!step_muted(&trk[TRK_DRUM], 3, 1), "launchpad: a step mute on the drum track as a whole: nothing");
    memset(trk[TRK_DRUM].dstep, 0, sizeof trk[TRK_DRUM].dstep);
#else
    (void)k;
#endif
    lpt_note_mode();
    lp.app.n.track = 0;
    song.sel = 0;
    song.solo = 0;
    for (k = 0; k < NSTEP; k++)
        trk[1].step[k].n = 0, trk[1].step[k].time = ST_REST;
    lpt_steps(1500);
}

/* Record HELD from the Launchpad's scene 8 (the User 2026-11-29): the panel's REC ring and clear, jank's core timing them (0.7 s, then 1.3 s): a tap arms as ever; held 0.7 s the arm is put back and the ring (rh) starts on the Launchpad's
 * track; 1.3 s later the panel's clear is asked (op_clear_track, a lane's op_clear_lane); let go before, nothing; a free take has no ring. The ring's drawing and the clear's effect are tests/ui_optimist_rechold.h's. */
static void lpt_rechold_tests(void)
{
    uint32_t c0, l0;
    lp.app.n.track = 1;
    song.sel = 1;
    song.rec = 0;
    rec_wait = 0;
    lpt_steps(1200);
    c0 = lpt_clears;
    lpt_cc(19, 127);
    lpt_steps(200);
    lpt_cc(19, 0);
    lpt_steps(2500);
    check(rec_wait == 1u && !rh.ring && !rh.lp && lpt_clears == c0, "launchpad: Record tapped: armed, no ring, nothing cleared");
    lpt_cc(19, 127);
    lpt_steps(200);
    lpt_cc(19, 0);
    check(rec_wait == 0u, "launchpad: Record tapped again: disarmed");
    lpt_steps(1200);
    lpt_cc(19, 127);                             /* held */
    lpt_steps(500);
    check(rec_wait == 1u && !rh.ring, "launchpad: Record held 0.5 s: still the press (armed), no ring yet");
    lpt_steps(300);
    check(rec_wait == 0u && song.rec == 0u && rh.ring && rh.lp && rh.trk == 1u && rh.lane == -1, "launchpad: held past 0.7 s: the press undone, the panel's ring on T2");
    lpt_steps(600);
    check(rh.ring && lpt_clears == c0, "launchpad: the ring half way: nothing cleared");
    lpt_steps(1000);
    check(!rh.ring && !rh.lp && lpt_clears == c0 + 1u && lpt_clear_k == 1u && rec_wait == 0u, "launchpad: held to the end (0.7 + 1.3 s): the panel's clear of T2, not armed");
    lpt_steps(2000);
    lpt_cc(19, 0);
    check(lpt_clears == c0 + 1u && !rh.ring, "launchpad: let go after: nothing more");
    lpt_steps(1200);
    lpt_cc(19, 127);                             /* let go early, in the ring */
    lpt_steps(1500);
    check(rh.ring && rh.lp, "launchpad: the ring fills again");
    ui.force = 0;
    lpt_cc(19, 0);
    check(!rh.ring && !rh.lp && ui.force == 1u && lpt_clears == c0 + 1u && rec_wait == 0u, "launchpad: let go at 1.5 s: the ring gone, the screen repainted, nothing cleared");
    lpt_steps(3000);
    check(lpt_clears == c0 + 1u, "launchpad: ... and nothing later");
    lp.app.n.track = LU_LANE0 + 2u;              /* a lane: the lane's steps only */
    lpt_steps(1200);
    l0 = lpt_clear_lane_n;
    lpt_cc(19, 127);
    lpt_steps(2100);
    check(!rh.ring && lpt_clear_lane_n == l0 + 1u && lpt_clear_lane == 2u && lpt_clears == c0 + 1u && song.sel == TRK_DRUM, "launchpad: Record held on lane 3: that lane's clear (op_clear_lane 2), the drum track chosen");
    lpt_cc(19, 0);
    lp.app.n.track = 1;
    song.sel = 1;
    lpt_steps(1200);
    ft_on = 1;                                   /* a free take: closed by the REC key only: no ring */
    lpt_cc(19, 127);
    lpt_steps(2100);
    check(!rh.ring && lpt_clears == c0 + 1u, "launchpad: a free take: Record held makes no ring and clears nothing");
    lpt_cc(19, 0);
    ft_on = 0;
    song.rec = 0;
    rec_wait = 0;
}

#include "launchpad_latency.h"
#if FELUCCA_LAUNCHPAD_DN2
static uint32_t lpt_dn2_pkts;                    /* what went to the Digitone (its USB ring: always room here) */
static int lp_dn2_room(void) { return 64; }
static void lp_dn2_tx(uint32_t pkt) { (void)pkt; lpt_dn2_pkts++; }
static int64_t lpt_link_ub = -1;                 /* Link's beat now (micro-beats), -1: not running */
static int64_t lp_link_phase(int64_t ub, int64_t q)
{
    int64_t r = ub % q;
    return r < 0 ? r + q : r;
}
static int lp_link_beat(int64_t *ub, int32_t *mpb)
{
    if (lpt_link_ub < 0)
        return 0;
    *ub = lpt_link_ub;
    *mpb = 500000;                               /* (120 BPM) */
    return 1;
}
/* LINK MODE (the User 2026-12-05: as with jank): the Digitone's PLAY / STOP (a LINK REQUEST) ask the FM-1. Not following Link: a start is called off and
 * nothing moves (its keys are its own then); following Link: a start is the FM-1's PLAY (it waits for the bar line), a start while the FM-1 plays is a
 * Start for the Digitone alone on the next bar line, a stop stops the FM-1, or calls off its start still waiting */
static void lpt_link_mode_tests(void)
{
    struct jdl_link_req start = {JDL_LR_START, 0, 0, 1}, stop = {JDL_LR_STOP, 0, 0, 2};
    jdm_init(&lpd_jdm);
    song.playing = 0;
    transport_req = 0;
    lpd_link_request(&lp.d2.jdl, fm1_ms, &start);
    check(transport_req == 0u && !lpd_jdm.pending, "LINK MODE: not following Link, the Digitone's start is called off: the FM-1 does not move");
#if FELUCCA_LINK && FELUCCA_MIDI_CLKOUT
    sy.src = MSRC_LINK;
    lpt_link_ub = 4500000;                       /* (beat 4.5: the bar line is 3.5 beats away, 1750 ms at 120) */
    check(jdm_ms_to_bar(1, lpt_link_ub, 500000, 4) == 1750u, "LINK MODE: the time to Link's bar line (3.5 beats at 120 BPM: 1750 ms)");
    start.id = 6;                                /* (a new request: the same id again is the Digitone's resend, answered but not acted on) */
    lpd_link_request(&lp.d2.jdl, fm1_ms, &start);
    check(transport_req == 1u && lpd_jdm.pending, "LINK MODE: following Link, the Digitone's start is the FM-1's PLAY (it waits for the bar line)");
    stop.id = 3;
    lpd_link_request(&lp.d2.jdl, fm1_ms, &stop);
    check(transport_req == 2u, "LINK MODE: a stop calls off the FM-1's start still waiting for its bar line");
    transport_req = 0;
    song.playing = 1;
    clko_host_go = 0;
    start.id = 4;
    lpd_link_request(&lp.d2.jdl, fm1_ms, &start);
    check(clko_host_go == 1u && transport_req == 0u, "LINK MODE: the FM-1 already plays: a Start for the Digitone alone on its next bar line");
    stop.id = 5;
    lpd_link_request(&lp.d2.jdl, fm1_ms, &stop);
    check(transport_req == 2u, "LINK MODE: a stop while the FM-1 plays stops it");
    song.playing = 0;
    transport_req = 0;
    clko_host_go = 0;
    sy.src = 0;
    lpt_link_ub = -1;
#endif
}
/* The switch (the User 2026-12-04): Session held + scene 1 drives the FM-1, + scene 2 the Digitone II; without the Digitone there
 * is no switch (scene 2 keeps its own meaning); what the old unit holds ends there; each unit says its name on the screen; the
 * Digitone gone while in use: back to the FM-1. (CC 95 Session, 89 scene 1, 79 scene 2) */
static void lpt_session_scene(uint32_t scene_cc)
{
    lpt_cc(95, 127);
    lpt_cc(scene_cc, 127);
    lpt_cc(scene_cc, 0);
    lpt_cc(95, 0);
    lpt_steps(20);
}
static void lpt_switch_tests(void)
{
    struct jlx_frame f;
    lpt_said[0] = 0;
    check(jlsw_active(&lp.sw) == &lp.app && !lp.dn2_up, "launchpad switch: no Digitone: the Launchpad drives the FM-1");
    lpt_session_scene(79);
    check(jlsw_active(&lp.sw) == &lp.app && lpt_said[0] != 'D', "launchpad switch: no Digitone: Session + scene 2 does not switch");
    lp_dn2_present(1);
    lpt_cc(95, 127);
    jlsw_frame(&lp.sw, &f);
    check(f.led[JLX_SIDE0].color == JLSW_COLOR_UNIT0 && f.led[JLX_SIDE0 + 1u].color == JLSW_COLOR_UNIT1,
          "launchpad switch: Session held with the Digitone there: scene 1 lit 49, scene 2 lit 36");
    lpt_cc(95, 0);
    lpt_steps(20);
    lpt_pad(0, 0, 100);
    v14_blocks(2);
    check(lu.nheld == 1u, "launchpad switch: on the FM-1, a pad plays it");
    lpt_session_scene(79);
    v14_blocks(40);
    check(jlsw_active(&lp.sw) == &lp.dn2 && lu.nheld == 0u && str_eq(lpt_said, "DIGITONE"),
          "launchpad switch: Session + scene 2: the Digitone; the FM-1's held note ends; the screen says DIGITONE");
    lpt_pad(0, 0, 0);
    lpt_pad(1, 1, 100);
    v14_blocks(2);
    lpt_steps(50);
    check(lu.nheld == 0u && lpt_dn2_pkts > 0u, "launchpad switch: on the Digitone, a pad plays nothing on the FM-1; the Digitone is talked to (its live control)");
    lpt_pad(1, 1, 0);
    lpt_steps(100);
    lpt_take();
    lpt_session_scene(89);
    check(jlsw_active(&lp.sw) == &lp.app && str_eq(lpt_said, "FM-1"), "launchpad switch: Session + scene 1: the FM-1 again; the screen says FM-1");
    lpt_steps(100);
    lpt_take();
    check(lpt_lights >= 16u, "launchpad switch: the FM-1's lights again, all of them");
    lpt_pad(0, 0, 100);
    v14_blocks(2);
    check(lu.nheld == 1u, "launchpad switch: back on the FM-1, a pad plays it");
    lpt_pad(0, 0, 0);
    v14_blocks(40);
    lpt_session_scene(79);
    lp_dn2_present(0);
    check(jlsw_active(&lp.sw) == &lp.app && !lp.dn2_up, "launchpad switch: the Digitone unplugged while in use: back to the FM-1");
}
#endif
/* The other Launchpads (the owner 2026-12-06): a Mini MK3 is brought into Programmer mode with its own SysEx header, an old one (S: red / green, no SysEx) by plain CC messages, its pads
 * are notes 16 x row (0 = top) + column, and its lights are 16 x green + red + 12 */
static uint32_t lpt_ring[256], lpt_ring_n;
static void lpt_gather(uint32_t ms)                /* the main loop for ms, the USB side taking every packet out as it comes (the lights wait for the ring to be empty) */
{
    uint32_t p;
    lpt_ring_n = 0;
    for (uint32_t t = 0; t < ms; t += 10u) {
        lpt_steps(10);
        while (lp_out(&p) && lpt_ring_n < 256u)
            lpt_ring[lpt_ring_n++] = p;
    }
}
static void lpt_models_tests(void)
{
    uint32_t i, lights = 0, bad = 0;
    lp_attach("Launchpad Mini MK3");
    lpt_steps(500);
    lpt_take();
    check(lpt_sysex == 3u && lpt_first[5] == 0x0Du && lpt_first[6] == 0x0Eu && lpt_first[7] == 0x01u && lpt_lights == 0u,
          "launchpad Mini MK3: Programmer mode with its own header (F0 00 20 29 02 0D 0E 01 F7)");
    lp_in(0x04u | 0xF0u << 8 | 0x00u << 16 | 0x20u << 24);
    lp_in(0x04u | 0x29u << 8 | 0x02u << 16 | 0x0Du << 24);
    lp_in(0x07u | 0x0Eu << 8 | 0x01u << 16 | 0xF7u << 24);
    lpt_steps(20);
    lpt_take();
    lpt_steps(700);
    lpt_take();
    check(lpt_lights >= 16u, "launchpad Mini MK3: after its answer and the settle, the lights");
    lpt_pad(0, 0, 100);
    v14_blocks(2);
    check(lu.nheld == 1u && lu.held[0].trk == 0u, "launchpad Mini MK3: a pad plays T1 (the X's numbers, no velocity: 127)");
    lpt_pad(0, 0, 0);
    v14_blocks(40);
    lp_detach();
    lpt_steps(50);
    lpt_take();

    lp_attach("Launchpad S");                        /* red / green, no SysEx: reset and flashing on, then the lights */
    lpt_gather(2500);
    check(lpt_ring_n >= 18u && lpt_ring[0] == (0x0Bu | 0xB0u << 8) && lpt_ring[1] == (0x0Bu | 0xB0u << 8 | 0x28u << 24),
          "launchpad S: no SysEx: CC 0 0 (reset) then CC 0 28h (flashing on), plain packets on cable 0");
    for (i = 2; i < lpt_ring_n; i++) {
        uint32_t cin = lpt_ring[i] & 15u, num = lpt_ring[i] >> 16 & 255u, vel = lpt_ring[i] >> 24;
        lights += cin == 9u || cin == 0xBu;
        bad += (lpt_ring[i] >> 4 & 15u) != 0u || (vel != 0u && (vel & 12u) == 0u) || vel > 63u + 12u || (cin == 9u && ((num & 15u) > 8u || (num >> 4) > 7u));
    }
    check(lights >= 16u && !bad, "launchpad S: every light on cable 0, a note 16 x row + column (or the scene column), a velocity 16 x green + red + flags (8 or 12)");
    lpt_ring_n = 0;
    lp_in(0x09u | 0x90u << 8 | 112u << 16 | 127u << 24);   /* the bottom left pad: row 7 from the top, column 0 */
    v14_blocks(2);
    check(lu.nheld == 1u && lu.held[0].trk == 0u, "launchpad S: its bottom left pad (note 112) plays T1");
    lp_in(0x08u | 0x80u << 8 | 112u << 16);
    v14_blocks(40);
    lp_in(0x09u | 0x90u << 8 | 0x39u << 16 | 127u << 24);  /* note 57: column 9, not a pad */
    check(lu.nheld == 0u, "launchpad S: a note that is no pad or button does nothing");
    lp_detach();
    lpt_steps(50);
    lpt_take();
}

static void lpt_tests(void)
{
    uint32_t i;
    for (i = 0; i < NPART; i++) {
        host_preset(&trk[i], 0, 1);
        trk[i].p[P_VOICE] = V_POLY;
        trk[i].p[P_MUTE] = 0;
        memset(trk[i].step, 0, sizeof trk[i].step);
        trk[i].p[P_SLEN] = 16, trk[i].p[P_SDIV] = DUR_DEF_16, trk[i].p[P_SGATE] = 64;
    }
    memset(trk[TRK_DRUM].dstep, 0, sizeof trk[TRK_DRUM].dstep);
    trk[TRK_DRUM].p[P_SLEN] = 16, trk[TRK_DRUM].p[P_SDIV] = DUR_DEF_16;
    song.g[G_BPM] = 120;
    song.solo = 0;
    song.sel = 0;
    transport_req = 2;
    v14_blocks(4);
    v14_stable();
    usb.config = 1;
    fm1_ms += 10000;

    check(lp_name_ok("Launchpad X") && lp_name_ok("Launchpad Mini MK3") && lp_name_ok("Launchpad MK2") && lp_name_ok("Launchpad Pro") && lp_name_ok("Launchpad S") && lp_name_ok("Launchpad Mini") && lp_name_ok("Launchpad"),
          "launchpad: the X, Mini MK3, MK2, Pro and the old Launchpads (first, S, Mini) are Launchpads");
    check(!lp_name_ok("Launchkey Mini MK3") && !lp_name_ok("Launchpad Pro MK3") && !lp_name_ok("") && !lp_name_ok(NULL), "launchpad: a Launchkey, a Pro MK3 (another protocol), no name: not");

    /* attach: Programmer mode after the wait, the setup after its answer, the lights after the settle */
    lp_attach("Launchpad X");
    lpt_steps(100);
    lpt_take();
    check(lpt_sysex == 0u && lpt_lights == 0u, "launchpad: nothing sent in its first 500 ms (it settles after plugging in)");
    lpt_steps(500);
    lpt_take();
    check(lpt_sysex == 3u && lpt_first[0] == 0xF0 && lpt_first[1] == 0x00 && lpt_first[2] == 0x20 && lpt_first[3] == 0x29 && lpt_first[5] == 0x0C &&
          lpt_first[6] == 0x0E && lpt_first[7] == 0x01 && lpt_lights == 0u,
          "launchpad: Programmer mode (F0 00 20 29 02 0C 0E 01 F7: three SysEx packets), no light before it answers");
    lp_in(0x04u | 0xF0u << 8 | 0x00u << 16 | 0x20u << 24);   /* its answer: F0 00 20 29 02 0C 0E 01 F7 */
    lp_in(0x04u | 0x29u << 8 | 0x02u << 16 | 0x0Cu << 24);
    lp_in(0x07u | 0x0Eu << 8 | 0x01u << 16 | 0xF7u << 24);
    lpt_steps(20);
    lpt_take();
    check(lpt_sysex >= 1u && lpt_lights == 0u, "launchpad: its answer: the setup SysEx, still no light (the settle)");
    lpt_steps(600);
    lpt_take();
    check(lpt_lights >= 16u, "launchpad: after the settle, the lights (Note mode: the pads in the scale's colours)");

    /* a pad plays the selected track (Note mode, the app's track 0 = T1), its release ends the note */
    lpt_pad(0, 0, 100);
    v14_blocks(2);
    check(lu.nheld == 1u && lu.held[0].trk == 0u && v14_gates() >= 1u, "launchpad: a pad down: a note on T1, held, sounding");
    lpt_pad(0, 0, 0);
    v14_blocks(40);
    check(lu.nheld == 0u && v14_gates() == 0u, "launchpad: the pad up: the note ends");

    /* a lane track: a pad is that lane's hit whatever its pitch */
    lp.app.n.track = LU_LANE0 + 2u;
    lpt_pad(0, 2, 90);   /* (lane 3's pad of the drum quadrant, which Note mode shows on the drum track: only the lanes are pads there) */
    check(lu.nheld == 1u && lu.held[0].trk == TRK_DRUM && lu.held[0].note == 2u, "launchpad: on jank track 6 (lane 2) a pad hits the drum track's lane 2");
    lpt_pad(0, 2, 0);
    lpt_pad(1, 5, 90);   /* (any other pad of Note mode on the drum track is dark and silent: the User 2026-11-29, only the yellow pads) */
    check(lu.nheld == 0u, "launchpad: Note mode on the drum track: a pad outside the lanes plays nothing");
    lpt_pad(1, 5, 0);
    lp.app.n.track = TRK_DRUM;                       /* the drum track as a whole: a note plays the lane whose instrument it is */
    lp_act(&(struct jlapp_act){JLAPP_ACT_NOTE_ON, TRK_DRUM, (uint8_t)LANE_NOTE_OF(1), 100, 0, 0, 0});
    check(lu.nheld == 1u && lu.held[0].note == 1u, "launchpad: on jank track 3 a note hits the lane of its instrument (lane 1's note)");
    lp_act(&(struct jlapp_act){JLAPP_ACT_NOTE_OFF, TRK_DRUM, (uint8_t)LANE_NOTE_OF(1), 0, 0, 0, 0});
    lp.app.n.track = 0;

    /* the lights follow what the FM-1 plays: a step of T2 played comes back as a pushed note */
    trk[1].step[2] = (step_t){{64}, 1, ST_NOTE, 0, 90, 0, 0, {0}};
    transport_req = 1;
    for (i = 0; i < 2u * FS / CTL && !lp.app.recent[0].used; i++) {
        v14_blocks(1);
        if (!(i & 15u)) {
            fm1_ms += 16u * CTL * 1000u / FS;
            lp_step(fm1_ms);
        }
    }
    {
        int seen = 0;
        for (i = 0; i < JLAPP_RECENT; i++)
            seen |= lp.app.recent[i].used && lp.app.recent[i].track == 1u && lp.app.recent[i].note == 64u;
        check(seen && lp.app.transport, "launchpad: T2's step played (note 64) reaches the app's lights; the transport's light is on");
    }
    transport_req = 2;
    v14_blocks(4);
    memset(&trk[1].step[2], 0, sizeof trk[1].step[2]);

    /* the mixer's acts: a lane's pan and VOL, the mutes over the 4 tracks and the lanes */
    lp_act(&(struct jlapp_act){JLAPP_ACT_MIX, LU_LANE0 + 1u, 0, 100, 0, JDL_MIX_PAN, 0});
    check(dlm_pan[1] == 36, "launchpad: a lane track's PAN fader: the lane's pan (100 is +36)");
#if FELUCCA_DRUM_EDIT
    lp_act(&(struct jlapp_act){JLAPP_ACT_MIX, LU_LANE0 + 1u, 0, 127, 0, JDL_MIX_VOL, 0});
    check(dl.ofs[1][DE_LEVEL] == LU_DB_MAX && lu_mix_get(LU_LANE0 + 1u, JDL_MIX_VOL) == 127u, "launchpad: a lane track's VOL: its LEVEL edit (127 is +6 dB)");
    dl.ofs[1][DE_LEVEL] = 0;
#endif
    lp_act(&(struct jlapp_act){JLAPP_ACT_MUTE, 0, (uint8_t)(1u << 1 | 1u << (LU_LANE0 + 3u)), 0, 0, 0, 0});
    check(trk[1].p[P_MUTE] && !trk[0].p[P_MUTE] && dlm_muted(3) && !dlm_muted(2), "launchpad: MUTE's mask: T2 and lane 3 muted, the rest not");
    lp_act(&(struct jlapp_act){JLAPP_ACT_MUTE, 0, 0, 0, 0, 0, 0});
    dlm_pan[1] = 0;

    /* the loop selector v2 (jank's step modes, 2026-11-29): the FM-1 loops a range of STEPS for each track (seq.c trk_loop) and can lengthen a clip up to NSTEP, the pads show it back */
    check(lp.app.loop_ok && lp.app.loop_per_track && lp.app.loop_extend && lp.app.loop_max == NSTEP && NSTEP == 64, "launchpad: the FM-1 loops steps, a loop for each track, and lengthens a clip up to 64 steps");
    for (i = 0; i < NPART; i++)
        trk[i].p[P_SLEN] = 64;
    {
        struct jdl_page pg;
        lp_act(&(struct jlapp_act){JLAPP_ACT_LOOP, 0, 16, 32, 0, 1, 0});         /* T1: steps 16..47, its own (op 1) */
        check(trk[0].lp_start == 16u && trk[0].lp_len == 32u && trk[1].lp_len == 0u, "launchpad: a LOOP act (steps 16..47, op 1) loops that track only");
        check(lu_page(0, 1, &pg) && pg.loop_start == 16u && pg.loop_len == 32u && pg.pages == 4u, "launchpad: its STEPS page reports the loop in steps (16, 32)");
        check(lu_page(1, 0, &pg) && pg.loop_len == 0u && pg.loop_start == 0u, "launchpad: another track reports no loop");
        lp_act(&(struct jlapp_act){JLAPP_ACT_LOOP, 0, 8, 8, 0, 1, 0});           /* one block of 8, on any step */
        check(trk[0].lp_start == 8u && trk[0].lp_len == 8u, "launchpad: a loop of one block (8 steps from step 8)");
        trk[TRK_DRUM].p[P_SLEN] = 64;
        lp_act(&(struct jlapp_act){JLAPP_ACT_LOOP, LU_LANE0 + 1u, 48, 16, 0, 1, 0});   /* a lane track: the drum track's loop */
        check(trk[TRK_DRUM].lp_start == 48u && trk[TRK_DRUM].lp_len == 16u && lu_page(LU_LANE0 + 1u, 3, &pg) && pg.loop_start == 48u && pg.loop_len == 16u,
              "launchpad: a lane's loop is the drum track's (steps 48..63), and its pages say so");
        lp_act(&(struct jlapp_act){JLAPP_ACT_LOOP, 0, 0, 0, 0, 1, 0});
        check(trk[0].lp_len == 0u && trk[TRK_DRUM].lp_len == 16u, "launchpad: a LOOP act with length 0 puts the track back to the whole pattern");
        lp_act(&(struct jlapp_act){JLAPP_ACT_LOOP, 0, 8, 24, 0, 0, 0});          /* op 0: the whole pattern's: every track */
        check(trk[0].lp_start == 8u && trk[1].lp_start == 8u && trk[2].lp_len == 24u && trk[3].lp_len == 24u,
              "launchpad: a LOOP act for the whole pattern (op 0) loops every track");
        lp_act(&(struct jlapp_act){JLAPP_ACT_LOOP, 0, 0, 64, 0, 1, 0});          /* all of the pattern: no loop */
        lp_act(&(struct jlapp_act){JLAPP_ACT_LOOP, 0, 100, 8, 0, 1, 0});         /* past the pattern: nothing changes */
        check(trk[0].lp_len == 0u && trk[1].lp_len == 24u, "launchpad: all the pattern's steps clear the loop; a start past the length changes nothing");
        for (i = 0; i < NTRK; i++)
            trk[i].lp_len = 0;
        /* the extension: LEN first, the new steps empty, then the loop */
        trk[0].p[P_SLEN] = 16;
        for (i = 0; i < NSTEP; i++)
            trk[0].step[i].n = 1, trk[0].step[i].time = ST_NOTE;
        lp_act(&(struct jlapp_act){JLAPP_ACT_LOOP, 0, 16, 16, 0, 1, 32});        /* steps 16..31 of a clip that becomes 32 */
        check(trk[0].p[P_SLEN] == 32 && trk[0].lp_start == 16u && trk[0].lp_len == 16u, "launchpad: a LOOP act with len 32 lengthens the track to 32 steps, then loops 16..31");
        check(trk[0].step[15].n == 1u && trk[0].step[16].n == 0u && trk[0].step[31].n == 0u && trk[0].step[32].n == 1u, "launchpad: the new steps (16..31) are empty, the others as they were");
        check(lu_page(0, 1, &pg) && pg.pages == 2u && pg.length == 32u && pg.loop_start == 16u, "launchpad: its STEPS page now has 2 pages of a 32-step clip");
        lp_act(&(struct jlapp_act){JLAPP_ACT_LOOP, 0, 0, 0, 0, 1, 64});          /* the longest the FM-1 has: 64, no loop */
        check(trk[0].p[P_SLEN] == 64 && trk[0].lp_len == 0u, "launchpad: LEN 64 (the longest), no loop");
        lp_act(&(struct jlapp_act){JLAPP_ACT_LOOP, 0, 0, 0, 0, 1, 72});          /* past NSTEP: refused */
        check(trk[0].p[P_SLEN] == 64, "launchpad: a length past the FM-1's 64 steps changes nothing");
        trk[1].p[P_SLEN] = 16;
        lp_act(&(struct jlapp_act){JLAPP_ACT_LOOP, 0, 0, 0, 0, 0, 24});          /* op 0: every track whose clip is shorter than 24 */
        check(trk[1].p[P_SLEN] == 24 && trk[0].p[P_SLEN] == 64, "launchpad: the whole pattern's extension (op 0) lengthens the shorter tracks and leaves the longer");
        for (i = 0; i < NTRK; i++)
            trk[i].lp_len = 0;
    }
    for (i = 0; i < NPART; i++)
        trk[i].p[P_SLEN] = 16;
    trk[TRK_DRUM].p[P_SLEN] = 16;

    /* the parts and lanes layout (the User 2026-11-29): the drum step mode's quadrant is the parts (top row) and the lanes (the kick bottom left); Note mode has 4 tracks; the Record button */
    {
        struct jlx_frame f;
        uint32_t k;
        check(lp.app.lanes == 1 && JLN_LANES == DRUM_LANES && JLN_LANE0 == LU_LANE0, "launchpad: the parts and lanes layout is on");
        lp.app.n.track = 0;
        lpt_cc(97, 127);                             /* Custom: the step mode of the track (a part: melodic); again: nothing changes (the User 2026-11-29: no tapping Custom) */
        lpt_cc(97, 0);
        lpt_cc(97, 127);
        lpt_cc(97, 0);
        check(lp.app.mode == JLAPP_MODE_STEP && lp.app.step_kind == JLST_MELODIC, "launchpad: Custom twice: the step mode stays the part's, melodic");
        lp.app.n.track = TRK_DRUM;                   /* the drum track: the drum step mode by itself */
        song.sel = TRK_DRUM;
        lpt_steps(30);
        check(lp.app.mode == JLAPP_MODE_STEP && lp.app.step_kind == JLST_DRUM, "launchpad: the step mode follows the track: the drum track is the drum step mode");
        lp.app.n.track = 0;
        song.sel = 0;
        lpt_steps(30);
        check(lp.app.step_kind == JLST_MELODIC, "launchpad: ... and a part the melodic one");
        lp.app.n.track = TRK_DRUM;
        song.sel = TRK_DRUM;
        lpt_steps(30);
        lpt_pad(3, 1, 100);                          /* (the quadrant's top row: no part pads, the User 2026-11-29) */
        lpt_pad(3, 1, 0);
        check(lp.app.n.track == TRK_DRUM && song.sel == TRK_DRUM && lu.nheld == 0u, "launchpad: the drum step quadrant's top row has no part pads: a press there does nothing");
        for (k = 0; k < DRUM_LANES; k++) {           /* lane k: x k % 4, y k / 4 (the kick bottom left) */
            lpt_pad(k / 4u, k % 4u, 100);
            v14_blocks(2);
            check(lp.app.n.track == LU_LANE0 + k && song.sel == TRK_DRUM && lu.nheld == 1u && lu.held[0].trk == TRK_DRUM && lu.held[0].note == k,
                  "launchpad: a lane pad selects that lane and hits it (the kick bottom left, then left to right and upward)");
            lpt_pad(k / 4u, k % 4u, 0);
            v14_blocks(40);
            check(lu.nheld == 0u, "launchpad: the lane pad up: the hit's note ends");
        }
        lpt_pad(2, 2, 100);                          /* the two spare pads of the third lane row */
        lpt_pad(3, 3, 100);
        check(lp.app.n.track == LU_LANE0 + DRUM_LANES - 1u && lu.nheld == 0u, "launchpad: a spare pad does nothing");
        lpt_cc(93, 127);                             /* left: Note's track arrows: from a lane they step from the drum track */
        lpt_cc(93, 0);
        check(lp.app.n.track == 2u && song.sel == 2u, "launchpad: left from a lane: the part before the drum track");
        lpt_cc(94, 127);
        lpt_cc(94, 0);
        lpt_cc(94, 127);                             /* right twice: the drum track, then no further */
        lpt_cc(94, 0);
        check(lp.app.n.track == TRK_DRUM && song.sel == TRK_DRUM, "launchpad: right stops at the drum track (4 tracks)");

        /* the Record button (scene 8): the FM-1's own REC arm; its light is the FM-1's state */
        lpt_cc(96, 127);                             /* a tap on Note: back to Note mode */
        lpt_cc(96, 0);
        /* Note mode on the drum track (the User 2026-11-29): the lower-left 4x4 is the drum step mode's quadrant: a lane pad hits the lane without selecting it, a part pad selects the part, a spare pad nothing */
        check(lp.app.mode == JLAPP_MODE_NOTE && lp.app.n.track == TRK_DRUM, "launchpad: Note mode on the drum track");
        jlapp_frame(&lp.app, &f);
        {
            uint32_t lit = 0, yellow = 0;
            for (k = 0; k < 64u; k++) {
                lit += f.led[JLX_PAD0 + k].color != 0;
                yellow += f.led[JLX_PAD0 + k].color == JLST_COLOR_TRACK_IDLE;
            }
            check(f.led[JLX_PAD0 + 3u * 8u].color == 0 && f.led[JLX_PAD0].color == JLST_COLOR_TRACK_IDLE && f.led[JLX_PAD0 + 2u * 8u + 2u].color == 0 && lit == 10u && yellow == 10u,
                  "launchpad: Note mode on the drum track: only the 10 yellow lanes are lit, every other pad of the 64 dark");
        }
        lpt_pad(1, 2, 100);                          /* lane 7 (x 2, y 1) */
        v14_blocks(2);
        check(lp.app.n.track == TRK_DRUM && song.sel == TRK_DRUM && lu.nheld == 1u && lu.held[0].trk == TRK_DRUM && lu.held[0].note == 6u, "launchpad: Note mode: a lane pad hits the lane (not selected)");
        lpt_pad(1, 2, 0);
        v14_blocks(40);
        check(lu.nheld == 0u, "launchpad: Note mode: the lane pad up: the hit ends");
        lpt_pad(2, 3, 100);                          /* a spare pad */
        lpt_pad(2, 3, 0);
        check(lu.nheld == 0u && lp.app.n.track == TRK_DRUM, "launchpad: Note mode: a spare pad of the 4x4 does nothing");
        lpt_pad(3, 0, 100);                          /* (no part pad) */
        lpt_pad(3, 0, 0);
        check(lp.app.n.track == TRK_DRUM && song.sel == TRK_DRUM && lu.nheld == 0u, "launchpad: Note mode: the dark pad where P1 was does nothing");
        for (k = 0; k < 3u; k++) {                   /* left, three times: the parts' way from the drum track: P3, P2, P1 */
            lpt_cc(93, 127);
            lpt_cc(93, 0);
        }
        check(lp.app.n.track == 0u && song.sel == 0u, "launchpad: Note mode: left three times chooses P1 (the way to a part)");
        lpt_cc(94, 127);                             /* right: P2, P3, the drum track again */
        lpt_cc(94, 0);
        lpt_cc(94, 127);
        lpt_cc(94, 0);
        lpt_cc(94, 127);
        lpt_cc(94, 0);
        check(lp.app.n.track == TRK_DRUM, "launchpad: Note mode: the arrows are back on the drum track");
        transport_req = 2;
        v14_blocks(4);
        song.rec = 0;
        rec_wait = 0;
        lpt_steps(1100);
        jlapp_frame(&lp.app, &f);
        check(f.led[JLX_SIDE0 + JLAPP_SIDE_RECORD].color == JLAPP_RED_THIRD, "launchpad: Record is dim red while nothing is armed");
        lpt_cc(19, 127);                             /* scene 8 */
        lpt_cc(19, 0);
        check(rec_wait == 1u && song.rec == 0u && !strcmp(lpt_said, "RECORD ON"), "launchpad: Record stopped: armed (rec_wait), as the REC key does");
        lpt_steps(20);
        jlapp_frame(&lp.app, &f);
        check(f.led[JLX_SIDE0 + JLAPP_SIDE_RECORD].color == JLAPP_RED, "launchpad: Record is lit RED when armed");
        lpt_steps(1100);
        jlapp_frame(&lp.app, &f);
        check(f.led[JLX_SIDE0 + JLAPP_SIDE_RECORD].color == JLAPP_RED && rec_wait == 1u, "launchpad: the light follows the FM-1's own state (armed): still RED after the hold");
        lpt_cc(19, 127);
        lpt_cc(19, 0);
        check(rec_wait == 0u && song.rec == 0u, "launchpad: Record again: disarmed");
        lpt_steps(1100);
        jlapp_frame(&lp.app, &f);
        check(f.led[JLX_SIDE0 + JLAPP_SIDE_RECORD].color == JLAPP_RED_THIRD, "launchpad: dim red again");
        rec_wait = 1;                                /* armed by the panel's REC key: the light follows */
        lpt_steps(30);
        jlapp_frame(&lp.app, &f);
        check(f.led[JLX_SIDE0 + JLAPP_SIDE_RECORD].color == JLAPP_RED, "launchpad: armed from the panel: the button is lit");
        rec_wait = 0;
        song.rec = 1u << TRK_DRUM;                   /* recording */
        lpt_steps(30);
        jlapp_frame(&lp.app, &f);
        check(f.led[JLX_SIDE0 + JLAPP_SIDE_RECORD].color == JLAPP_RED, "launchpad: recording: the button is lit");
        lpt_cc(19, 127);                             /* a press while recording: off */
        lpt_cc(19, 0);
        check(song.rec == 0u && rec_wait == 0u, "launchpad: Record while recording: the take ends");
        lpt_steps(1100);

        /* the drum pads record a hit: armed and stopped, the first lane pad starts the take and its hit lands on step 1 (the way a MIDI key's does) */
        lpt_cc(97, 127);
        lpt_cc(97, 0);
        check(lp.app.mode == JLAPP_MODE_STEP, "launchpad: Custom: a step mode again");
        memset(trk[TRK_DRUM].dstep, 0, sizeof trk[TRK_DRUM].dstep);
        lpt_cc(19, 127);
        lpt_cc(19, 0);
        check(rec_wait == 1u, "launchpad: armed in a step mode (the same button on every page)");
        lpt_pad(0, 0, 100);                          /* lane 1 (the kick): the hit starts the transport and is recorded */
        for (k = 0; k < 20u && !song.playing; k++)
            v14_blocks(2);
        v14_blocks(8);
        lpt_pad(0, 0, 0);
        v14_blocks(40);
        check(song.playing && song.rec == (1u << TRK_DRUM) && rec_wait == 0u && dstep_mask(&trk[TRK_DRUM].dstep[0]) & 1u, "launchpad: Record armed, a lane pad: the take starts and the hit is recorded on step 1");
        lpt_steps(30);
        jlapp_frame(&lp.app, &f);
        check(f.led[JLX_SIDE0 + JLAPP_SIDE_RECORD].color == JLAPP_RED, "launchpad: recording: lit");
        lpt_pad(1, 1, 100);                          /* running and recording: a lane pad plays (to be recorded) */
        v14_blocks(2);
        check(lu.nheld == 1u && lu.held[0].note == 5u, "launchpad: while recording the lane pads play with the transport running");
        lpt_pad(1, 1, 0);
        v14_blocks(40);
        lpt_cc(19, 127);
        lpt_cc(19, 0);
        check(song.rec == 0u, "launchpad: off");
        lpt_pad(1, 1, 100);                          /* running, not recording: a lane pad only selects (as the drum pads do) */
        v14_blocks(2);
        check(lu.nheld == 0u, "launchpad: running and not recording the lane pads do not play");
        lpt_pad(1, 1, 0);
        transport_req = 2;
        v14_blocks(4);
        memset(trk[TRK_DRUM].dstep, 0, sizeof trk[TRK_DRUM].dstep);
        song.rec = 0;
        rec_wait = 0;
        lpt_cc(96, 127);
        lpt_cc(96, 0);
        lp.app.n.track = 0;
        song.sel = 0;
        lpt_steps(1100);
    }

    lpt_loop_tests();
    lpt_view_tests();
    lpt_delete_undo_tests();
    lpt_chord_tests();
    lpt_grid_mute_solo_tests();
    lpt_rechold_tests();
    lat_tests();
#if FELUCCA_LAUNCHPAD_DN2
    lpt_switch_tests();
    lpt_link_mode_tests();
#endif
    /* detach: what the pads held ends, nothing more goes out */
    lpt_pad(2, 2, 100);
    lp_detach();
    v14_blocks(40);
    lpt_steps(50);
    lpt_take();
    check(lu.nheld == 0u && v14_gates() == 0u && lpt_sysex + lpt_lights == 0u && !lv_tap_q.on,
          "launchpad: unplugged: its notes end, the tap stops, nothing is sent");
    lpt_models_tests();
}
