/* SPDX-License-Identifier: GPL-3.0-only */
/* The forms values are drawn with, the SOUND rows' graphs and the modal (docs/UI-OPTIMIST-DESIGN.md 3.2 Forms).
 *   draw_gauge   one primitive set for every value, chosen from its range (op_cells.c cell_gauge): a bar from the
 *                left, a bar from the centre (bipolar), a row of dots (a short list), a tick (a long list), a pill
 *   sound graph  the cursor row's picture on SOUND where the core has one: the envelope (ENV, ENV2), the LFO's wave,
 *                the FX sends, the scale on a keyboard, the pattern's steps, the drum lane (its ENV row: the lane's
 *                envelope); the maths written here
 *                afresh (SLOOP's ui_draw.c is not called)
 *   the modal    a question over the panel: the verb big, its target big in its colour, "SAVE yes" / "HOME no";
 *                a red frame when it destroys or replaces the work, amber otherwise. The toast: a result, small */
#define OY_HEAD 0                       /* the bands (op_draw.c): the header, the cards, the panel, the help band */
#define OH_HEAD 25
#define OY_CARD 28
#define OH_CARD 45
#define OY_PANEL 76
#define OH_PANEL 123
#define OH_CARD_2X2 93                  /* the cards 2x2: the big values' band, two rows of BIG_H + 1 */
#define OY_PANEL_2X2 123                /* ... and the panel under it, to the help band (99 rows; 117 without one) */
/* the help band (the audit's #6, style guide 9): the screen's last 18 rows belong to the help line (op_help.c) in a build
 * that has one, whether it shows or not: every screen's content ends above it (the panel, STEP's grid, the mixer's rows,
 * GLOBAL's list, a layer's tiles), so the line never covers anything and nothing moves when it comes and goes. A build
 * without the help line has no band: the panel runs to the screen's foot */
#if FELUCCA_PARAM_HELP
#define OP_FOOT 18
#else
#define OP_FOOT 0
#endif
#define OP_MTR MTR_ROWS                 /* the screen's last rows: the load lines' (core/meters.h, op_meters.c), under the help band; kept black when METERS is OFF */
#define OP_FOOT_Y (240 - OP_MTR - OP_FOOT)   /* the band's first row: no band draws from here down but the help line's (and the load lines' rows after it) */
#define OP_CH (cards_2x2() ? OH_CARD_2X2 : OH_CARD)   /* the cards' band and the panel: 2x2, the mixer 1x4 */
#define OP_PY (pat_view() ? OY_CARD : cards_2x2() ? OY_PANEL_2X2 : OY_PANEL)   /* (the patterns screen: no cards, the panel from the header down) */
#define OP_PH (OP_FOOT_Y - OP_PY)
#define MODAL_H (OP_PH < OH_PANEL ? OP_PH : OH_PANEL)   /* the modal's box over the panel */
#define CARD_X(k) (3 + 59 * (int32_t)(k))
#define CARD_W 57
#define OP_SURF C_BLACK                 /* the cards' and tiles' surface: black, outlined (gfx.c cv_box; no grey fills) */

static void cv_hline(int32_t y, uint16_t c) { cv_rect(0, y, 240, 1, c); }   /* a rule across the screen */
/* a band taller than a canvas (gfx.c CV_MAX: 240 x 124, 240 x 62 or 31 with CANVAS_STRIP): drawn in passes of at most rows,
 * fn painting the whole band in its own coordinates each time (gfx.c cv_oy shifts and clips every primitive), each pass
 * blitted as it is done. fn must only draw: it runs once a pass */
static void cv_tall_w(uint32_t x, uint32_t y, uint32_t w, uint32_t h, uint32_t rows, uint16_t bg, void (*fn)(void))
{
    uint32_t r0, n;
    for (r0 = 0; r0 < h; r0 += n) {
        n = h - r0 < rows ? h - r0 : rows;
        cv_begin(w, n, bg);
        cv_oy = -(int32_t)r0;
        fn();
        cv_oy = 0;
        cv_blit(x, y + r0);
    }
}
/* the panels' passes: 120 rows (as ever) on the whole canvas, the canvas's rows on a smaller one */
#define CV_PASS (FELUCCA_CANVAS_STRIP ? CV_ROWS : 120u)
static void cv_tall(uint32_t y, uint32_t h, uint16_t bg, void (*fn)(void)) { cv_tall_w(0, y, 240, h, CV_PASS, bg, fn); }
/* a band drawn whole on the whole canvas (one pass, as before), in passes on a smaller one: the modal, the 2x2 cards, the
 * NAME / memory list / Wi-Fi panels */
static void cv_whole(uint32_t y, uint32_t h, uint16_t bg, void (*fn)(void)) { cv_tall_w(0, y, 240, h, CV_ROWS, bg, fn); }
/* ... at x, w wide: as many rows a pass as the canvas holds at that width */
static void cv_whole_w(uint32_t x, uint32_t y, uint32_t w, uint32_t h, uint16_t bg, void (*fn)(void)) { cv_tall_w(x, y, w, h, CV_MAX / w, bg, fn); }
/* the same as a block: CV_BANDS(x, y, w, h, bg) { paint } runs the block once a pass of at most CV_MAX / w rows (one pass when
 * the band fits: as a cv_begin and a cv_blit were), cv_oy shifted so the block paints the whole band in its own coordinates,
 * each pass blitted at its end. The block must only draw (it runs once a pass): no return, no break out of it */
typedef struct {
    uint32_t x, y, w, h, r0, n;
    uint16_t bg;
} cvb_t;
static int cvb_next(cvb_t *b)
{
    uint32_t rows = CV_MAX / b->w;
    if (b->n) {
        cv_oy = 0;
        cv_blit(b->x, b->y + b->r0);
        b->r0 += b->n;
    }
    if (b->r0 >= b->h)
        return 0;
    b->n = b->h - b->r0 < rows ? b->h - b->r0 : rows;
    cv_begin(b->w, b->n, b->bg);
    cv_oy = -(int32_t)b->r0;
    return 1;
}
#define CV_BANDS(x_, y_, w_, h_, bg_) for (cvb_t cvb_ = {(uint32_t)(x_), (uint32_t)(y_), (uint32_t)(w_), (uint32_t)(h_), 0u, 0u, (bg_)}; cvb_next(&cvb_);)
static void cv_none(void) {}                            /* (an empty band: cv_whole's fn) */
static uint32_t trk_on_step(uint32_t c, uint32_t i)    /* step i of track c has something to play normally (a fill-only one: not) */
{
    const track_t *t = &trk[c % NTRK];
    uint32_t l;
    if (!is_drum(t))
        return t->step[i % NSTEP].time == ST_NOTE && t->step[i % NSTEP].n && !fill_only(t, i, 0);
    for (l = 0; l < DRUM_UILANES; l++)                  /* (the ACCENT lane's steps too) */
        if (dstep_has(&t->dstep[i % NSTEP], l) && !fill_only(t, i, l))
            return 1;
    return 0;
}
/* an empty drum step in its cell at x, y, w x h: a very small dot at the centre, a beat's first step's a little bigger
 * (1 x 1, 2 x 2; the user, 2026-10-24, after Melodee: STEP's drum grid and the mixer's drum rows) */
