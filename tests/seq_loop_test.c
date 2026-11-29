/* SPDX-License-Identifier: GPL-3.0-only */
/* The per-track loop (firmware/src/seq/seq.c trk_loop / trk_idx / trk_next; the Launchpad's page selector sets it, runtime only):
 *   helper   the step a grid step plays, the step after one, the pass top, the mask: whole, one page, pages, a page cut by the
 *            length, a loop past the end
 *   whole    no loop: the steps in pattern order, as they always were; the pass count goes up at step 0
 *   edge     a loop of pages 1..2 of 64: the steps 16..47 in order, 47 -> 16, never one outside; the pass count at the top
 *   cut      a last page shorter than 16 (LEN 24, page 1): 16..23
 *   ahead    the lookahead at the edge: a note on the loop's last step does not hold into the TIE the pattern has after it
 *   micro    (MICRO) nudges on the loop's top, last and middle steps: every step once, in order, across the edge
 *   length   LEN under the loop's first page: the loop is gone at the next step; LEN cutting its last page: clamped
 *   record   a note played just before the loop's end goes into the loop's top, not into the step after the loop
 *   set      trk_loop_pages: a range, reversed, past the length, the whole pattern or 255 clears, an old one replaced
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
    check(trk_loop(t, &n) == 0u && n == 64u && trk_top(t) == 0u && trk_loop_mask(t) == 0u, "no loop: the whole pattern (0, 64), mask 0");
    for (a = 0; a < 200u; a++)
        ok &= trk_idx(t, a) == a % 64u && trk_next(t, a % 64u) == (a + 1u) % 64u;
    check(ok, "no loop: step = abs mod LEN, the next step wraps at LEN");
    t->p[P_SLEN] = 40;
    check(trk_next(t, 39u) == 0u && trk_next(t, 50u) == 11u, "no loop: the next step as ever, even from a step past a shortened LEN");
    t->p[P_SLEN] = 64;
    trk_loop_pages(t, 1, 2);
    check(trk_loop(t, &n) == 16u && n == 32u && trk_top(t) == 16u && trk_loop_mask(t) == 6u, "pages 1..2: from step 16, 32 steps, the top is 16, mask 0b110");
    for (a = 0, ok = 1; a < 200u; a++) {
        uint32_t i = trk_idx(t, a);
        ok &= i >= 16u && i < 48u && i == 16u + a % 32u;
    }
    check(ok, "pages 1..2: every grid step plays a step of the loop, in its phase");
    check(trk_next(t, 16u) == 17u && trk_next(t, 46u) == 47u && trk_next(t, 47u) == 16u && trk_next(t, 5u) == 16u && trk_next(t, 60u) == 16u,
          "pages 1..2: the next step goes on inside, 47 -> 16, from outside it is the top");
    trk_loop_pages(t, 3, 3);
    check(trk_loop(t, &n) == 48u && n == 16u && trk_loop_mask(t) == 8u, "page 3 alone: steps 48..63, mask 0b1000");
    t->p[P_SLEN] = 24;
    trk_loop_pages(t, 1, 1);
    check(trk_loop(t, &n) == 16u && n == 8u && trk_idx(t, 7u) == 23u && trk_idx(t, 8u) == 16u && trk_loop_mask(t) == 2u,
          "page 1 of LEN 24: a short last page, steps 16..23");
    t->lp_start = 2, t->lp_len = 1;
    check(trk_loop(t, &n) == 0u && n == 24u && trk_loop_mask(t) == 0u, "a loop past the length: no loop (the whole pattern), mask 0");
    t->p[P_SLEN] = 64;
}

static void t_set(void)
{
    track_t *t = &trk[0];
    reset(120);
    trk_loop_pages(t, 2, 1);
    check(t->lp_start == 1u && t->lp_len == 2u, "a reversed range is the range (2, 1 = pages 1..2)");
    trk_loop_pages(t, 2, 9);
    check(t->lp_start == 2u && t->lp_len == 2u, "a last page past the length is cut to the pattern's last (2..9 of 4 pages = 2..3)");
    trk_loop_pages(t, 7, 8);
    check(t->lp_start == 2u && t->lp_len == 2u, "a first page past the length changes nothing");
    trk_loop_pages(t, 0, 3);
    check(t->lp_len == 0u, "all the pattern's pages: no loop");
    trk_loop_pages(t, 1, 1);
    trk_loop_pages(t, 0, 255);
    check(t->lp_len == 0u, "255 (jank's no loop): the whole pattern");
    t->p[P_SLEN] = 16;
    trk_loop_pages(t, 0, 0);
    check(t->lp_len == 0u, "a one-page pattern: page 0 is all of it, no loop");
    t->p[P_SLEN] = 64;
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
    trk_loop_pages(&trk[0], 1, 2);
    note_at(&trk[0], 16, 60, ST_NOTE);
    play_trace(200);
    check(trace_is(16, 32) && tr[0] == 16u, "pages 1..2 of 64: the steps 16..47 in order, 47 -> 16, from the top, none outside (200 steps)");
    check(trk[0].pass - pass0 >= 6u, "pages 1..2: the pass count goes up on the loop's top (6 loops in 200 steps)");
    reset(240);
    trk[0].p[P_SLEN] = 24;
    trk_loop_pages(&trk[0], 1, 1);
    play_trace(60);
    check(trace_is(16, 8) && tr[0] == 16u, "LEN 24, page 1: 16..23, 23 -> 16 (60 steps)");
    reset(240);
    trk_loop_pages(&trk[0], 3, 3);
    trk[1].p[P_SLEN] = 64;
    trk_loop_pages(&trk[1], 0, 0);
    check(trk[1].lp_len == 1u && trk[0].lp_start == 3u, "a loop is a track's own: setting T2's leaves T1's");
}

static void t_ahead(void)
{
    track_t *t = &trk[0];
    uint32_t i, held_loop, held_whole;
    /* a note on step 47, a TIE on 48, a rest on 16: the pattern holds the note into the TIE; the loop's next step is 16 */
    reset(240);
    note_at(t, 47, 60, ST_NOTE);
    note_at(t, 48, 0, ST_TIE);
    trk_loop_pages(t, 1, 2);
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
    check(held_loop == 0u, "pages 1..2: a note on 47 is not held into 48, the loop's next step is 16");
}

