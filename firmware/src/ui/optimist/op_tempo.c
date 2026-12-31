/* SPDX-License-Identifier: GPL-3.0-only */
/* TEMPO, a page held open by PLAY (docs/UI-OPTIMIST-DESIGN.md 4.8 TEMPO): PLAY held past TEMPO_HOLD_MS
 * shows it, let go the screen before comes back; a tap of PLAY stays start / stop (on its release: a press cannot
 * know yet that it is a tap). A key while PLAY is down opens it at once.
 *   rows       TEMPO: BPM · NUDGE · SWING · SYNC     REC: MODE · LENGTH · START · CLICK (the REC MODES dials)
 *              REC 2: QUANT · - · - · - (REC QUANTIZE, the project's: ON snaps a recorded note to the grid, OFF keeps its
 *              start as a nudge and its length as a GATE lock, seq.c rec_exact; the free cells for what joins it);
 *              without REC MODES QUANT is on REC's first card and REC 2 is no page (tps_*, the audit's #21).
 *              SELECT walks them (the screen's pages); BPM and NUDGE stay together on the first (the user)
 *   OCT- / +   held: the nudge, the clock a few percent slower / faster while held (seq.c clk_nudge, the BPM value
 *              never changes). Following an external clock: that clock's offset (CLK OFS, or BT OFS for a Bluetooth
 *              clock: clock_sync.c sync_ofs) 1 ms later / earlier each TEMPO_OFS_MS held, kept; the
 *              NUDGE card shows it and its knob turns it
 *   NUDGE knob the internal clock moved 1 ms a click, once (+: earlier, -: later; seq.c clk_jog); the card shows the
 *              ms moved since the page opened, or the held nudge while OCT- / + are down
 *   white key  tap tempo (two taps or more); HOME too (op_combos.c: PLAY held, HOME pressed)
 * The panel: the tempo big, the beat, the nudge, the clock followed (A:USB ...) and its RX light. */
#define TEMPO_HOLD_MS op_hold_ms()      /* PLAY held this long: the page (shorter: a tap, start / stop; SYSTEM HOLD) */
#define TEMPO_NUDGE 10                  /* the nudge, in 1/256 of the tempo: 3.9 % */
#define TEMPO_OFS_MS 40u                /* following a clock: OCT- / + held move the offset 1 ms this often */
static void tap_tempo(void);                           /* op_layers.c (tap_tempo_at: HOME's, op_combos.c) */
static struct {
    uint8_t on;                         /* the page is up */
    uint8_t prev;                       /* the screen under it */
    uint8_t pend;                       /* PLAY down, nothing done yet: a tap (start / stop) when let go early */
    uint32_t t0;                        /* PLAY's press */
    uint32_t ofs_t;                     /* the offset's last 1 ms step (OCT- / + held, following a clock) */
    int16_t jog;                        /* the NUDGE knob's ms since the page opened (the card's value) */
} tp;
static const uint8_t REC_LENS[3] = {16u, 32u, 64u};    /* LENGTH: 1, 2, 4 bars of 1/16 */
enum { TPR_TEMPO, TPR_REC, TPR_REC2, TPR_N };          /* the page's rows */

static void tempo_open(void)
{
    tp.pend = 0;
    if (tp.on)
        return;
    tp.on = 1;
    tp.jog = 0;
    tp.prev = ui.scr;
    ui.scr = SCR_TEMPO;
    ui.hot = 0;
    ui.hot_lit = 0;
    ui.force = 1;
}
static void tempo_close(void)
{
    clk_nudge = 0;
    if (!tp.on)
        return;
    tp.on = 0;
    if (ui.scr == SCR_TEMPO)
        ui.scr = tp.prev != SCR_TEMPO ? tp.prev : (uint8_t)SCR_HOME;
    ui.hot = 0;
    ui.hot_lit = 0;
    ui.force = 1;
}
static void tempo_key(int32_t w)                        /* a key while PLAY is held: the page, a white key taps */
{
    tempo_open();
    if (w >= 0)
        tap_tempo();
}
/* OCT- / OCT+ nudge the clock: on the TEMPO page, and on GLOBAL's page with Tempo's lines (its NUDGE line, op_global.c) */
static int tempo_nudging(void) { return tp.on; }   /* (GLOBAL has no Tempo lines since 2026-11-01) */
/* once a frame (op_input.c): the page after the hold, the nudge while OCT- / OCT+ are held */
static void tempo_frame(uint32_t held)
{
    int8_t n = 0;
    if (tp.pend && (held & (1u << panel.btn[B_PLAY])) && fm1_ms - tp.t0 >= TEMPO_HOLD_MS)
        tempo_open();
    if (tempo_nudging()) {
        n = held & dyn_bit[0] ? -TEMPO_NUDGE : held & dyn_bit[1] ? TEMPO_NUDGE : 0;
        if (n && sy.src) {                              /* (an external clock: its tempo; the offset instead) */
            if (fm1_ms - tp.ofs_t >= TEMPO_OFS_MS) {
                int16_t *o = &sync_ofs[sync_ofs_ix()];
                *o = (int16_t)clamp(*o + (n > 0 ? 1 : -1), SY_OFS_MIN, SY_OFS_MAX);   /* (+: the steps earlier) */
                tp.ofs_t = fm1_ms;
                settings_later = 1;                     /* (the settings record, once quiet: project.c; the card
                                                         * redraws as a turned value does, no ui.force: it flashed) */
            }
            n = 0;
        }
    }
    if (clk_nudge != n)
        clk_nudge = n;
}