static void step_dot(int32_t x, int32_t y, int32_t w, int32_t h, int beat)
{
    int32_t s = beat ? 2 : 1;
    cv_rect(x + (w - s) / 2, y + (h - s) / 2, s, s, C_DIM);
}
static uint16_t lvl_col(uint16_t c, uint32_t lv)        /* a hit's colour by its level: ghost 3/8 .. hard full (STEP, the mixer) */
{
    static const uint8_t SH[4] = {3, 5, 7, 8};
    return col_shade(c, SH[lvl_rank(lv)]);
}
static uint16_t mute_col(void)                          /* a muted note or hit, in every view: one neutral grey (never the track's colour or level; the user, 2026-11-01) */
{
    return col_shade(C_WHITE, 4u);
}
static uint16_t lvl_acol(uint32_t lv)                   /* ... a step with automation: the automation colour, its level 5/8 .. full */
{
    static const uint8_t SH[4] = {5, 6, 7, 8};
    return col_shade(C_AUTO, SH[lvl_rank(lv)]);
}

/* the value of cell c as a form in x, y, w, h: on its colour; the empty part (off) a 1 px line along the foot, the
 * trough as a line on black, never a grey fill */
static void draw_gauge(int32_t x, int32_t y, int32_t w, int32_t h, const cell_t *c, uint16_t on, uint16_t off)
{
    int32_t span = c->gmax - c->gmin, v = c->gv - c->gmin, i, n, p, mid;
    switch (c->gk) {
    case GK_BAR:
        cv_rect(x, y + h - 1, w, 1, off);
        cv_rect(x, y, v * w / span, h, on);
        break;
    case GK_BIP:
        mid = x + (int32_t)(-c->gmin) * w / span;
        p = x + v * w / span;
        cv_rect(x, y + h - 1, w, 1, off);
        cv_rect(p < mid ? p : mid, y, p < mid ? mid - p : p - mid, h, on);
        cv_rect(mid, y, 1, h, on);                      /* (the centre always marked) */
        break;
    case GK_DOTS:
        n = span + 1;
        for (i = 0; i < n; i++) {
            int32_t x0 = x + i * w / n, x1 = x + (i + 1) * w / n;
            if (i == v)
                cv_rect(x0, y, x1 - x0 - 1, h, on);
            else
                cv_rect(x0, y + h - 1, x1 - x0 - 1, 1, off);
        }
        break;
    case GK_POS:
        cv_rect(x, y + h / 2, w, 1, off);
        cv_rect(x + v * (w - 3) / span, y, 3, h, on);
        break;
    case GK_PILL:
        w = w > 16 ? 16 : w;
        cv_rect(x, y, w, h, on);
        if (!v && w > 2 && h > 2)
            cv_rect(x + 1, y + 1, w - 2, h - 2, off == C_LINE ? C_BLACK : off);   /* off: an empty pill (on black) */
        break;
    default:
        break;
    }
}

/* ---- SOUND: the cursor row's graph, in the panel's top GRAPH_H rows: all the height the page's few rows leave
 * (op_draw.c draw_list sets gr_h each time it paints; GRAPH_MIN is the least, kept while a long list scrolls) */
#define GRAPH_MIN (cards_2x2() ? 40 : 58)   /* (2x2: the panel shrinks, the graph keeps 40 rows) */
static int32_t gr_h = 58;
#define GRAPH_H gr_h
static int has_graph(const page_t *pg)
{
    return pg->graph == GR_ADSR || pg->graph == GR_ENV2 || pg->graph == GR_LFO || pg->graph == GR_FX || pg->graph == GR_INS ||
           pg->graph == GR_LFO2 || pg->graph == GR_SCALE || pg->graph == GR_STEPS || pg->graph == GR_DSND || pg->graph == GR_ARP
#if FELUCCA_INS_GATER
           || pg->graph == GR_GATE
#endif
        ;
}
/* the graph shown on SOUND's row r: its own page's, else the nearest row of its family above (then below) that has
 * one, so a family shows its shape on every one of its rows (the user, 2026-10-08: "LFO and ENV should always display
 * their shape"): LFO DEST the LFO's wave, ENV 1 MOD and ENV2 DEST their envelopes. 0: none */
static const page_t *snd_graph_page(uint32_t r)
{
    const page_t *p = snd_page(r), *q;
    uint32_t i, n = snd_rows();
    if (!p || has_graph(p) || (p->fam == FAM_FX && p->scope != SC_DSND))
        return p;                                       /* (an FX page: its own values, never a neighbour's: #31) */
    for (i = r; i-- > 0u && (q = snd_page(i)) != 0 && q->fam == p->fam;)
        if (has_graph(q))
            return q;
    for (i = r + 1u; i < n && (q = snd_page(i)) != 0 && q->fam == p->fam; i++)
        if (has_graph(q))
            return q;
    return 0;
}
static int32_t page_frac(const page_t *pg, uint32_t k, int32_t full)   /* value k of the page as 0..full */
{
    cell_t c;
    page_cell(pg, k, &c);
    return c.gk == GK_NONE || c.gmax <= c.gmin ? 0 : (c.gv - c.gmin) * full / (c.gmax - c.gmin);
}
/* The envelope, SLOOP's maths (ui/sloop/ui_draw.c graph_adsr4, copied: this UI does not call into ui/sloop), as
 * voice.c runs it: the attack linear, decay and release exponential (env += (target - env) * k each tick, ~99 %
 * after the set time); the time axis is the value (the times themselves are exponential). The four values 0..127
 * come from the page's own descriptors (page_frac), so ENV and ANALOG 2's ENV2 share it */
#define GR_TOP 4
#define GR_BOT (GRAPH_H - 5)
/* an exponential segment of n px from (*px, *py) at x0: the level base + span * exp(-4.6 u) (Q15, k^n = exp(-4.6)), 0..1000
 * from bot up to GR_TOP; *px, *py its end */
