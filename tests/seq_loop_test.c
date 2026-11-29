/* SPDX-License-Identifier: GPL-3.0-only */
/* The per-track loop (firmware/src/seq/seq.c trk_loop / trk_idx / trk_next; the Launchpad's block selector sets it, in steps, runtime only):
 *   helper   the step a grid step plays, the step after one, the pass top, the range: whole, a block, blocks, a range cut by the
 *            length, a loop past the end, a loop on any step
 *   whole    no loop: the steps in pattern order, as they always were; the pass count goes up at step 0
 *   edge     a loop of steps 16..47 of 64: the steps 16..47 in order, 47 -> 16, never one outside; the pass count at the top
 *   cut      a loop cut by a short pattern (LEN 24, steps 16..): 16..23
 *   ahead    the lookahead at the edge: a note on the loop's last step does not hold into the TIE the pattern has after it
 *   micro    (MICRO) nudges on the loop's top, last and middle steps: every step once, in order, across the edge
 *   length   LEN under the loop's first step: the loop is gone at the next step; LEN cutting its end: clamped; LEN longer again: the loop is as set
 *   extend   trk_lengthen: the pattern gets longer, the new steps empty (even over old data), never past NSTEP, a loop kept
 *   record   a note played just before the loop's end goes into the loop's top, not into the step after the loop
 *   set      trk_loop_steps: a range, past the length cut, the whole pattern or length 0 clears, an old one replaced, a first past the length ignored
 * Run by tests/run_tests.sh. Exit status: the number of failed checks. */
#define main hostsim_main
#include "hostsim.c"
#undef main
#include <assert.h>

static uint64_t blk;
static void run_block(void)
{
    int32_t out[CTL * 2];
    mix_block(out, CTL);
    blk++;
}
static void reset(uint32_t bpm)
{
    uint32_t i;
    host_tracks_init();
    for (i = 0; i < NTRK; i++)
        steps_clear(&trk[i]);
    memset(&drums, 0, sizeof drums);
    drums_set = -2;
    blk = 0;
    song.g[G_BPM] = (int16_t)bpm;
    song.rec = 0;
    rec_wait = 0;
    fm1_in.notes = fm1_in.buttons = 0;
    kb_prev = 0;
    for (i = 0; i < NTRK; i++) {
        trk[i].lp_len = trk[i].lp_start = 0;
        trk[i].seq_abs = SEQ_NONE, trk[i].seq_idx = 0, trk[i].seq_hold = 0, trk[i].seq_n = 0;
#if FELUCCA_MICRO
        memset(auto_nudge[i], 0, sizeof auto_nudge[i]);
#endif
    }
    trk[0].p[P_SDIV] = DUR_DEF_16;
    trk[0].p[P_SLEN] = 64;
}
static int fails;
static void check(int ok, const char *what)
{
    printf("seq_loop: %-86s %s\n", what, ok ? "ok" : "FAIL");
    fails += !ok;
}
static void note_at(track_t *t, uint32_t i, uint32_t note, uint32_t time)
{
    memset(&t->step[i], 0, sizeof t->step[i]);
    t->step[i].time = (uint8_t)time;
    if (time == ST_NOTE) {
        t->step[i].n = 1;
        t->step[i].note[0] = (uint8_t)note;
        t->step[i].vel = 100;
    }
}

/* the steps track 0 plays, in order, one entry each time it enters a new grid step (seq_idx after the block) */
#define TRACE_MAX 4096u
static uint16_t tr[TRACE_MAX];
static uint32_t ntr;
static uint32_t pass0;
static void play_trace(uint32_t steps)
{
    uint32_t last = SEQ_NONE;
    ntr = 0;
    transport_req = 1;
    pass0 = trk[0].pass;
    while (ntr < steps && blk < 200000u) {
        run_block();
        if (trk[0].seq_abs != last && trk[0].seq_abs != SEQ_NONE) {
            last = trk[0].seq_abs;
            if (ntr < TRACE_MAX)
                tr[ntr++] = trk[0].seq_idx;
        }
    }
    transport_req = 2;
    run_block();
    run_block();
}
static int trace_is(uint32_t lo, uint32_t n)       /* the trace is lo, lo + 1 .. lo + n - 1, lo, ... from its first entry's place */
{
    uint32_t i, first = tr[0];
    if (first < lo || first >= lo + n)
        return 0;
    for (i = 0; i < ntr; i++)
        if (tr[i] != lo + (first - lo + i) % n)
            return 0;
    return 1;
}