/* ---- the page's rows */
static uint32_t rec_len_ix(void)                        /* the selected track's LEN as 1, 2, 4 bars: 0..2 */
{
    int32_t len = tsel()->p[P_SLEN];
    return len > 32 ? 2u : len > 16 ? 1u : 0u;
}
static void tp_name(uint32_t r, char *b) { str_cpy(b, r == TPR_REC2 ? "REC 2" : r ? "REC" : "TEMPO", 12); }
/* row r's card k when it is a global value (G_*): BPM SWING SYNC (GLOBAL's MIDI page has SYNC as CLK IN, and its first page QUANT: op_project.c), CLICK, QUANT; -1 none */
static int32_t tp_g(uint32_t r, uint32_t k)
{
    if (r == TPR_REC2)
        return k == 0u ? G_RECQ : -1;
    if (r)
        return k == 3u ? G_CLOCK : -1;
    return k == 0u ? G_BPM : k == 2u ? G_SWING : k == 3u && FELUCCA_MIDI_CLOCK ? G_SYNC : -1;
}
static void tp_cell(uint32_t r, uint32_t k, cell_t *c)
{
    static const char *const LEN[3] = {"1", "2", "4"};   /* (bars: the unit "bar", style guide 5) */
    int32_t g = tp_g(r, k);
    if (g >= 0) {
        cell_param(c, &GP[g], &song.g[g]);
        return;
    }
#if FELUCCA_PUNCH_SW
    if (r == TPR_REC2 && k == 1u) {                     /* the project's PUNCH switch (fx/punch/punch.c: the ring) */
        cell_param(c, &PUNCH_SW_D, &punch_sw);
        return;
    }
#endif
    cell_clear(c);
    if (r == TPR_REC2 || (!r && k == 3u))
        return;                                         /* (REC 2: QUANT, PUNCH, then free cells) */
    if (!r && sy.src) {                                 /* following a clock: the offset in use, OCT- / + and the knob */
        cell_param(c, &SY_OFS_D[sync_ofs_ix()], &sync_ofs[sync_ofs_ix()]);
        return;
    }
    if (!r) {                                           /* NUDGE: OCT- / OCT+ held (%), else the knob's ms moved */
        char b[8];
        c->label = "NUDGE";
        c->kind = CK_VAL;
        if (clk_nudge) {
            cell_val(c, clk_nudge < 0 ? "-3.9" : "+3.9");
            c->unit = "%";
            cell_gauge(c, 0, -1, 1, clk_nudge < 0 ? -1 : 1);
            return;
        }
        str_cpy(b, tp.jog > 0 ? "+" : "", sizeof b);
        fmt_int(b + str_len(b), tp.jog);
        cell_val(c, b);
        c->unit = "ms";
        cell_gauge(c, 0, -20, 20, ui_clamp(tp.jog, -20, 20));
        return;
    }
    c->kind = CK_VAL;
    if (k == 1u) {
        c->label = "LENGTH";
        cell_val(c, LEN[rec_len_ix()]);
        c->unit = "bar";
        cell_gauge(c, 1, 0, 2, (int32_t)rec_len_ix());
        return;
    }
#if FELUCCA_REC_MODES
    cell_list(c, k ? "START" : "MODE", k ? (rec_count ? "COUNT" : "NOTE") : (rec_tempo ? "TEMPO" : "FREE"), 1, k ? rec_count : rec_tempo);
#else
    cell_clear(c);                                      /* (REC MODES not in this build: the knob's frame alone) */
#endif
}
static void tp_turn(uint32_t r, uint32_t k, int32_t s, int fine)
{
    int32_t g = tp_g(r, k);
    if (g >= 0) {
#if FELUCCA_LINK
        if (g == G_BPM && sy.src == MSRC_LINK)
            link_tempo_req = 1;                         /* (Link drives the clock: the session takes the new tempo, clock_sync.c; */
#endif                                                  /* before the write: from here no tick puts the old one back) */
        val_turn(&GP[g], &song.g[g], k, s, fine);
        return;
    }
#if FELUCCA_PUNCH_SW
    if (r == TPR_REC2 && k == 1u) {
        val_turn(&PUNCH_SW_D, &punch_sw, k, s, fine);
        return;
    }
#endif
    if (!r && k == 1u && sy.src) {                      /* the offset in use (its card above) */
        val_turn(&SY_OFS_D[sync_ofs_ix()], &sync_ofs[sync_ofs_ix()], k, s, fine);
        settings_later = 1;
        return;
    }
    if (!r && k == 1u) {                                /* NUDGE: the internal clock 1 ms a click, once */
        if (s == OP_RESET) {
            tp.jog = 0;                                 /* (the card's count from 0; a move made is not taken back) */
            return;
        }
        s = ui_clamp(s, -10, 10);
        clk_jog = (int8_t)(clk_jog + s);
        tp.jog = (int16_t)ui_clamp(tp.jog + s, -999, 999);
        return;
    }
    if (r != TPR_REC)
        return;
    if (s == OP_RESET) {                                /* HOME held: the FACTORY value (the user, 2026-10-13): LENGTH 1 bar,
                                                         * MODE FREE, START NOTE (seq.c's, an empty settings word's) */
        if (k == 1u) {
            tsel()->p[P_SLEN] = (int16_t)REC_LENS[0];
            sync_reload = 1;
            return;
        }
#if FELUCCA_REC_MODES
        if (k == 0u)
            rec_tempo = 0;
        else
            rec_count = 0;
        settings_later = 1;
#endif
        return;
    }
    if (k == 1u) {                                      /* LENGTH: the selected track's, 1 / 2 / 4 bars */
        tsel()->p[P_SLEN] = (int16_t)REC_LENS[ui_clamp((int32_t)rec_len_ix() + (s > 0 ? 1 : -1), 0, 2)];
        sync_reload = 1;
        return;
    }
#if FELUCCA_REC_MODES
    if (k == 0u)
        rec_tempo = (uint8_t)(s > 0);
    else
        rec_count = (uint8_t)(s > 0);
    settings_later = 1;                                 /* (settings of the FM-1: saved once stopped) */
#endif
}
static int tp_yes(uint32_t r, uint32_t k, uint32_t ok)
{
    cell_t c;
    (void)ok;
    tp_cell(r, k, &c);
    if (c.kind != CK_VAL || c.gk != GK_PILL)
        return 0;
    tp_turn(r, k, c.gv ? -1 : 1, 1);                    /* an on / off value: toggled */
    return 1;
}

/* the TEMPO screen's rows. Without REC MODES the REC row's MODE and START
 * cards are empty: QUANT, REC 2's one value, sits on MODE's card and REC 2 goes (the audit's #21: no one-card page). With
 * them the two pages are full (BPM NUDGE SWING SYNC, MODE LENGTH START CLICK): QUANT keeps its page */
#define TPS_N (FELUCCA_REC_MODES ? (uint32_t)TPR_N : (uint32_t)TPR_REC2)
static uint32_t tps_map(uint32_t r, uint32_t k)         /* the screen's row r, card k: tp_*'s row */
{
    return !FELUCCA_REC_MODES && r == TPR_REC && k == 0u ? (uint32_t)TPR_REC2 : r;   /* (QUANT is REC 2's card 0 too) */
}
static uint32_t tps_rows(void) { return TPS_N; }
static void tps_cell(uint32_t r, uint32_t k, cell_t *c) { r = tps_map(r, k); tp_cell(r, k, c); }
static void tps_turn(uint32_t r, uint32_t k, int32_t s, int fine) { r = tps_map(r, k); tp_turn(r, k, s, fine); }
static int tps_yes(uint32_t r, uint32_t k, uint32_t ok) { r = tps_map(r, k); return tp_yes(r, k, ok); }