static void eg_seg(int32_t *px, int32_t *py, int32_t x0, int32_t n, int32_t base, int32_t span, int32_t bot, uint16_t c)
{
    int32_t i, e = 32768, y;
    for (i = 1; i <= n; i++) {
        e = (e * (32768 - 150733 / n)) >> 15;
        y = bot - (base + (span * e >> 15)) * (bot - GR_TOP) / 1000;
        cv_line(*px, *py, x0 + i, y, c);
        *px = x0 + i;
        *py = y;
    }
}
static void graph_adsr4(int32_t atk, int32_t dec, int32_t sus127, int32_t rel, uint16_t c)
{
    int32_t a = 4 + atk * 50 / 127, d = 6 + dec * 50 / 127, r = 6 + rel * 60 / 127;
    int32_t top = GR_TOP, bot = GR_BOT, sus = sus127 * 1000 / 127;     /* 0..1000 */
    int32_t x0 = 6, x1 = x0 + a, x3 = 232 - r, px, py;
#define EGY(lvl) (bot - (lvl) * (bot - top) / 1000)
    cv_line(x0, bot, x1, top, c);                                       /* attack: linear */
    px = x1;
    py = top;
    eg_seg(&px, &py, x1, d, sus, 1000 - sus, bot, c);                   /* decay: exponential to SUS */
    cv_line(px, py, x3, EGY(sus), c);                                   /* sustain */
    px = x3;
    py = EGY(sus);
    eg_seg(&px, &py, x3, r, 0, sus, bot, c);                            /* release: exponential to 0 */
    cv_hline(bot + 1, C_LINE);
#undef EGY
}
static void graph_adsr(const page_t *pg, uint16_t col)
{
    int32_t rel = page_frac(pg, 3, 127);
    if (pg->graph == GR_ENV2 && !rel)                   /* (ANALOG 2's ENV2: REL2 0 releases at DEC2's time) */
        rel = page_frac(pg, 1, 127);
    graph_adsr4(page_frac(pg, 0, 127), page_frac(pg, 1, 127), page_frac(pg, 2, 127), rel, col);
}
/* the picture's wave w at column x (of 240) from phase ph (Q15): two cycles over the width from the core's own wave
 * (core/lfo_slot.h lfo_shape, voice.c lfo_wave's); S&H drawn as random steps 20 columns wide (SLOOP's graph_lfo, copied),
 * SLEW as the core glides between those same values, one step's width a glide */
static int32_t graph_lfo_v(uint32_t w, uint32_t ph, int32_t x)
{
    uint32_t r = (uint32_t)(x / 20) * 2654435761u;
    if (w == LFO_WAVE_SH)
        return (int32_t)(r >> 16) - 32768;
    if (w == LFO_WAVE_SLEW)
        return lfo_slew((uint32_t)(x % 20) * (0xFFFFFFFFu / 20u), lfo_slew_pair(r, (uint32_t)(x / 20 + 1) * 2654435761u));
    return lfo_shape(w, ph + (uint32_t)x * (0xFFFFFFFFu / 120u), 0);
}
/* the LFO as it runs (graph_lfo_v), its phase as set (PHS: LFO's, LFO 2's), POL UNI one way only (from the centre line
 * up, track_lfo_tick's and lfo2_tick's (v + 1) / 2) */
static void graph_lfo(const page_t *pg, uint16_t col)
{
    const track_t *t = TSEL;
    int32_t x, py = GRAPH_H / 2, mid = GRAPH_H / 2, amp = GRAPH_H / 2 - 6;
    uint32_t two = pg->graph == GR_LFO2;
    uint32_t ph = (uint32_t)t->p[two ? P_L2PHS : P_LPHASE] << 25, w = (uint32_t)t->p[two ? P_L2WAVE : P_LWAVE];
    uint32_t uni = (uint32_t)t->p[two ? P_L2POL : P_L1POL];
#if LANE_LFO_UI
    if (lane_lfo_pg(pg)) {                              /* a lane's LFO or LFO 2, the kit's on DR: its own wave and phase */
        uint32_t i = (uint32_t)(pg - LANE_LFO_PG);
        const dlfo_t *dc = i == 2u ? &dlfo2[lane_selected() % DRUM_LANES] : dlfo_get(lane_selected());
#if KLFO_ON
        if (kit_lfo_pg(pg))
            dc = &klfo[(i - 6u) / 2u];
#endif
        ph = (uint32_t)dc->phase << 25, w = dc->wave, uni = 0;
    }
#endif
    for (x = 0; x < 240; x++) {
        int32_t v = graph_lfo_v(w, ph, x), y;
        if (uni)
            v = (v + 32768) >> 1;
        y = mid - v * amp / 32768;
        if (x)
            cv_line(x - 1, py, x, y, col);
        py = y;
    }
    cv_hline(mid, C_LINE);
}
/* a SOUND FX page's picture (SENDS, INSERTS, COMP, SLICER...): its own four values as needles (SLOOP's
 * graph_fx's look), read from the page's own cells, so the needles are the cards' values in the cards' order (the audit's
 * #31: SLOOP's fx_needle read SLOOP's page order, CHO DLY REV under REV DLY CHO). Placed for the 2x2 cards: under each
 * card's column, the top card's needle left of the bottom one's (KNOB 1 x 32, KNOB 3 x 90 | KNOB 2 x 150, KNOB 4 x 208),
 * each named under it with its card's label. A value with no form, an insert's TYPE card, an empty slot: no needle;
 * grey when the track's FX are bypassed, or the insert slot has no instance */
static const char *card_label(const cell_t *c, char *b, uint32_t n);   /* op_draw.c (the names table's card form) */
#define FXN_X(k) (((k) & 1u ? 121 : 3) + ((k) & 2u ? 87 : 29))
static void graph_fx(const page_t *pg, uint16_t c)
{
    uint32_t k;
    int32_t top = 4, bot = GRAPH_H - 20;
    if (!fx_on(TSEL))
        c = C_DIM;
    for (k = 0; k < 4u && bot - top > 4; k++) {
        cell_t e;
        char b[16];
        uint32_t id = page_id(pg, k);
        int32_t x = FXN_X(k), h, span;
        uint16_t nc = pg->graph == GR_INS && fxi_state(song.sel, k >> 1) == FXI_FULL ? C_DIM : c;   /* (a slot with no instance) */
        page_cell(pg, k, &e);
        span = e.gmax - e.gmin;
        if (!e.label || e.gk == GK_NONE || span <= 0 || (id >= PID_INST && id < PID_INST + INS_N))
            continue;
        h = e.gk == GK_BIP ? (e.gv < 0 ? -e.gv : e.gv) * (bot - top) / (span / 2 > 0 ? span / 2 : 1)
                           : (e.gv - e.gmin) * (bot - top) / span;
        h = h < 0 ? 0 : h > bot - top ? bot - top : h;
        cv_rect(x, top, 1, bot - top, C_LINE);
        cv_rect(x, bot - h, 1, h, nc);
        cv_rect(x - 3, bot - h, 7, 1, nc);
        {
            const char *l = card_label(&e, b, sizeof b);
            cv_texts(x - text_ws(l) / 2, bot + 2, l, C_GRAY);
        }
    }
}
/* the scale on an octave of keys: the black keys high, the white low, the scale's notes lit, the root white
 * (SLOOP's graph_scale, copied, with seq.c's scale_mask) */
static void graph_scale(uint16_t c)
{
    static const uint8_t BLACK[12] = {0, 1, 0, 1, 0, 0, 1, 0, 1, 0, 1, 0};
    const track_t *t = TSEL;
    uint32_t i, mask = scale_mask(t);
    int32_t span = GR_BOT - GR_TOP, low = span * 30 / 82, len = span * 40 / 82;
    for (i = 0; i < 12u; i++) {
        uint32_t deg = (i + 12u - (uint32_t)t->p[P_ROOT]) % 12u;
        int32_t x = 6 + (int32_t)i * 19, y = GR_TOP + 2 + (BLACK[i] ? 0 : low);
        uint16_t col = (mask >> deg) & 1u ? (deg == 0u ? C_WHITE : c) : C_DIM;
        cv_rect(x, y, 16, 1, col);
        cv_rect(x + 7, y, 1, len, col);
    }
}
/* ARP: one bar of the arpeggiator as seq.c arp_next plays it (SLOOP's graph_arp, ui_overview.c, its maths copied: this
 * UI does not call into ui/sloop), always a picture (the user, 2026-10-12: "arp is the same as lfo/env. no list"):
 *   the notes   the ones held (the latch's too), else a reference chord, C4 E4 G4 (E C G with ORD PLAY), over OCT
 *               octaves, a guide line at each pitch (no text line: MODE, RATE are the cards', the audit's #46)
 *   the marks   a step of RATE, GATE long, every other step SWG late, up / down / up-down / random by MODE, a step PROB
 *               would skip dim; MODE OFF: the pattern UP would play, in the shade
 * It fills GRAPH_H: the pitches spread over the height, the marks as tall as they fit */