static void t_helper(void)
{
    track_t *t = &trk[0];
    uint32_t n, a, ok = 1;
    reset(120);
    check(trk_loop(t, &n) == 0u && n == 64u && trk_top(t) == 0u && trk_loop_range(t, &a) == 0u, "no loop: the whole pattern (0, 64), range 0");
    for (a = 0; a < 200u; a++)
        ok &= trk_idx(t, a) == a % 64u && trk_next(t, a % 64u) == (a + 1u) % 64u;
    check(ok, "no loop: step = abs mod LEN, the next step wraps at LEN");
    t->p[P_SLEN] = 40;
    check(trk_next(t, 39u) == 0u && trk_next(t, 50u) == 11u, "no loop: the next step as ever, even from a step past a shortened LEN");
    t->p[P_SLEN] = 64;
    trk_loop_steps(t, 16, 32);
    check(trk_loop(t, &n) == 16u && n == 32u && trk_top(t) == 16u && trk_loop_range(t, &a) == 32u && a == 16u, "steps 16..47: from step 16, 32 steps, the top is 16, the range says so");
    for (a = 0, ok = 1; a < 200u; a++) {
        uint32_t i = trk_idx(t, a);
        ok &= i >= 16u && i < 48u && i == 16u + a % 32u;
    }
    check(ok, "steps 16..47: every grid step plays a step of the loop, in its phase");
    check(trk_next(t, 16u) == 17u && trk_next(t, 46u) == 47u && trk_next(t, 47u) == 16u && trk_next(t, 5u) == 16u && trk_next(t, 60u) == 16u,
          "steps 16..47: the next step goes on inside, 47 -> 16, from outside it is the top");
    trk_loop_steps(t, 48, 16);
    check(trk_loop(t, &n) == 48u && n == 16u && trk_loop_range(t, &a) == 16u && a == 48u, "steps 48..63: a block pair at the end");
    t->p[P_SLEN] = 24;
    trk_loop_steps(t, 16, 16);
    check(trk_loop(t, &n) == 16u && n == 8u && trk_idx(t, 7u) == 23u && trk_idx(t, 8u) == 16u,
          "steps 16..31 of LEN 24: cut to 16..23");
    t->lp_start = 32, t->lp_len = 16;
    check(trk_loop(t, &n) == 0u && n == 24u && trk_loop_range(t, &a) == 0u, "a loop past the length: no loop (the whole pattern), range 0");
    t->p[P_SLEN] = 64;
}

static void t_set(void)
{
    track_t *t = &trk[0];
    uint32_t n, a;
    reset(120);
    trk_loop_steps(t, 8, 24);
    check(t->lp_start == 8u && t->lp_len == 24u, "a loop on any step: 24 steps from step 8 (blocks of 8)");
    trk_loop_steps(t, 5, 7);
    check(t->lp_start == 5u && t->lp_len == 7u && trk_loop(t, &n) == 5u && n == 7u && trk_idx(t, 0u) == 5u && trk_idx(t, 6u) == 11u && trk_idx(t, 7u) == 5u,
          "step granularity: 7 steps from step 5 play 5..11");
    trk_loop_steps(t, 32, 128);
    check(t->lp_start == 32u && t->lp_len == 32u, "a loop past the length is cut to it (32 + 128 of 64 = 32 steps)");
    trk_loop_steps(t, 112, 32);
    check(t->lp_start == 32u && t->lp_len == 32u, "a first step past the length changes nothing");
    trk_loop_steps(t, 0, 64);
    check(t->lp_len == 0u, "all the pattern's steps: no loop");
    trk_loop_steps(t, 8, 8);
    trk_loop_steps(t, 0, 0);
    check(t->lp_len == 0u, "length 0 (jank's no loop): the whole pattern");
    trk_loop_steps(t, 0, 99);
    check(t->lp_len == 0u, "a range from step 0 past the length is all of it: no loop");
    t->p[P_SLEN] = 16;
    trk_loop_steps(t, 0, 16);
    check(t->lp_len == 0u, "a 16-step pattern: steps 0..15 are all of it, no loop");
    trk_loop_steps(t, 8, 8);
    check(t->lp_start == 8u && t->lp_len == 8u && trk_loop_range(t, &a) == 8u && a == 8u, "a 16-step pattern: its second block is a loop of 8");
    t->p[P_SLEN] = 64;
}