#if FELUCCA_MICRO
static void t_micro(void)
{
    reset(240);
    trk_loop_pages(&trk[0], 1, 2);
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
    trk_loop_pages(t, 2, 3);
    transport_req = 1;
    for (i = 0; i < 40000u && !(t->seq_abs != SEQ_NONE && t->seq_idx >= 32u); i++)
        run_block();
    t->p[P_SLEN] = 32;                                /* LEN under the loop's first page */
    for (i = 0; i < 40000u && t->lp_len; i++)
        run_block();
    check(!t->lp_len && trk_loop(t, &n) == 0u && n == 32u, "LEN 32 under a loop on pages 2..3: the loop is gone at the next step, the pattern plays whole");
    for (i = 0; i < 40000u && t->seq_idx >= 32u; i++)
        run_block();
    check(t->seq_idx < 32u, "... and the step is inside the new length");
    transport_req = 2;
    run_block();
    reset(240);
    trk_loop_pages(t, 1, 3);
    t->p[P_SLEN] = 40;                                /* the last page cut: pages 1..2 of 40 = steps 16..39 */
    check(trk_loop(t, &n) == 16u && n == 24u && trk_loop_mask(t) == 6u, "LEN 40 over pages 1..3: clamped to steps 16..39 (24 steps)");
    play_trace(100);
    check(trace_is(16, 24), "... and it plays 16..39 in order (100 steps)");
    t->p[P_SLEN] = 64;
    check(trk_loop(t, &n) == 16u && n == 48u, "LEN back to 64: the loop is pages 1..3 again (the pages stay as they were set)");
}

static void t_record(void)
{
    track_t *t = &trk[0];
    uint32_t i, later = 0, abs = 0, idx;
    reset(60);                                        /* slow: many blocks in a step */
    t->p[P_VOICE] = V_POLY;
    trk_loop_pages(t, 1, 2);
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