static uint32_t arp_ref(const track_t *t, uint8_t *nt, uint32_t played)  /* the notes the picture plays (16 at most), how many (played: as they went down, BASS) */
{
    static const uint8_t SORTED[3] = {60, 64, 67}, PLAYED[3] = {64, 60, 67};
    uint32_t n = 0, i, j, h = (uint32_t)t->nheld;
    for (i = 0; i < h && i < 16u; i++) {
        for (j = 0; j < n && nt[j] != t->held[i]; j++)
            ;
        if (j == n)
            nt[n++] = t->held[i];
    }
    if (!n) {
        memcpy(nt, t->p[P_AORDER] ? PLAYED : SORTED, 3);
        n = 3u;
    }
    if (!t->p[P_AORDER] && !played)                     /* (NOTE: low to high; PLAY: as they went down) */
        for (i = 1; i < n; i++)
            for (j = i; j > 0u && nt[j - 1u] > nt[j]; j--) {
                uint8_t x = nt[j];
                nt[j] = nt[j - 1u];
                nt[j - 1u] = x;
            }
    return n;
}
static void graph_arp(uint16_t c)
{
    const track_t *t = TSEL;
    uint8_t nt[16];
    uint32_t mode = (uint32_t)t->p[P_AMODE] % 7u, cnt = arp_ref(t, nt, mode == 6u), oct = (uint32_t)ui_clamp(t->p[P_AOCT], 1, 4);
    uint32_t len = cnt * oct, steps = 192u / DUR_48[(uint32_t)t->p[P_ARATE] % DUR_N], i, b, lo = 127, hi = 0;   /* (a bar's steps; a longer one: 1) */
    int32_t top = GR_TOP + 2, bot = GR_BOT, span, sw = 236 / (int32_t)(steps ? steps : 1u), mh;
    int32_t gate = sw * t->p[P_AGATE] / 64, late = (int32_t)ui_clamp(t->p[P_ASWING], 0, 100) * sw / 200;
    uint16_t mc = mode ? c : col_shade(c, 3u);          /* (OFF: the pattern UP would play, shaded) */
    for (i = 0; i < cnt; i++) {
        lo = nt[i] < lo ? nt[i] : lo;
        hi = nt[i] > hi ? nt[i] : hi;
    }
    hi += 12u * (oct - 1u);
    span = hi > lo ? (int32_t)(hi - lo) : 1;
    mh = (bot - top - 4) / (span + 1);
    mh = mh < 3 ? 3 : mh > 12 ? 12 : mh;
#define ARPY(n) (bot - 2 - (int32_t)((n) - lo) * (bot - top - 4) / span)
    for (i = 0; i < len; i++)                           /* the guide lines: every pitch it plays */
        cv_rect(2, ARPY(nt[i % cnt] + 12u * (i / cnt)), 234, 1, C_LINE);
    for (b = 0; b < 4u; b++)                            /* the beats */
        cv_rect(2 + (int32_t)b * 59, bot + 1, 1, 3, C_LINE);
    cv_hline(bot + 1, C_LINE);
    for (i = 0; i < steps; i++) {
        uint32_t k = i + 1u, j, cyc = len > 1u ? 2u * len - 2u : 1u, h = k * 2654435761u;
        int32_t x = 2 + (int32_t)i * 236 / (int32_t)steps + ((i & 1u) ? late : 0);
        j = mode == 2u ? len - 1u - k % len : mode == 3u ? (k % cyc < len ? k % cyc : cyc - k % cyc) :
            mode == 4u ? (h >> 16) % len : k % len;
        if (mode == 6u) {                               /* BASS: the lowest, then the others in turn (as arp_next) */
            uint32_t low = 0, no, q = i, m, x = 0;
            for (m = 1; m < cnt; m++)
                low = nt[m] < nt[low] ? m : low;
            no = (cnt - 1u) * oct;
            if ((q & 1u) && no) {
                uint32_t r = (q >> 1) % no, o = r / (cnt - 1u), w = r % (cnt - 1u);
                for (m = 0, x = 0; m < cnt; m++)
                    if (m != low && x++ == w)
                        break;
                j = o * cnt + m;
            } else {
                j = low;
            }
        }
        cv_rect(x, ARPY(nt[j % cnt] + 12u * (j / cnt)) - mh / 2, gate > 1 ? gate : 1, mh,
                (int32_t)((h >> 8) % 127u) >= t->p[P_APROB] ? C_DIM : mc);
    }
#undef ARPY
}
static void graph_steps(uint16_t col)                    /* the pattern: every step over its length */
{
    const track_t *t = TSEL;
    uint32_t len = (uint32_t)ui_clamp(t->p[P_SLEN], 1, NSTEP), i;
    for (i = 0; i < len; i++) {
        int32_t rows = len > 32u ? 2 : 1, rh = (GRAPH_H - 16 - 6 * (rows - 1)) / rows, x = 4 + (int32_t)(i % 32u) * 7,
                y = i < 32u ? 8 : 14 + rh;
        rh = rh < 12 ? 12 : rh > 64 ? 64 : rh;
        cv_box(x, y, 5, rh, trk_on_step(song.sel, i) ? col : C_BLACK);
    }
}
#if FELUCCA_INS_GATER
/* GATER (SOUND > GATER; insfx/gater.c igt_profile): the pattern's 16 steps as a strip (a pulse lit), under it the gate's
 * gain as DEPTH and SHAPE make it (a shut step stays as high as 127 - DEPTH, the ramps as long as SHAPE), under that the
 * step the gate is at now, white. Off (DEPTH 0): the gate it would be, dim, no playhead. 224 px, 14 a step, from x 8 */