static void t_extend(void)
{
    track_t *t = &trk[0];
    uint32_t i, ok = 1;
    reset(120);
    t->p[P_SLEN] = 16;
    for (i = 0; i < NSTEP; i++)                       /* old data past the length (the steps stay when LEN shrinks) */
        note_at(t, i, 60, ST_NOTE);
    trk_lengthen(t, 40);
    check(t->p[P_SLEN] == 40, "trk_lengthen 16 -> 40: LEN is 40");
    for (i = 0; i < 16; i++)
        ok &= t->step[i].n == 1u;
    check(ok, "... the existing steps are as they were");
    for (i = 16, ok = 1; i < 40; i++)
        ok &= t->step[i].n == 0u && t->step[i].time == ST_REST;
    check(ok, "... the new steps (16..39) are empty rests, even over old data");
    check(t->step[40].n == 1u, "... the steps past the new length are untouched");
    trk_lengthen(t, 24);
    check(t->p[P_SLEN] == 40, "a shorter length is no extension: nothing changes");
    trk_lengthen(t, NSTEP + 8u);
    check(t->p[P_SLEN] == 40, "past NSTEP (64): refused, nothing changes");
    trk_lengthen(t, NSTEP);
    check(t->p[P_SLEN] == (int16_t)NSTEP, "up to NSTEP (64) goes");
    reset(120);
    t->p[P_SLEN] = 16;
    trk_loop_steps(t, 8, 8);
    trk_lengthen(t, 32);
    check(t->lp_start == 8u && t->lp_len == 8u, "a loop is kept by an extension");
    {   /* the drum track: the new steps hold no hits */
        track_t *d = &trk[TRK_DRUM];
        uint32_t l;
        d->p[P_SLEN] = 16;
        for (l = 0; l < DRUM_LANES; l++)
            dstep_set(&d->dstep[20], l, LV_NORM, 0);
        trk_lengthen(d, 24);
        check(d->p[P_SLEN] == 24 && dstep_mask(&d->dstep[20]) == 0u, "the drum track: new steps hold no hits");
    }
}

static void t_whole(void)
{
    reset(240);
    note_at(&trk[0], 0, 60, ST_NOTE);
    play_trace(200);
    check(trace_is(0, 64) && tr[0] == 0u, "no loop: 200 steps of LEN 64 come in pattern order from step 0");
    check(trk[0].pass - pass0 >= 3u, "no loop: the pass count goes up at step 0 (3 passes in 200 steps)");
}

static void t_edge(void)
{
    reset(240);
    trk_loop_steps(&trk[0], 16, 32);
    note_at(&trk[0], 16, 60, ST_NOTE);
    play_trace(200);
    check(trace_is(16, 32) && tr[0] == 16u, "steps 16..47 of 64: the steps 16..47 in order, 47 -> 16, from the top, none outside (200 steps)");
    check(trk[0].pass - pass0 >= 6u, "steps 16..47: the pass count goes up on the loop's top (6 loops in 200 steps)");
    reset(240);
    trk[0].p[P_SLEN] = 24;
    trk_loop_steps(&trk[0], 16, 16);
    play_trace(60);
    check(trace_is(16, 8) && tr[0] == 16u, "LEN 24, a loop from 16: 16..23, 23 -> 16 (60 steps)");
    reset(240);
    trk_loop_steps(&trk[0], 48, 16);
    trk[1].p[P_SLEN] = 64;
    trk_loop_steps(&trk[1], 0, 16);
    check(trk[1].lp_len == 16u && trk[0].lp_start == 48u, "a loop is a track's own: setting T2's leaves T1's");
}