#define GT_X0 8
static void graph_gater(uint16_t col)
{
    const track_t *t = TSEL;
    uint8_t g[IGT_PN];
    uint32_t i, k, on = t->p[P_TGATE] > 0, pat = IGT_PAT[(uint32_t)t->p[P_TGPAT] % IGT_NPAT], cur = igt_step(song.sel);
    int32_t top = GR_TOP, bot = GR_BOT - 6, y0 = top + 8, h = bot - y0, run;
    uint16_t c = on ? col : C_DIM;
    if (h < 8)
        return;
    igt_profile(t, g);
    for (k = 0; k < 16u; k++) {                         /* the steps: the pattern */
        int32_t x = GT_X0 + (int32_t)k * (int32_t)IGT_PW;
        cv_rect(x, top, 12, 4, pat >> k & 1u ? c : C_LINE);
        if (!(k & 3u))
            cv_rect(x - 1, bot + 1, 1, 3, C_LINE);      /* (the beats) */
    }
    cv_line(GT_X0 - 2, bot + 1, GT_X0 + (int32_t)IGT_PN + 1, bot + 1, C_LINE);
    for (i = 0; i < IGT_PN; i += (uint32_t)run) {       /* the gain: runs of one height */
        int32_t hh = h * g[i] / 255;
        for (run = 1; i + (uint32_t)run < IGT_PN && h * g[i + (uint32_t)run] / 255 == hh; run++)
            ;
        if (hh)
            cv_rect(GT_X0 + (int32_t)i, bot - hh + 1, run, hh, c);
    }
    if (on)
        cv_rect(GT_X0 + (int32_t)cur * (int32_t)IGT_PW, bot + 3, 12, 3, C_WHITE);
}
#endif
/* the drum lane: its name big in its source's colour, its sound under it (the lane's pages: they edit it); the SOUND
 * row on DR itself (kit): the kit big in its kind's colour, its style (what PRESETS steps there) */
static void graph_lane_of(int kit)
{
    uint32_t l = lane_selected();
    int32_t ny = GRAPH_H >= 58 ? 6 + (GRAPH_H - 58) / 2 : 6;     /* (a taller picture: the name and kit in the middle) */
    char acc[16] = "+";                                 /* the ACCENT lane: no sound, it raises the hits by its amount */
    const char *sub = kit ? drum_kit_style() : lane_snd() ? lane_sound_name(l) : acc;
    if (!kit && !lane_snd()) {
        fmt_int(acc + 1, TDRUM->p[P_DACC]);
        str_app(acc, " to the hits", sizeof acc);
    }
    cv_text(4, ny, &FONT_L, kit ? drum_kit_name() : lane_name(l), kit ? kit_col() : op_lane_col(l));
    if (GRAPH_H >= 58)
        cv_texts(4, 40 + ny - 6, sub, C_GRAY);
    else                                                /* (2x2: beside the name, at the right) */
        cv_texts(236 - text_ws(sub), 22, sub, C_GRAY);
}
static void graph_lane(void) { graph_lane_of(0); }
/* ---- the drum track's ENV: the picked lane's envelope as the drums run it (SLOOP's ui_drums.c graph_dsnd, its maths
 * copied: this UI does not call into ui/sloop). The level over the sound's length in the lane's colour (synthesised:
 * the body and the noise as they hold and decay, CLICK a tick at the start; a sample: its peaks with DECAY; an X0X
 * model: a sketch of its decay as set), the pitch drop (BEND) in white, the length in the label row. A LEVEL-only sound
 * (the 909's rim shot) says so */
#define DENV_W 232
static int32_t denv_tx;                                  /* the label row: where the source's tag starts (denv_time ends before it) */
static void denv_head(uint32_t l, const char *right)
{
    cv_texts(4, GR_TOP, lane_name(l), op_lane_col(l));
    denv_tx = 236 - text_ws(right);
    cv_texts(denv_tx, GR_TOP, right, C_GRAY);
}
static void denv_time(uint32_t ms)                      /* the length, in the label row before the tag (the audit's #32: never on the baseline) */
{
    char b[12];
    fmt_int(b, (int32_t)ms);
    str_app(b, "ms", sizeof b);
    cv_texts(denv_tx - 8 - text_ws(b), GR_TOP, b, C_GRAY);
}
#if DRUM_X0X
static void denv_x0x(uint32_t l, uint32_t kit, const int8_t *o, int32_t y0, int32_t h, uint16_t c)
{
    int32_t dk = (o ? o[DE_DECAY] : 0) + (int32_t)x0x_var_decay(kit, l), w = 6 + (64 + dk) * 3 / 4, x, y;
    for (x = 0; x < DENV_W; x++) {
        y = h * 1024 / (1024 + x * 1024 / (w > 1 ? w : 1));   /* (1 / (1 + t / w): no exp here) */
        cv_line(x + 4, y0 + h, x + 4, y0 + h - y * y / h, c);
    }
}
#endif
static void denv_sample(uint32_t l, uint32_t usr, const int8_t *o, int32_t y0, int32_t h, uint16_t c)
{
    const smp_zone_t *z = 0;
    uint32_t pos = 0, end = 0, k = o && o[DE_DECAY] < 0 ? DECAY_K[ui_clamp(127 + 2 * o[DE_DECAY], 0, 127)] : 0u;
    uint32_t i, n, per, rate, x;
    int32_t e = 32767, pk[DENV_W], mx = 1;
    voice_t v;
    int32_t (*next)(const smp_zone_t *, voice_t *, int) = FAR(sample_next);
#if FELUCCA_DRUM_USR
    if (usr)
        z = dl_usr_zone(l, usr, &pos, &end);
#endif
    if (!usr && drum_set() >= 0) {
        const smp_set_t *set = &SMP_SETS[drum_set()];
        for (i = 0; i < set->nz; i++)
            if (LANE_NOTE_OF(l) >= SMP_ZONES[set->z0 + i].lo && LANE_NOTE_OF(l) <= SMP_ZONES[set->z0 + i].hi)
                z = &SMP_ZONES[set->z0 + i];
        end = z ? z->n : 0u;
    }
    if (!z || end <= pos)
        return;
    memset(&v, 0, sizeof v);
    for (i = 0; i < pos; i++)                           /* (the start: decoded as dl_tick does) */
        next(z, &v, 0);
    n = end - pos;
    per = (n + DENV_W - 1u) / DENV_W;
    for (x = 0; x < DENV_W; x++) {
        int32_t m = 0;
        for (i = 0; i < per && pos < end; i++, pos++) {
            int32_t s = next(z, &v, 0);
            s = mulq15(s < 0 ? -s : s, e);
            m = s > m ? s : m;
            if (k)
                e = (int32_t)(((uint32_t)e * k) >> 16);
        }
        pk[x] = m;
        mx = m > mx ? m : mx;
    }
    for (x = 0; x < DENV_W; x++)
        if (pk[x])
            cv_line((int32_t)x + 4, y0 + h, (int32_t)x + 4, y0 + h - pk[x] * h / mx, c);
    rate = ((z->rate ? z->rate : 65536u) >> 4) * FS >> 12;   /* the length played: n samples at its rate, TUNE */
    denv_time(n * 1000u / (rate ? rate : 1u) * 65536u / pow2_q16(dl_tune(l) * 16));
}
static void denv_synth(uint32_t l, uint32_t kit, const int8_t *o, int32_t y0, int32_t h, uint16_t c)
{
    int32_t semi;
    dsnd_t snd;                                         /* (on the stack: no RAM kept for a picture) */
    const dsnd_t *d = &snd;
    uint32_t ka, kn, kp, j, blocks, per, hold, nhold, bend, x;
    int32_t a0, n0, pk, a, n, pe = 32767, px = 4, py = y0 + h, bot = y0 + h;
#if FELUCCA_DRUM_EDIT
    dsnd_t ed;
#endif
    FAST_CALL(seq, ds_unpack)(&snd, DS_SND(ds_kit(kit), ds_lane(LANE_NOTE_OF(l), &semi)));
#if FELUCCA_DRUM_EDIT
    if (o) {
        de_synth(&ed, d, o);
        d = &ed;
    }
#else
    (void)o;
#endif
    ka = ds_k32(d->decay), kn = ds_k32(d->ndec), kp = ds_k32(d->btime);
    a0 = d->wave ? (int32_t)d->tlev * 258 : 0, n0 = (d->src & 15u) ? (int32_t)d->nlev * 258 : 0;
    pk = a0 > n0 ? a0 : n0;
    pk = pk ? pk : 1;
    bend = d->bend > 36u ? 36u : d->bend;
    a = a0, n = n0, hold = ds_blocks(d->hold), nhold = ds_blocks(d->nhold);
    for (blocks = 0; blocks < FS * 4u / CTL && (hold || nhold || a > pk / 64 || n > pk / 64); blocks++) {
        if (hold) hold--; else a = (int32_t)(((uint32_t)a * ka) >> 16);
        if (nhold) nhold--; else n = (int32_t)(((uint32_t)n * kn) >> 16);
    }
    per = blocks / DENV_W + 1u;
    a = a0, n = n0, hold = ds_blocks(d->hold), nhold = ds_blocks(d->nhold);
    for (x = 0; x < DENV_W; x++) {
        int32_t lv = a > n ? a : n, yp = bot - pe * h / 32767 * (int32_t)bend / 36;
        cv_line((int32_t)x + 4, bot, (int32_t)x + 4, bot - lv * h / pk, c);
        if (bend && x)
            cv_line(px, py, (int32_t)x + 4, yp, C_WHITE);
        px = (int32_t)x + 4;
        py = yp;
        for (j = 0; j < per; j++) {
            if (hold) hold--; else a = (int32_t)(((uint32_t)a * ka) >> 16);
            if (nhold) nhold--; else n = (int32_t)(((uint32_t)n * kn) >> 16);
            pe = (int32_t)(((uint32_t)pe * kp) >> 16);
        }
    }
    if (d->click)                                       /* CLICK: the attack's tick, as tall as it is loud */
        cv_rect(4, bot - (int32_t)d->click * h / 127, 2, (int32_t)d->click * h / 127, C_WHITE);
    denv_time(per * DENV_W * CTL * 1000u / FS);
}
#if FELUCCA_DS_PLAITS
/* a synthesised lane's tag: the Plaits model its sound plays (kit PLAITS: drum_plaits.c KPUNC, SCRAK), else SYN */
static const char *denv_syn_tag(uint32_t l, uint32_t kit)
{
    int32_t semi;
    dsnd_t snd;
    uint32_t w;
    FAST_CALL(seq, ds_unpack)(&snd, DS_SND(ds_kit(kit), ds_lane(LANE_NOTE_OF(l), &semi)));   /* (the sound is packed: drum_synth.c) */
    w = snd.wave;
    return w == DW_PKICK ? "KPUNC" : w == DW_PSNARE ? "SCRAK" : "SYN";
}
#else
#define denv_syn_tag(l, kit) "SYN"
#endif
#if DL_ANY
static void graph_denv(void)
{
    uint32_t l = lane_selected(), usr = dl_usr_of(l), kit = dl_kit_of(l, drum_kit());
    const int8_t *o = dl_ofs(l);
    const char *tg = usr ? "SMP" : kit < DRUM_SAMPLED ? "SMP" : DRUM_IS_SYNTH(kit) ? denv_syn_tag(l, kit) : "X0X";
    int32_t y0 = GR_TOP + 16, h = GR_BOT - y0;
    uint16_t c = lane_col(l);
    cv_hline(GR_BOT + 1, C_LINE);
    denv_head(l, tg);
    if (!dsnd_has_env(l)) {
        cv_texts(4, y0 + (h > 14 ? (h - 14) / 2 : 0), "No envelope: level only", C_GRAY);
        return;
    }
    if (h < 8)
        return;
#if DRUM_X0X
    if (!usr && x0x_show(kit, l)) {
        denv_x0x(l, kit, o, y0, h, c);
        return;
    }
    if (!usr && DRUM_IS_X0X(kit))
        kit = x0x_standin(kit);                         /* (a note the machine lacks: the stand-in's sound) */
    if (!usr && kit >= DRUM_KITS)
        return;                                         /* (none: an X0X-only build, the note silent) */
#endif
    if (usr || kit < DRUM_SAMPLED || !DRUM_DS)
        denv_sample(l, usr, o, y0, h, c);
    else
        denv_synth(l, kit, o, y0, h, c);
}
#endif

/* what the graphs read beyond the cursor row's cells (those are in the list's signature already): the scale, the
 * FX bypass and the slots' sends, the LFO's wave and phase, the lane, the pattern's steps */
static uint32_t graph_sig(void)
{
    const track_t *t = TSEL;
    uint32_t h = (uint32_t)lane_sel ^ (uint32_t)t->p[P_ROOT] << 4 ^ (uint32_t)t->p[P_SCALE] << 8 ^ trk_len(t) << 16, i;
    h = h * 31u + (uint32_t)t->p[P_AMODE] + 8u * (uint32_t)t->p[P_ARATE] + 64u * (uint32_t)t->p[P_AOCT] +
        512u * (uint32_t)t->p[P_AGATE] + 65536u * (uint32_t)t->p[P_ASWING] + 8388608u * (uint32_t)t->p[P_AORDER] +
        (uint32_t)t->p[P_APROB] * 977u;
    for (i = 0; i < t->nheld && i < 16u; i++)           /* (ARP: the notes held) */
        h = h * 31u + t->held[i];
    h = h * 31u + t->nheld;
    h ^= (uint32_t)t->p[P_FXOFF] << 24 ^ (uint32_t)t->p[P_LWAVE] << 26 ^ (uint32_t)t->p[P_LPHASE] << 12;
    h = h * 31u + (uint32_t)t->p[P_L2WAVE] * 5u + (uint32_t)t->p[P_L2POL];   /* (LFO 2's wave and its POL) */
    h = h * 31u + (uint32_t)t->p[P_L1POL] * 3u + (uint32_t)t->p[P_L2PHS] * 7u;   /* (LFO's POL, LFO 2's PHS: issue 129) */
    for (i = 0; i < 4u; i++)
        h = h * 31u + (uint32_t)(fx_needle(GR_FX, i) + 1) * 7u + (uint32_t)(fx_needle(GR_INS, i) + 1) * 131u + ins_slot[song.sel % NTRK][i & 1u] * 977u + fxi_state(song.sel, i & 1u) * 7919u;
    for (i = 0; i < NSTEP; i++)
        h = h * 3u + trk_on_step(song.sel, i);
#if FELUCCA_INS_GATER
    h = h * 31u + (t->p[P_TGATE] > 0 ? igt_step(song.sel) + 1u : 0u);   /* (GATER's playhead) */
#endif
    h = h * 31u + drum_kit() + smp_user_gen * 131u + (lane_snd() ? dl.src[lane_selected()] : 0u);   /* (the lane's envelope: graph_denv) */
    for (i = 0; lane_snd() && i < DE_N; i++)
        h = h * 31u + (uint8_t)dl.ofs[lane_selected()][i];
    if (lane_snd())
        h = h * 31u + dlfo_get(lane_selected())->wave * 128u + dlfo_get(lane_selected())->phase;   /* (a lane's LFO wave) */
    return h;
}
/* (noinline: a call from list_paint, which is smaller without it inlined) */
static __attribute__((noinline)) void draw_sound_graph(const page_t *pg)
{
    uint16_t col = trk_col(song.sel);
    switch (pg->graph) {
    case GR_ADSR:
    case GR_ENV2:
        graph_adsr(pg, col);
        break;
    case GR_LFO:
    case GR_LFO2:
        graph_lfo(pg, col);
        break;
    case GR_FX:
    case GR_INS:
        graph_fx(pg, col);
        break;
    case GR_SCALE:
        graph_scale(col);
        break;
    case GR_STEPS:
        graph_steps(col);
        break;
    case GR_ARP:
        graph_arp(col);
        break;
#if FELUCCA_INS_GATER
    case GR_GATE:
        graph_gater(col);
        break;
#endif
    default:
#if DL_ANY
        if (pg->scope == SC_DSND && pg->fam == FAM_ENV)
            graph_denv();                               /* (the drum track's ENV: the lane's envelope) */
        else
#endif
        if (pg->fam == FAM_FX && pg->scope != SC_DSND)
            graph_fx(pg, col);                          /* (an FX page with no picture of SLOOP's: its own needles, #31) */
        else
            graph_lane();
        break;
    }
}