static void t_ahead(void)
{
    track_t *t = &trk[0];
    uint32_t i, held_loop, held_whole;
    /* a note on step 47, a TIE on 48, a rest on 16: the pattern holds the note into the TIE; the loop's next step is 16 */
    reset(240);
    note_at(t, 47, 60, ST_NOTE);
    note_at(t, 48, 0, ST_TIE);
    trk_loop_steps(t, 16, 32);
    transport_req = 1;
    for (i = 0; i < 100000u && !(t->seq_abs != SEQ_NONE && t->seq_idx == 47u); i++)
        run_block();
    held_loop = t->seq_hold;
    transport_req = 2;
    run_block();
    reset(240);
    note_at(t, 47, 60, ST_NOTE);
    note_at(t, 48, 0, ST_TIE);
    transport_req = 1;
    for (i = 0; i < 100000u && !(t->seq_abs != SEQ_NONE && t->seq_idx == 47u); i++)
        run_block();
    held_whole = t->seq_hold;
    transport_req = 2;
    run_block();
    check(held_whole == 1u, "no loop: a note on 47 is held into the TIE on 48 (the lookahead, as ever)");
    check(held_loop == 0u, "steps 16..47: a note on 47 is not held into 48, the loop's next step is 16");
}

#if FELUCCA_MICRO
static void t_micro(void)
{
    reset(240);
    trk_loop_steps(&trk[0], 16, 32);
    note_at(&trk[0], 16, 60, ST_NOTE);
    note_at(&trk[0], 47, 62, ST_NOTE);
    auto_nudge[0][16] = -20;                          /* the top early: it fires in the step before it, the loop's last */
    auto_nudge[0][47] = 24;                           /* the last late */
    auto_nudge[0][30] = -10;
    auto_nudge[0][17] = 12;
    play_trace(200);
    check(trace_is(16, 32) && tr[0] >= 16u, "MICRO: nudges on the loop's top, last and middle steps: each step once, in order, across the edge (200 steps)");
}
#endif

static void t_length(void)
{
    track_t *t = &trk[0];
    uint32_t i, n;
    reset(240);
    trk_loop_steps(t, 32, 32);
    transport_req = 1;
    for (i = 0; i < 40000u && !(t->seq_abs != SEQ_NONE && t->seq_idx >= 32u); i++)
        run_block();
    t->p[P_SLEN] = 32;                                /* LEN under the loop's first step */
    for (i = 0; i < 40000u && t->lp_len; i++)
        run_block();
    check(!t->lp_len && trk_loop(t, &n) == 0u && n == 32u, "LEN 32 under a loop on steps 32..63: the loop is gone at the next step, the pattern plays whole");
    for (i = 0; i < 40000u && t->seq_idx >= 32u; i++)
        run_block();
    check(t->seq_idx < 32u, "... and the step is inside the new length");
    transport_req = 2;
    run_block();
    reset(240);
    trk_loop_steps(t, 16, 48);
    t->p[P_SLEN] = 40;                                /* the end cut: steps 16..63 of 40 = steps 16..39 */
    check(trk_loop(t, &n) == 16u && n == 24u, "LEN 40 over steps 16..63: clamped to steps 16..39 (24 steps)");
    play_trace(100);
    check(trace_is(16, 24), "... and it plays 16..39 in order (100 steps)");
    t->p[P_SLEN] = 64;
    check(trk_loop(t, &n) == 16u && n == 48u, "LEN back to 64: the loop is steps 16..63 again (the range stays as it was set)");
}

static void t_record(void)
{
    track_t *t = &trk[0];
    uint32_t i, later = 0, abs = 0, idx;
    reset(60);                                        /* slow: many blocks in a step */
    t->p[P_VOICE] = V_POLY;
    trk_loop_steps(t, 16, 32);
    song.rec = 1u;
    transport_req = 1;
    for (i = 0; i < 400000u && !(t->seq_abs != SEQ_NONE && t->seq_idx == 47u); i++)
        run_block();
    for (i = 0; i < 400000u; i++) {                   /* on to the second half of step 47: the note belongs to the next step */
        abs = rec_target(t, &later);
        if (later)
            break;
        run_block();
    }
    idx = trk_idx(t, abs);
    check(later && idx == 16u, "a note played in the second half of the loop's last step is aimed at the loop's top (16)");
    rec_note(t, 64, 100, 0, 0);
    check(t->step[16].time == ST_NOTE && t->step[16].n == 1u && t->step[16].note[0] == 64u && !t->step[48].n,
          "... and recorded there, nothing in step 48");
    song.rec = 0;
    transport_req = 2;
    run_block();
}

int main(void)
{
    t_helper();
    t_set();
    t_extend();
    t_whole();
    t_edge();
    t_ahead();
#if FELUCCA_MICRO
    t_micro();
#endif
    t_length();
    t_record();
    printf("seq_loop: %s\n", fails ? "FAILED" : "all checks ok");
    return fails;
}