/* ---- the modal and the toast, over the panel */
static uint16_t target_col(const char *s)               /* a track named: its colour (the engine's, the kit's) */
{
    uint32_t i;
    for (i = 0; i < NTRK; i++)
        if (str_eq(s, trk_tag(i)))
            return trk_col(i);
    return C_HI;
}
/* the large face with lower case: FONT_L is FONT_S's glyphs at 2x but stops at '_' (gfx.c folds a..z to capitals),
 * so sentence case needs FONT_S's range; made here, not in the generated font that SLOOP's UI draws with */
static const felucca_font_t *font_big(void)
{
    static felucca_font_t f;
    if (!f.scale) {
        f = FONT_L;
        f.last = FONT_S.last;
    }
    return &f;
}
/* the question in the large font: one line, "Clear DR?", its target in its colour, when it fits; else the verb
 * ("Save?") over its target ("Project 1", in the small font when even that is too wide); sentence case as drawn */
static void modal_words(char *v, char *a, char *q)      /* the verb, its target and the one-line question as drawn */
{
    op_case(v, ui.arm_verb, sizeof ui.arm_verb);
    if (ui.arm_raw) {                                   /* a device's name: as advertised, only the verb is cased */
        uint32_t n;
        str_cpy(a, ui.arm_arg, sizeof ui.arm_arg);
        str_cpy(q, v, sizeof ui.arm_q);
        n = str_len(q);
        q[n - 1u] = ' ';                                /* ("Forget? " + name + "?") */
        str_cpy(q + n, a, sizeof ui.arm_q - n);
        str_app(q, "?", sizeof ui.arm_q);
    } else {
        op_case(a, ui.arm_arg, sizeof ui.arm_arg);
        op_case(q, ui.arm_q, sizeof ui.arm_q);
    }
}
static void modal_frame(uint16_t fr)                    /* the modal's box over the panel, framed in fr (a paint: cv_whole) */
{
    cv_rect(8, 1, 224, MODAL_H - 2, fr);
    cv_rect(11, 4, 218, MODAL_H - 8, OP_SURF);
}
static void modal_paint(void)                           /* (once a pass: draw_modal) */
{
    char v[sizeof ui.arm_verb], a[sizeof ui.arm_arg], q[sizeof ui.arm_q];
    const felucca_font_t *fl = font_big(), *ft;
    uint16_t fr = ui.arm_danger ? C_ERR : C_WARN, tc = target_col(ui.arm_arg);
    modal_words(v, a, q);
    ft = text_w(fl, a) <= MODAL_W ? fl : &FONT_S;
    modal_frame(fr);                                    /* the frame: red destroys, amber the rest */
    if (a[0] && text_w(fl, q) <= MODAL_W) {
        int32_t x;
        v[str_len(v) - 1u] = ' ';                       /* "Clear? " -> "Clear " (the "?" goes after the target) */
        if (!ui.arm_raw && a[0] >= 'A' && a[0] <= 'Z' && a[1] >= 'a' && a[1] <= 'z')
            a[0] = (char)(a[0] + 32);                   /* (one sentence: "New project?"; "Init T1?" keeps T1) */
        x = cv_text(120 - text_w(fl, q) / 2, 30, fl, v, C_WHITE);
        x = cv_text(x, 30, fl, a, tc);
        cv_text(x, 30, fl, "?", C_WHITE);
    } else {
        cv_text_mid(12, fl, v, C_WHITE);
        cv_text_mid(50, ft, a, tc);
    }
    if (ui.arm_stop)                                    /* (a load while playing: stopped, loaded, played again) */
        cv_texts(120 - text_ws("Audio stops shortly") / 2, MODAL_H - 44, "Audio stops shortly", C_WARN);
    cv_texts(24, MODAL_H - 21, "Home no", C_GRAY);   /* (as the panel: HOME left of SAVE; over the box's foot) */
    cv_texts(216 - text_ws("Save yes"), MODAL_H - 21, "Save yes", C_WHITE);
}
static void draw_modal(void) { cv_whole(OP_PY, MODAL_H, C_BLACK, modal_paint); }
static struct {
    char m[sizeof ui.msg];
    int32_t w;
    uint16_t col;
} tst;                                                  /* what toast_paint draws (draw_toast) */
static void toast_paint(void)
{
    cv_rect(0, 0, tst.w, 36, tst.col);
    cv_rect(2, 2, tst.w - 4, 32, OP_SURF);
    cv_texts(12, 10, tst.m, C_WHITE);
}
static void draw_toast(void)                             /* the result of a confirmed action: small, in the middle */
{
    char *m = tst.m;
    int32_t w;
    if (ui.toast_col)                                   /* a preset, a kit, a lane's sound: its name as stored */
        str_cpy(m, ui.msg, sizeof tst.m);
    else
        op_case(m, ui.msg, sizeof tst.m);               /* our words: "T1 cleared" */
    w = text_ws(m) + 24;
    uint32_t st = ui.msg_st ? ui.msg_st : msg_status(ui.msg);   /* (the whole message: "DR CLEARED" is green) */
    w = w > 236 ? 236 : w;
    tst.w = w;
    tst.col = ui.toast_col ? ui.toast_col : st ? C_STATUS[st & 3u] : C_HI;   /* (a preset: its engine's) */
    cv_whole_w((uint32_t)(120 - w / 2), OP_PY + 44u, (uint32_t)w, 36, C_BLACK, toast_paint);   /* (36 rows: in passes at 31) */
}
/* PLAY under Link waiting for the session's bar (op_wifi.c wf_link_count sets it: the beats left, 4 .. 1; 0 none): the
 * count over the whole screen under the header, the cards too, as PAGE_LINES' four lines take it: "Link start in" in their
 * large face, the digit as tall as the rest holds (op_overlay 6; the user, 2026-11-08: "it could be in the center of the
 * screen, bigger", "make it same size as 4 line layout") */
static uint8_t lk_count;
#define LK_Y OH_HEAD                                    /* the header's foot: the count takes the screen from there */
#define LK_H (OP_FOOT_Y - OH_HEAD)                      /* to the help band (or the screen's foot) */
#define LK_TOP 6                                        /* "Link start in": its line, then the digit under it */
/* the digit drawn as seven bars (a, b, c, d, e, f, g: top, top right, bottom right, bottom, bottom left, top left, middle),
 * not a font: the release's faces (fm1-base's gen_font.py, barlow) do not scale, and its largest is 32 rows (2026-11-08,
 * the user on the FM-1: the label grew, the number did not) */
static const uint8_t LK_SEG[10] = {0x3F, 0x06, 0x5B, 0x4F, 0x66, 0x6D, 0x7D, 0x07, 0x7F, 0x6F};   /* bit 0 a .. bit 6 g */
static void lk_digit(int32_t x, int32_t y, int32_t w, int32_t h, uint32_t n, uint16_t c)
{
    int32_t t = w / 5, m = y + (h - t) / 2;             /* the bars' thickness; the middle bar's row */
    uint32_t s = LK_SEG[n % 10u];
    if (s & 0x01u) cv_rect(x, y, w, t, c);
    if (s & 0x02u) cv_rect(x + w - t, y, t, m - y + t, c);
    if (s & 0x04u) cv_rect(x + w - t, m, t, y + h - m, c);
    if (s & 0x08u) cv_rect(x, y + h - t, w, t, c);
    if (s & 0x10u) cv_rect(x, m, t, y + h - m, c);
    if (s & 0x20u) cv_rect(x, y, t, m - y + t, c);
    if (s & 0x40u) cv_rect(x, m, w, t, c);
}
static void lk_paint(void)
{
    const felucca_font_t *fl = font_big();
    int32_t top = LK_TOP + (int32_t)fl->h + 8, h = LK_H - top - 8, w = h * 5 / 8;
    cv_text_mid(LK_TOP, fl, "Link start in", C_GRAY);
    if (h > 20)
        lk_digit(120 - w / 2, top, w, h, lk_count, C_HI);
}
static void draw_link_count(void) { cv_whole(LK_Y, LK_H, C_BLACK, lk_paint); }
/* A Launchpad pad action's message (op_state.c ui_lpmsg; op_overlay 7): the whole screen under the header, as the Link count, in
 * the large face the four-line pages take (font_big), centred, sentence case as the toast ("Scale dorian"). More than a line wide:
 * broken at the spaces (greedy, up to LPM_LINES lines; a word wider than a line is cut where the line ends), the block centred
 * in the band. Drawn once (a pass of cv_whole's canvas); the screen behind is drawn again in place when it ends (op_frame_draw
 * clears the bands' signatures, never the LCD) */
#define LPM_LINES 4
#define LPM_W 232                                       /* the text's room across (4 px a side) */
static struct {
    char l[LPM_LINES][OP_LPMSG_MAX];
    uint8_t n;
    uint16_t col;
} lpm;                                                  /* what lpm_paint draws (lpm_prepare) */
static void lpm_prepare(void)
{
    const felucca_font_t *fl = font_big();
    char c[OP_LPMSG_MAX];
    uint32_t i = 0, st = msg_status(lpm_txt);
    op_case(c, lpm_txt, sizeof c);
    lpm.n = 0;
    lpm.col = st ? C_STATUS[st & 3u] : C_WHITE;
    while (c[i] && lpm.n < LPM_LINES) {
        char *l = lpm.l[lpm.n];
        uint32_t n = 0, brk = 0;                        /* the line's length; where its last space was */
        while (c[i] == ' ')
            i++;
        while (c[i] && n + 1u < sizeof lpm.l[0]) {
            l[n] = c[i];
            l[n + 1u] = 0;
            if (text_w(fl, l) > LPM_W && n)
                break;                                  /* (one more character would not fit) */
            if (c[i] == ' ')
                brk = n;
            n++;
            i++;
        }
        l[n] = 0;
        if (c[i] && c[i] != ' ' && brk) {               /* cut inside a word: back to the last space */
            i -= n - brk;
            l[brk] = 0;
            n = brk;
        }
        while (n && l[n - 1u] == ' ')
            l[--n] = 0;
        if (n)
            lpm.n++;
    }
}
static void lpm_paint(void)
{
    const felucca_font_t *fl = font_big();
    int32_t lh = (int32_t)fl->h + 6, y = (LK_H - (int32_t)lpm.n * lh + 6) / 2, k;
    for (k = 0; k < lpm.n; k++, y += lh)
        cv_text_mid(y, fl, lpm.l[k], lpm.col);
}
static void draw_lpmsg(void)
{
    lpm_prepare();
    cv_whole(LK_Y, LK_H, C_BLACK, lpm_paint);
}
#if FELUCCA_BLE && BLE_CEN_PAIR
/* a Bluetooth pairing waiting for the other device's user to type the code, the devices list not on screen (the search
 * for LAST runs while the list is closed: a Mac or phone that lost the bond is paired afresh then, with the code; the list
 * shows the code in its own panel): the code over the panel, whatever screen is up, until the pairing ends (op_overlay 4).
 * The user's report of 2026-10-18: the Mac asked for a PIN, nothing showed on the FM-1 */
static int op_code_on(void) { return ble_connect_passkey() != BLE_NO_PASSKEY && !dev_listing(); }
static uint32_t ble_code_sig(void) { return ble_connect_passkey(); }   /* (draw_overlay: drawn again for a new code) */
static void code_paint(void)                            /* (once a pass: draw_code) */
{
    char d[7], nm[BLE_NAME_MAX + 12u];
    const felucca_font_t *fl = font_big();
    pk_digits(d, ble_connect_passkey());
    str_cpy(nm, "Type it on ", sizeof nm);
    ble_connect_name(nm + str_len(nm));                 /* (the name as advertised) */
    while (nm[0] && text_ws(nm) > MODAL_W)
        nm[str_len(nm) - 1u] = 0;
    modal_frame(C_HI);                                  /* (a frame as the modal's: nothing to answer here) */
    cv_text_mid(12, &FONT_S, "Bluetooth code", C_GRAY);
    cv_text_mid((int32_t)MODAL_H / 2 - 10, fl, d, C_WHITE);
    cv_text_mid(MODAL_H - 26, &FONT_S, nm, C_GRAY);
}
static void draw_code(void) { cv_whole(OP_PY, MODAL_H, C_BLACK, code_paint); }
#else
#define op_code_on() 0
#define ble_code_sig() 0u
static void draw_code(void) {}
#endif
