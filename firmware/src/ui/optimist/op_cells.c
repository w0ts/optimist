/* SPDX-License-Identifier: GPL-3.0-only */
/* Cells and the rows made of today's pages (docs/UI-OPTIMIST-DESIGN.md 2.1 The knobs, 4.3 SOUND): a row is up to four
 * cells, a cell a value a knob turns (by its descriptor: core/params.c TP, GP, the engines' edit[], the drum lanes'
 * DSD), an action YES does, a row YES enters, or a read-out. The SOUND screen's rows are the selected track's
 * PAGES (params.c), in their order, as page_shown and page_for_drum leave them for this track; the drum track's are
 * the selected lane's (drums/dsnd_desc.c lane_sel). The FX screen's are the global effects' pages. */
enum { CK_NONE, CK_VAL, CK_RO, CK_ACT, CK_ENTER };
/* every value is drawn with a form beside its number (the user, 2026-10-08: "almost no place should have a number
 * value with no graph representation"), chosen from its range alone (op_draw.c draw_gauge):
 *   GK_BAR   unipolar, filled from the left          GK_BIP   bipolar (min < 0 < max), from the centre
 *   GK_DOTS  a list of up to 12 entries: one lit     GK_POS   a longer list: a tick at its place
 *   GK_PILL  on / off (two entries): filled or empty GK_NONE  text only (names, actions) */
enum { GK_NONE, GK_BAR, GK_BIP, GK_DOTS, GK_POS, GK_PILL };
#define OP_RESET 0x7FFF                 /* a turn's steps: the value back to its default (SHIFT held + the knob) */
#define OP_MAXROWS 40u
static int op_global_go(uint32_t id);                  /* op_screens.c: the GO buttons of the PROJECT and SOUND screens */

typedef struct {
    const char *label;                  /* the card's label (0: an empty cell) */
    char val[(WIFI_UI || UNET_UI) ? 16 : 14];        /* the value as text */
    const char *unit;
    uint8_t kind;                       /* CK_* */
    uint16_t col;                       /* the value's colour, 0 = the palette's */
    const param_desc_t *d;              /* a value by its descriptor: what a turn steps */
    int16_t *vp;
    uint8_t mark;                       /* an event on the step held (STEP: op_step.c): 1 a lock, 2 a hold, a mark */
    uint8_t gk;                         /* its form (GK_*) over gmin..gmax, at gv */
    int16_t gmin, gmax, gv;
    uint8_t ak;                         /* the actual value's bar (op_effval.c, the cards only): its form, GK_NONE none */
    int16_t amin, amax, av;             /* ... over amin..amax, at av */
    uint8_t pkbar;                      /* 1: a read-out INFO draws with its bar (gmin..gmax at gv) and the peak-hold ticks: */
    int16_t hold[2];                    /* ... the bright one, the dim one (INFO's CPU lines: the 10 s peak and the one since boot) */
    uint8_t dim;                        /* drawn dim: a slot with no instance left (fxi.c, FULL / in use) */
    const char *hlp;                    /* a help key (op_help.c, ctx INSERTS) before the label's: the limited types */
    const char *obj;                    /* an action's object on its card ("PROJECT"; the user, 2026-10-13: the card shows the verb) */
    uint8_t danger;                     /* an action that destroys or replaces: its verb in the alarm colour */
    uint8_t strike;                     /* a muted row's volume card: label and value struck through (op_draw.c) */
    uint8_t big;                        /* a settings line: its value in the large face where it fits (op_gldraw.c) */
    uint8_t dr;                         /* the drum track's own value, shown with a drum lane picked: drawn tagged "DR" (op_draw.c) */
#if WIFI_UI || UNET_UI
    uint8_t wide;                       /* a settings line's value of up to 15 characters, not 13 (WI-FI's address, USB ETH's reasons) */
#endif
} cell_t;

static void cell_clear(cell_t *c)
{
    memset(c, 0, sizeof *c);
    c->unit = "";
}
#if FELUCCA_SD_UI && FELUCCA_SD_STREAM
static const char *sdm_card_label(uint32_t k);          /* (storage/sd/sd_mode.c: the file SET / SRC plays on CARD) */
#if FELUCCA_SD_UI && FELUCCA_SD_STREAM
static int sdc_br_turn(const page_t *pg, uint32_t k, int32_t s);   /* op_sdbrowse.c: SET / a lane's SRC on SD: its knob the samples */
static int sdc_br_save(const page_t *pg, uint32_t k);  /* op_sdbrowse.c: SAVE there: samples <-> source */
#endif
#endif
static __attribute__((noinline)) void cell_val(cell_t *c, const char *s) { str_cpy(c->val, s, 14); }   /* (42 sites; 13 characters, the field of a WIFI_UI build too: WI-FI's SIGNAL fills it whole) */
/* an action's card: the verb is its val when set, else its label (the list's narrow columns draw the label); the small
 * label above is obj, else the label over a val, else none (op_draw.c act_text) */
static __attribute__((noinline)) void cell_act(cell_t *c, const char *obj, const char *label, const char *verb, uint32_t danger)
{
    c->kind = CK_ACT;
    c->obj = obj;
    c->label = label;
    c->danger = (uint8_t)(danger != 0u);
    if (verb)
        cell_val(c, verb);
}
/* recording is a thing that runs, not one that destroys (style guide 7: red only destroys or replaces): green while it
 * records, amber (pending) while it waits for the first note or the bar; the song's REC: 2 recording, 1 armed */
static uint16_t rec_col(uint32_t recording, uint32_t waiting) { return recording ? C_OK : waiting ? C_WARN : 0; }
static uint16_t srec_col(void) { return rec_col(srec == 2u, srec == 1u); }
static int is_go(const param_desc_t *d)             /* a GO button: YES does it, a turn does nothing */
{
#if BP_SET_ANY
    if (pd_names(d) == N_BPGO)                             /* (ACID GEN > GEN) */
        return 1;
#endif
    return d->fmt == F_ENUM && pd_names(d) == N_GO;
}
/* a GO button that destroys or replaces work is red, card and modal alike (style guide 7): every one but a SAVE (into a
 * free slot: neutral) and the ACID line's GEN (a new line, the undo keeps the old one) */
static uint32_t go_danger(const param_desc_t *d) { return !str_eq(d->label, "SAVE") && !str_eq(d->label, "GEN"); }
static int is_toggle(const param_desc_t *d){ return d->fmt == F_ONOFF || (d->fmt == F_ENUM && d->max - d->min == 1); }
/* the form of a value v in min..max: a list (enum) or a number, by its range */
static void cell_gauge(cell_t *c, uint32_t list, int32_t min, int32_t max, int32_t v)
{
    c->gmin = (int16_t)min;
    c->gmax = (int16_t)max;
    c->gv = (int16_t)ui_clamp(v, min, max);
    c->gk = max <= min ? GK_NONE : list ? (max - min == 1 ? GK_PILL : max - min < 12 ? GK_DOTS : GK_POS)
                                        : min < 0 && max > 0 ? GK_BIP : GK_BAR;
}

/* the gauge of a parameter at v. LFO RATE (-LSYNC_N .. 127; a drum lane's and the kit's too): a free rate (0 .. 127) is
 * the bar from 0; a synced value (< 0, a division: 16BAR slowest .. 1/64) is the list form, its place lit, left to right
 * slow to fast (params.c lrate_rank: the stored order is not the length order past 4BAR) */
static void cell_gauge_d(cell_t *c, const param_desc_t *d, int32_t v)
{
    if (!is_lrate(d))
        cell_gauge(c, d->fmt == F_ENUM || d->fmt == F_ONOFF, d->min, d->max, enum_rank(d, v));   /* (a listed order: the place) */
    else if (v < 0)
        cell_gauge(c, 1, 0, LSYNC_N - 1, lrate_rank(v));
    else
        cell_gauge(c, 0, 0, d->max, v);
}

/* the drum track's level (G_DRLVL: drums.c drlvl_q15, linear to 100, on to +6 dB at 127) in dB as a synth track's LEVEL
 * reads (params.c F_DB): the nearest of LEVEL_Q12's half-dB steps (gen_tables.py), "OFF" at 0. val holds 14 */
static void drlvl_db(int32_t v, char *val, const char **unit)
{
    int32_t g = drlvl_q15(v) >> 3, i, best = 1;         /* (Q15 -> Q12) */
    if (v <= 0) {
        str_cpy(val, "OFF", 14);
        *unit = "";
        return;
    }
    for (i = 1; i < 128; i++)
        if ((LEVEL_Q12[i] > g ? LEVEL_Q12[i] - g : g - LEVEL_Q12[i]) < (LEVEL_Q12[best] > g ? LEVEL_Q12[best] - g : g - LEVEL_Q12[best]))
            best = i;
    fmt_fix(val, LEVEL_DB_X10[best], 1);
    *unit = "dB";
}
/* a song value (G_*) this build has (params.c cell_built: DUST, DUCK, FILT, the compressor...): what is not built never
 * shows as a card, anywhere (the audit's #22: the master's DUST on the mixer, the FX layer) */
static int g_built(uint32_t id)
{
    static const page_t P = {"", FAM_GLO, SC_GLOBAL, GR_NONE, {0xFF, 0xFF, 0xFF, 0xFF}};
    return cell_built(&P, id);
}
/* a list entry that names nothing ("----" an empty FX slot, "--" an empty kit slot): the cell says EMPTY, dim (style
 * guide 5, the audit's #7: one word for a slot with nothing in it; a list cell shows it "-", op_names.c) */
static void cell_empty_slot(cell_t *c)
{
    if (c->val[0] == '-' && c->val[1] == '-' && (!c->val[2] || (c->val[2] == '-' && c->val[3] == '-' && !c->val[4]))) {
        cell_val(c, "EMPTY");
        c->dim = 1;
    }
}
/* a cell from a descriptor and its value: none when the page does not show it (the knob's frame alone, no label, no
 * dash: style guide 6), an action for a GO button, a read-out for a value with no range (LIMIT > GR) */
static void cell_param(cell_t *c, const param_desc_t *d, int16_t *vp)
{
    cell_clear(c);
    if (!d || PARAM_HIDDEN(d) || !vp)
        return;
    c->label = d->label;
    c->d = d;
    c->vp = vp;
    if (is_go(d)) {
        const char *l = d->label;                       /* (the object and the verb a card shows; the label stays the list's) */
        cell_act(c, str_eq(l, "GEN") ? "ACID LINE" : "KIT", l, 0, go_danger(d));
        return;
    }
    c->kind = d->max == d->min ? CK_RO : CK_VAL;
    param_format(d, *vp, c->val, &c->unit);
    {
        uint32_t z = c->val[0] == '-' || c->val[0] == '+';   /* (".24" -> "0.24": a leading zero, style guide 5) */
        if (c->val[z] == '.' && str_len(c->val) + 2u <= sizeof c->val) {
            memmove(c->val + z + 1u, c->val + z, str_len(c->val + z) + 1u);
            c->val[z] = '0';
        }
    }
    if (pd_names(d) == ins_names || pd_names(d) == fxs_names) {   /* an insert's type, a slot's: its name as the cards name it */
        char b[16];                                     /* (DST -> DIST, FILT -> FILTER, CMP -> COMP: op_names.c) */
        cell_val(c, nm_card(c->val, 0, b, sizeof b));
    }
#if FELUCCA_SD_UI && FELUCCA_SD_STREAM
    if (pd_names(d) == SMP_ALL_NAMES && *vp == (int16_t)SMP_CARD && sdm_card_label(song.sel)[0])
        cell_val(c, sdm_card_label(song.sel));          /* (SET, SRC on CARD: the file's name, or MISSING) */
#if FELUCCA_SD_LANES && DL_SD_IX
    if (pd_names(d) == DS_SRC_NAMES && *vp == 1 && sdm_card_label(NPART + lane_selected() % DRUM_LANES)[0])
        cell_val(c, sdm_card_label(NPART + lane_selected() % DRUM_LANES));   /* (a lane's SRC on SD: its sample's name) */
#endif
#endif
    if (d->fmt == F_ENUM)
        cell_empty_slot(c);
    if (d->fmt == F_STEPS)
        c->unit = "steps";                              /* (the style guide's unit: never "ST", "STEP") */
    else if (d->fmt == F_FILT)
        c->unit = "";                                   /* ("LP20": the side and how far, no unit after it) */
    else if (d == &GP[G_DRLVL])
        drlvl_db(*vp, c->val, &c->unit);                /* (the drum track's LEVEL in dB, as the synths': style guide 4) */
    else if (d >= DSEND_DESC && d < DSEND_DESC + 3) {   /* a lane's REV DLY CHO (0 .. 31): in %, as every send reads */
        fmt_int(c->val, (*vp * 100 + (int32_t)DSEND_MAX / 2) / (int32_t)DSEND_MAX);
        c->unit = "%";
    }
    if (d >= FXS_DESC && d < FXS_DESC + FX_NSLOT) {     /* a master FX slot: its role in the unit's place (the user, */
        uint32_t t = fxs_slot[d - FXS_DESC];            /* 2026-10-12: "slot 1 is insert, right ? it is not clear"): */
        c->unit = t == FXT_CHO || t == FXT_DLY || t == FXT_REV ? "SEND" : t == FXT_NONE ? "" : "INS";   /* by type */
#if FXM_NEED
        if (fxm_refused(t)) {                           /* (its line refused by the arena: bypassed, kept, fx_arena.c) */
            c->unit = "FULL";
            c->dim = 1;
            c->strike = 1;
        }
#endif
    }
#if FXM_NEED && FELUCCA_FX_SLICER
    if (d == &TP[P_SLCR] && arb_sl_refused(vp)) {       /* (STUT's recording refused by the arena: bypassed, kept,
                                                         * core/arena_bufs.c) */
        c->unit = "FULL";
        c->dim = 1;
        c->strike = 1;
    }
#endif
    cell_gauge_d(c, d, *vp);
}

/* the long form of a value where the field is wide (the GLOBAL / SYSTEM list, the tempo panel): SYNC AUTO as "Auto: USB",
 * the clock it follows now (G_MIDI), a fixed SYNC as "Int" / "USB" / "TRS"; MIDI OUT and IN as words ("Keys" "Seq", "Notes" "Clock"). The cards keep
 * param_format's 5 characters ("A:USB", "KEYS"). 1: b (14) holds it */
static int value_long(const param_desc_t *d, int32_t v, char *b)
{
    /* (LINK: the clock MSRC_LINK 4, SYNC_LINK 5; both tables were one short until 2026-11-03: a Link clock read "Auto:
     * Int", the user: "it still says on both A:INT" while following Link) */
    static const char *const CK[5] = {"Auto: Int", "Auto: USB", "Auto: TRS", "Auto: BLE", "Auto: Link"};
    if (d == &GP[G_SYNC]) {                             /* a fixed clock: "Int", to match "Auto: Int" */
        static const char *const FX[6] = {"Int", "USB", "TRS", "", "BLE", "Link"};
        uint32_t m = (uint32_t)song.g[G_MIDI];
        str_cpy(b, v == SYNC_AUTO ? CK[m < 5u ? m : 0u] : FX[(uint32_t)v < 6u ? (uint32_t)v : 0u], 14);
        return 1;
    }
#if BP_SET_ANY
    if ((pd_names(d) == N_MOUT || pd_names(d) == N_MIN) && v >= 0 && v <= d->max) {   /* KEYS -> Keys */
        uint32_t i;
        str_cpy(b, pd_names(d)[v], 14);
        for (i = 1; b[i]; i++)
            b[i] = (char)(b[i] >= 'A' && b[i] <= 'Z' ? b[i] + 32 : b[i]);
        return 1;
    }
#endif
    return 0;
}

/* the sound a track plays, by name (b holds 14) */
#if FELUCCA_NB_LIST
static uint32_t nb_kind(const track_t *t);              /* storage/nbank.c */
static void nb_name(uint32_t kind, uint32_t k, char *nm);
#endif
#if FELUCCA_SD_UI
static const char *sdm_part_name(uint32_t k);           /* (storage/sd/sd_mode.c: a card preset's name) */
#endif
static void snd_name(uint32_t c, char *b)
{
    const track_t *t = &trk[c % NTRK];
    const engine_t *e = ENGINES[t->eng_req % NENGINES];
    if (T_SILENT(t)) {                                    /* a silent placeholder: no sound to name (core.h) */
        b[0] = 0;
        return;
    }
#if FELUCCA_NB_LIST
    if (!IS_DRUMK(c) && t == TSEL) {                   /* the engine's own collection (the FM6 voice packs, a received bank): the voice's name */
        uint32_t at, r, n = nb_list(&r, ~0u, &at);
        if (r < n) {
            nb_list(&r, r, &at);
            nb_name(nb_kind(t), at, b);
            return;
        }
    }
#endif
#if FELUCCA_SD_UI
    if (!IS_DRUMK(c) && sdm_part_name(c)) {
        str_cpy(b, sdm_part_name(c), 14);
        return;
    }
#endif
    if (IS_DRUMK(c))
        str_cpy(b, drum_kit_name(), 14);
    else if (user_of(t) < UP_SLOTS)
        up_name(user_of(t), b);
    else
        str_cpy(b, preset_name(t->eng_req % NENGINES, eng_first_playable(e) == PRESET_INIT ? PRESET_INIT : t->preset), 14);
}

/* ---- the drum lanes' values: the selected lane (SLOOP's ui_drums.c edits the lane played last) */
/* playing: a lane value's card shows the value heard (seq/auto_lane.c lane_heard: a lock of the step playing, else the
 * hold in force of the knob's motion; the overlay, the patch dl.ofs not written), so the next detent goes on from it,
 * as a synth card does from t->p, which the motion writes (motion.c). Was while recording only (the user, 2026-10-23:
 * "automation is ONLY visible when REC is on"). Stopped, or nothing in force: the patch, as stored (dsv[id] holds it) */
static void dsv_rec(uint32_t l, uint32_t id)
{
#if DLA_ON
    uint32_t m = l % DRUM_LANES;
    if (id >= DE_N || !song.playing)
        return;
    if ((dla.lm[m] >> id) & 1u)
        dsv[id] = dla.lv[m][id];
    else if ((dla.hm[m] >> id) & 1u)
        dsv[id] = dla.hv[m][id];
#else
    (void)l, (void)id;
#endif
}
/* a lane knob set lane l's value id to v (the SOUND rows SOUND, SOUND 2, ENV; the mixer's LEVEL CUT DRIVE): REC on the
 * drum track while playing records it as motion (lane_knob: a hold event, heard at once); 1 done so (the patch stays),
 * 0 the caller writes the patch as ever (and a hold in force on it let go, so the knob is heard) */
static int lane_value_rec(uint32_t l, uint32_t id, int32_t v)
{
#if DLA_ON && FELUCCA_MOTION
    int rc;
    if (id >= DE_N)
        return 0;
    rc = lane_knob(l, id, v);
    if (rc == 2) {
        motion_full = 0;                                /* (lane_knob raised it: said here, as page_set does) */
        ui_message("MOTION FULL");
    }
    return rc == 1 || rc == 2;
#else
    (void)l, (void)id, (void)v;
    return 0;
#endif
}
/* a drum lane's LFO (drums/lane_play.c, the user's D6: one a lane): the LFO button with a lane selected (not DR itself)
 * opens LFO (RATE WAVE PHS FADE) and LFO DEST (DEST AMT DEST2 AMT2). This UI's pages, not PAGES' (SLOOP's UI has none,
 * and stays as it is): SC_DSND values DL_LFO0 + DLF_* (op_dsnd_desc), in the page lists as NPAGES + i (op_pg) */
#define LANE_LFO_UI (DLFO_ON && DL_UI)
#define DL_LFO0 24u
#if LANE_LFO_UI
/* + LFO 2 and ENV2 (2026-10-18, lane_play.c: per hit), ids DL_LFO0 + DLF2_0 .., DL_LFO0 + DLE_0 .. */
/* + the kit's LFO and LFO 2 on DR itself (GRIDS_LFO, lane_play.c klfo: on the kit GRIDS' values), ids KL0 + 8 j + DLF_* */
#define KL0 0x58u
#define KLFO_PGN (KLFO_ON ? 4u : 0u)
static const page_t LANE_LFO_PG[6u + KLFO_PGN] = {{"LFO", FAM_LFO, SC_DSND, GR_LFO, {24, 25, 26, 27}},
                                      {"LFO DEST", FAM_LFO, SC_DSND, GR_NONE, {28, 29, 30, 31}},
                                      {"LFO 2", FAM_LFO, SC_DSND, GR_LFO, {32, 33, 34, 35}},
                                      {"LFO2 DEST", FAM_LFO, SC_DSND, GR_NONE, {36, 37, 38, 39}},
                                      {"ENV2", FAM_ENV, SC_DSND, GR_ENV2, {40, 41, 42, 43}},
                                      {"ENV2 DEST", FAM_ENV, SC_DSND, GR_NONE, {44, 45, 46, 47}},
#if KLFO_ON
                                      {"LFO", FAM_LFO, SC_DSND, GR_LFO, {KL0, KL0 + 1, KL0 + 2, KL0 + 3}},
                                      {"LFO DEST", FAM_LFO, SC_DSND, GR_NONE, {KL0 + 4, KL0 + 5, KL0 + 6, KL0 + 7}},
                                      {"LFO 2", FAM_LFO, SC_DSND, GR_LFO, {KL0 + 8, KL0 + 9, KL0 + 10, KL0 + 11}},
                                      {"LFO2 DEST", FAM_LFO, SC_DSND, GR_NONE, {KL0 + 12, KL0 + 13, KL0 + 14, KL0 + 15}},
#endif
};
_Static_assert(DL_LFO0 + DLF_ALL == 48u, "the lane's LFO, LFO 2, ENV2 ids: 24 .. 47");
static int16_t dlfv[DLF_ALL];                           /* the cells' values (dlfo_field: the lane's LFO, LFO 2, ENV2) */
/* this UI's LFO pages: a lane's six, then the kit's four (kit_lfo_pg: on DR itself) */
static int lane_lfo_pg(const page_t *pg) { return pg >= &LANE_LFO_PG[0] && pg < &LANE_LFO_PG[6u + KLFO_PGN]; }
static int kit_lfo_pg(const page_t *pg) { return pg >= &LANE_LFO_PG[6] && pg < &LANE_LFO_PG[6u + KLFO_PGN]; }
#define LFO_PGN (6u + KLFO_PGN)
#else
#define lane_lfo_pg(pg) 0
#define kit_lfo_pg(pg) 0
#define LFO_PGN 0u
#endif
/* a picked lane's FX family (the user, 2026-10-14: "on a lane i want to see the lane"): its INSERTS (the sound's two
 * insert slots, fx-rework: S1 TYPE, its amount, S2 TYPE, its amount; were DRIVE DST CMP) and SENDS (its sends in the returns' order: LSEND0 + k, mapped by lane_send_vid), in place
 * of the drum track's, which stay as "DR INSERT", "DR SENDS" and the rest, tagged DR (cell_t dr). Never on DR itself */
#define LSEND0 0x40u
#if LANE_LFO_UI
_Static_assert(DL_LFO0 + DLF_ALL <= LSEND0, "the lane's LFO ids: under the sends'");
#endif
#define LPAN_ID (LSEND0 + 3u)                          /* SENDS' card 4: the lane's PAN (drum_mix.c dlm_pan; the mixer's MI_LANE id 23: 19..22 are the lane inserts) */
#define LPAN_VID 23u
#define LINST_ID 0x50u                                 /* the lane's INSTRUMENT (drum_edit.c dl.ins: its sound's GM note, its name), the LANE row's knob 3 */
#if DL_UI
static const page_t LANE_FX_PG[2] = {{"INSERTS", FAM_FX, SC_DSND, GR_DSND, {21, 19, 22, 20}},   /* (S1 TYPE, its amount, S2 ..) */
                                     {"SENDS", FAM_FX, SC_DSND, GR_DSND, {LSEND0, LSEND0 + 1, LSEND0 + 2, LPAN_ID}}};
static int lane_fx_pg(const page_t *pg) { return pg == &LANE_FX_PG[0] || pg == &LANE_FX_PG[1]; }
#define FX_PGN 2u
#else
#define lane_fx_pg(pg) 0
#define FX_PGN 0u
#endif
#define OP_NPG (NPAGES + LFO_PGN + FX_PGN)
/* a drum lane's SRC is the SOUND row's knob 3 (the user, 2026-10-13: "this should be on third knob on page 1"): LANE_SRC_PG
 * is that cell (snd_cell, never a row of its own). PAGES' SOURCE (SRC HIT START LEN) is then only HIT START LEN, a user
 * sample's: this UI shows it as LANE_SMP_PG, on a lane playing one, and on no other lane (SLOOP's UI keeps PAGES' as it is) */
static const page_t LANE_SRC_PG = {"SOUND", FAM_EDIT, SC_DSND, GR_DSND, {8, 0xFF, LINST_ID, 0xFF}};
static const page_t LANE_SMP_PG = {"SOURCE", FAM_EDIT, SC_DSND, GR_DSND, {9, 10, 11, 0xFF}};
static int src_page(const page_t *pg) { return pg->scope == SC_DSND && pg->fam == FAM_EDIT && pg->id[0] == 8u; }   /* PAGES' SOURCE */
static int smp_pg(const page_t *pg) { return pg == &LANE_SMP_PG; }
static uint32_t src_page_ix(void)                       /* PAGES' SOURCE (the breadcrumb of LANE_SMP_PG) */
{
    uint32_t i;
    for (i = 0; i < NPAGES; i++)
        if (src_page(&PAGES[i]))
            return i;
    return 0;
}
/* one-card pages merged into a neighbour (the audit's #21; SLOOP's UI keeps PAGES' as they are):
 *   FLT 2 (ANALOG's FTYP alone) on OSC 2's free card: OSC 2 is OP_OSC2 here, FLT 2 no row (merged_away)
 *   FILTER (the track filter's amount alone) no row: INSERTS shows the same value, the amount card of the slot holding it */
#if FELUCCA_ANALOG2
#if FELUCCA_A2_MODELS
static const page_t OP_OSC2 = {"OSC 2", FAM_EDIT, SC_TRACK, GR_NONE, {P_A2WAVE, P_A2SEMI, P_A2SYNC, 0xFF}};   /* (FTYP: FLT 2, with MODEL) */
#else
static const page_t OP_OSC2 = {"OSC 2", FAM_EDIT, SC_TRACK, GR_NONE, {P_A2WAVE, P_A2SEMI, P_A2SYNC, P_A2FTYP}};
#endif
#define OSC2_PAGE(pg) ((pg)->scope == SC_TRACK && (pg)->id[0] == P_A2WAVE)
#else
#define OSC2_PAGE(pg) 0
#endif
static int merged_away(const page_t *pg)
{
    if (pg->scope != SC_TRACK)
        return 0;
#if FELUCCA_ANALOG2
    if (pg->id[0] == P_A2FTYP)
        return !FELUCCA_A2_MODELS;                      /* (with MODEL: FLT 2 a row of its own) */
#endif
#if FELUCCA_TRK_FILT
    if (pg->id[0] == P_TFLT)
        return 1;
#endif
    return 0;
}
static const page_t *op_pg(uint32_t i)
{
#if FELUCCA_ANALOG2
    if (i < NPAGES && OSC2_PAGE(&PAGES[i]))
        return &OP_OSC2;
#endif
    if (i < NPAGES)
        return src_page(&PAGES[i]) ? &LANE_SMP_PG : &PAGES[i];
    i -= NPAGES;
#if LANE_LFO_UI
    if (i < LFO_PGN)
        return &LANE_LFO_PG[i];
    i -= LFO_PGN;
#endif
#if DL_UI
    if (i < FX_PGN)
        return &LANE_FX_PG[i & 1u];
#endif
    return &PAGES[0];
}
/* the order the rows come in: a picked lane's INSERTS and SENDS just before PAGES' INSERTS (the FX family opens on the
 * lane's own), the lane's LFO last, every other page as PAGES has them. j: the place in the order, the result an op_pg index */
static uint32_t op_pg_at(uint32_t j)
{
#if DL_UI
    uint32_t ins = 0, i;
    for (i = 0; i < NPAGES; i++)
        if (PAGES[i].graph == GR_INS)
            ins = i;
    if (j >= ins && j < ins + FX_PGN)
        return NPAGES + LFO_PGN + (j - ins);
    if (j >= ins + FX_PGN && j < NPAGES + FX_PGN)
        return j - FX_PGN;
    if (j >= NPAGES + FX_PGN)
        return NPAGES + (j - NPAGES - FX_PGN);
#endif
    return j;
}
_Static_assert(OP_NPG < 0xFFu, "the page lists' indexes: a byte");
/* a lane's value id of SENDS' card k (return R(k+1)'s send: fx_slots.c fxs_card, the one order), 0xFF none (an empty
 * return): REV 16, DLY 17, CHO 18 */
static uint32_t lane_send_vid(uint32_t k)
{
    uint32_t t = fxs_card(k);
    return t == FXT_NONE ? 0xFFu : 16u + FXS_DSI(t);
}
/* a lane's PAN (the one value dsnd_desc_lane has not: SLOOP's mixer keeps it in drum_mix.c, so does this one) */
static const param_desc_t *lane_pan_desc(uint32_t l, int16_t **vp)
{
    static const param_desc_t D = PD("PAN", F_BIPCT, -64, 63, 0);
    static int16_t v;
    v = dlm_pan[l % DRUM_LANES];
    *vp = &v;
    return &D;
}
static const param_desc_t *op_dsnd_desc(uint32_t id, int16_t **vp)
{
    const param_desc_t *d;
#if KLFO_ON && LANE_LFO_UI
    if (id >= KL0 && id < KL0 + KLFO_N * DLF_N) {      /* the kit's LFO j (DR itself): field (id - KL0) % 8 */
        static int16_t klv[KLFO_N * DLF_N];
        klv[id - KL0] = (int16_t)klfo_field((id - KL0) / DLF_N, (id - KL0) % DLF_N);
        *vp = &klv[id - KL0];
        return klfo_desc((id - KL0) % DLF_N);
    }
#endif
#if LANE_LFO_UI
    if (id >= DL_LFO0 && id < DL_LFO0 + DLF_ALL) {
        dlfv[id - DL_LFO0] = (int16_t)dlfo_field(lane_selected(), id - DL_LFO0);
        *vp = &dlfv[id - DL_LFO0];
        return dlfo_desc(id - DL_LFO0);
    }
#endif
    if (!lane_snd()) {                                  /* the ACCENT lane has no sound: no value (its pages are not shown) */
        *vp = 0;
        return 0;
    }
    if (id == LPAN_ID)
        return lane_pan_desc(lane_selected(), vp);
    if (id == LINST_ID) {
        static int16_t v;
        v = (int16_t)lane_inst(lane_selected());
        *vp = &v;
        return &LANE_INST_DESC;
    }
    if (id >= LSEND0) {                                 /* SENDS: card k's send (REV DLY CHO), this lane's */
        id = lane_send_vid(id - LSEND0);
        if (id == 0xFFu) {
            *vp = 0;
            return 0;
        }
    }
#if DL_ANY
    d = dsnd_desc_lane(lane_selected(), id, vp);
    if (d)
        dsv_rec(lane_selected(), id & 31u);
#else
    d = 0, *vp = 0;                                     /* (no drums: no lane) */
#endif
    return d;
}
static const param_desc_t *(*dsnd_desc_fn)(uint32_t id, int16_t **vp) = op_dsnd_desc;   /* (params.c page_desc) */

#if DL_ANY
static void op_dsnd_set(uint32_t id, int32_t v, int32_t steps)   /* as ui_drums.c dsnd_set, without its confirm */
{
    uint32_t l = lane_selected();
    uint8_t *r = dl.ref[l % DRUM_LANES];
#if KLFO_ON && LANE_LFO_UI
    if (id >= KL0 && id < KL0 + KLFO_N * DLF_N) {      /* the kit's LFO (DR itself) */
        klfo_field_set((id - KL0) / DLF_N, (id - KL0) % DLF_N, v);
        return;
    }
#endif
    if (!lane_snd())
        return;                                         /* (the ACCENT lane: no sound to set) */
    if (id == LPAN_ID) {
        dlm_set_pan(l, v);
        return;
    }
    if (id == LINST_ID) {
        lane_set_inst(l, (uint32_t)v);              /* the lane's instrument: its sound and its name */
        ui.force = 1;
        return;
    }
    if (id >= LSEND0 && (id = lane_send_vid(id - LSEND0)) == 0xFFu)
        return;
#if LANE_LFO_UI
    if (id >= DL_LFO0) {                                /* the lane's LFO */
        dlfo_field_set(l, id - DL_LFO0, v);
        return;
    }
#endif
    if (id >= 16u) {                                    /* SOUND 3: the sends */
        dsend_set(l, id - 16u, v);
        return;
    }
    if (id < DE_N) {
        dl.ofs[l][id] = (int8_t)v;
        return;
    }
    switch (id) {
    case 8:                                             /* SRC (without USR: past USR1..3; SD in USR1's place: dsnd_desc.c DL_SD_IX) */
        if (!FELUCCA_DRUM_USR && v >= 1 + (int32_t)DL_SD_IX && v <= 3)
            v = steps > 0 ? 4 : (int32_t)DL_SD_IX;
        if (!FELUCCA_DRUM_KITS && v > 3)
            v = DL_SD_IX ? 1 : 3;
#if FELUCCA_SD_LANES
        if (!DL_SD_IX && dl.src[l] == DL_CARD)
            v = 0;                                      /* (off the card: KIT, dsnd_desc.c DSD_CARD) */
#endif
        lane_set_src(l, dsnd_idx_src((uint32_t)v));   /* (an X0X voice: the lane takes its name) */
        ui.force = 1;
        break;
    case 9:
        dl_set_ref(r, (uint32_t)v - 1u, dl_start(r), dl_len(r));
        break;
    case 10:
        dl_set_ref(r, dl_hit(r), (uint32_t)v << 3, dl_len(r));
        break;
    case 11:
        dl_set_ref(r, dl_hit(r), dl_start(r), ((uint32_t)v + 1u) << 3);
        break;
    case 12:
        dsnd_slot = (uint8_t)v;
        break;
    default:
        break;
    }
}
#endif
/* once a frame (as ui_drums.c dsnd_tick): another kit set elsewhere drops a user kit's lanes; user samples' states */
static void op_dsnd_tick(void)
{
#if FELUCCA_DRUMS
    if (TDRUM->p[P_E0] != dl_e0) {
        if (dl.ukit && dl_e0 >= 0)
            dl_reset_lanes();
        dl_e0 = TDRUM->p[P_E0];
    }
#endif
    dl_tick();
}

/* ---- rows made of PAGES */
#define CMP_PAGE(pg) ((pg)->scope == SC_FXSLOT && (((pg)->id[0] >= FX_NSLOT && (pg)->id[0] < FXS_ID_INS) || \
                                                  ((pg)->id[0] >= FXS_ID_TXD && (pg)->id[0] < FXS_ID_MXD)))   /* FX > DYN, DYN 2:
                                                        * the track DYN's settings; XDLY: the track's (the master's is fx_page's) */
static int sound_page(const page_t *pg)              /* a row of the SOUND screen: the track's sound and pattern */
{
    if (kit_lfo_pg(pg))                                 /* (the kit's LFOs: DR itself, no lane picked) */
        return is_drum(TSEL) && !lane_picked();
    if (pg->scope == SC_DSND && is_drum(TSEL) && lane_acc())
        return 0;                                       /* (the ACCENT lane has no sound: no SOUND, SOURCE, KIT, ENV or LFO pages) */
    if (merged_away(pg))
        return 0;                                       /* (FLT 2, FILTER: their card is on a neighbour, #21) */
    if (pg->scope == SC_DSND && pg->fam == FAM_EDIT && pg->id[0] == 16u)
        return 0;                                       /* (EDIT's SOUND 3, the lane's sends: they are its FX > SENDS, LANE_FX_PG; the user,
                                                         * 2026-11-09: "in drum lane edit we have the sends... they are already in fx for the
                                                         * lane. remove.") */
    if (is_drum(TSEL) && lane_picked() && pg->fam == FAM_FX && (pg->scope == SC_TRACK || CMP_PAGE(pg)))
        return 0;                                       /* (a lane is uniform with the other tracks: its INSERTS and SENDS only, not the drum
                                                         * track's kit sends, bus sends, slicer, gater or comp; the user 2026-10-14. The ACCENT
                                                         * lane has none of its own either and showed the track's: none there, the user
                                                         * 2026-10-23 "accent cannot have any fx send or insert") */
    if (lane_lfo_pg(pg))                                /* (a lane's LFO: a lane selected, never DR itself) */
        return is_drum(TSEL) && lane_picked();
    if (lane_fx_pg(pg))                                 /* (a lane's INSERTS and SENDS: a lane selected, never DR itself) */
        return is_drum(TSEL) && lane_picked() && page_shown(pg);
    if (smp_pg(pg))                                     /* (a user sample's HIT START LEN: that lane only) */
        return is_drum(TSEL) && page_shown(pg) && dl_usr_of(lane_selected());
    if (pg->scope == SC_DSND && pg->fam == FAM_ENV && is_drum(TSEL) && !lane_picked())
        return 0;                                       /* (the lane's envelope: DR itself has none, a lane must be picked) */
    if (pg->scope != SC_TRACK && pg->scope != SC_ENGINE && pg->scope != SC_DSND && !CMP_PAGE(pg)   /* (CMP: the track's own COMP) */
#if BP_SET_ANY
        && !(pg->scope == SC_BPSET && pg->fam == FAM_EDIT)   /* (ACID GEN; REVERB TYPE is the FX screen's) */
#endif
    )
        return 0;
    return page_shown(pg) && (!is_drum(TSEL) || page_for_drum(pg));
}
/* a row of the master FX screen, MASTER: the global effects, the master. Not PAGES' GLOBAL (BPM SWING CLICK TUNE: the
 * first three are GLOBAL's TEMPO and REC rows, TUNE is on LIMIT, op_screens.c) nor DRUMS (the level: the mixer's DR row):
 * the user, 2026-10-12, D3 */
static int fx_page(const page_t *pg)
{
    if (!page_shown(pg) || pg->fam == FAM_SAVE ||
        (pg->scope == SC_GLOBAL && pg->fam == FAM_GLO && (pg->id[0] == G_BPM || pg->id[0] == G_DRLVL)))
        return 0;
    return (pg->scope == SC_GLOBAL && (pg->fam == FAM_FX || pg->fam == FAM_GLO)) || (pg->scope == SC_FXSLOT && !CMP_PAGE(pg))
#if BP_SET_ANY
           || (pg->scope == SC_BPSET && pg->fam == FAM_FX)
#endif
#if FELUCCA_MACROS
           || pg->scope == SC_MACRO
#endif
        ;
}
/* the PAGES indexes of a screen's page rows, in their order (past NPAGES: this UI's own, op_pg); returns how many */
static uint32_t page_rows(int (*want)(const page_t *), uint8_t *ix)
{
    uint32_t i, j, n = 0;
    for (j = 0; j < OP_NPG && n < OP_MAXROWS; j++) {
        i = op_pg_at(j);
        if (want(op_pg(i)))
            ix[n++] = (uint8_t)i;
    }
    return n;
}

/* the limited insert types' instances (fxi.c, main loop) on a slot's TYPE cell, track k's slot s: the free count before
 * the name ("2/4 CHRS": free of available: those out and what the effects memory can still place), and a slot with none left drawn dim as "S1 AMT" over the name CHRS struck through (bypassed; the same look while
 * the same pass the type is picked, FXI_WAIT with fxi_can 0, before the main loop marks it FULL), "WAIT" while the
 * next pass hands one out (a pass: not seen). A type on every track (cap FXI_ANY) or not limited: unchanged */
#if INS_LIM
#define FXI_UT_OWN FXI_UT                               /* (the owners of fxi.c: the USB input, the master) */
#define FXI_MST_OWN FXI_MST
#else
#define FXI_UT_OWN 0u
#define FXI_MST_OWN 0u
#endif
/* owner o's (fxi.c: a track, FXI_MST, FXI_UT) slot s holding type t, its state st */
static void cell_lim_note(cell_t *c, uint32_t o, uint32_t t, uint32_t s, uint32_t st)
{
    static char lab[2][8];
    uint32_t cap = fxi_cap(t), a = t < FXT_N ? FXT_AMT[t] : 0xFFu;
    const char *v = 0;
    if (a == 0xFFu || cap == FXI_ANY || st == FXI_NA)  /* (a type not built: NA; built, cap 0: no room now, FULL) */
        return;
    c->hlp = t == FXT_CHO ? "CHO" : t == FXT_JUNO ? "JUNO" : t == FXT_FLNG ? "FLNG" : t == FXT_REV ? "REV" :
             t == FXT_DLY ? "DLY" : t == FXT_XDLY ? "XDLY" : "ECHO";
    if (st == FXI_OK) {
        char nm[sizeof c->val];                         /* (the count before the name: "2/4 CHO") */
        str_cpy(nm, c->val, sizeof nm);
        c->val[0] = (char)('0' + fxi_free(t)), c->val[1] = '/', c->val[2] = (char)('0' + cap), c->val[3] = ' ';
        str_cpy(c->val + 4, nm, sizeof c->val - 4u);
        return;
    }
    if (st == FXI_WAIT && fxi_can(o, t))
        v = "WAIT";
    else {
        v = c->hlp;                                     /* (the effect's name, struck through like a muted track's text) */
        c->dim = 1;
        c->strike = 1;
        c->hlp = t == FXT_CHO ? "FULL CHO" : t == FXT_JUNO ? "FULL JUNO" : t == FXT_FLNG ? "FULL FLNG" :
                 t == FXT_REV ? "FULL REV" : t == FXT_DLY ? "FULL DLY" : t == FXT_XDLY ? "FULL XDLY" : "FULL ECHO";
    }
    str_cpy(lab[s & 1u], s ? "S2 " : "S1 ", sizeof lab[0]);
    str_cpy(lab[s & 1u] + 3, TP[a].label, sizeof lab[0] - 3u);
    c->label = lab[s & 1u];
    cell_val(c, v);
    c->gk = GK_NONE;
}
static void cell_ins_note(cell_t *c, uint32_t k, uint32_t s)   /* track k's slot s */
{
    cell_lim_note(c, k % NTRK, ins_slot[k % NTRK][s & 1u], s, fxi_state(k, s));
}
/* a stereo owner's (the master, the USB input: fxi.c FXI_MST FXI_UT) slot s holding type t (its pooled instance) */
static void cell_own_note(cell_t *c, uint32_t o, uint32_t t, uint32_t s) { cell_lim_note(c, o, t, s, fxi_ostate(o, t)); }

/* with a drum lane picked, a value of the drum track itself (the user, 2026-10-14: "remember on a lane i want to see the
 * lane"): the track's pages (its bus inserts and sends, FILTER, SLICER, GATER, COMP, PATTERN) and the KIT page's slot
 * actions have no lane of their own, and are tagged DR on the card so they are not taken for the lane's. DR itself: no tag */
static int dr_value(const page_t *pg, uint32_t k)
{
    if (!is_drum(TSEL) || !lane_picked())
        return 0;
    if (pg->scope == SC_TRACK || CMP_PAGE(pg))
        return 1;
    return pg->scope == SC_DSND && pg->fam == FAM_EDIT && pg->id[0] == 12u && k < 3u;   /* KIT: SLOT SAVE ERASE (RESET is the lane's) */
}
static void page_cell(const page_t *pg, uint32_t k, cell_t *c)
{
    int16_t *vp;
    uint32_t id = page_id(pg, k);
    const param_desc_t *d = page_desc(pg, k, &vp);      /* (the descriptor first: C leaves the order of a call's arguments open, and gcc read vp before page_desc set it) */
    cell_param(c, d, vp);
    if (id >= PID_INST && id < PID_INST + INS_N)        /* INSERTS: S1 / S2 TYPE (the selected track's) */
        cell_ins_note(c, song.sel, id - PID_INST);
    c->dr = (uint8_t)(c->label && c->label[0] && dr_value(pg, k));
}

/* an INSERTS TYPE turned from list entry old to v: the next entry in that direction the slot can take (empty, or a
 * type the track's other slot does not hold and that would be heard: built, and a limited one with an instance free
 * or already held on the track, fxi_can), so a turn never takes a type from the other slot or lands on one that is
 * not available; old when none is left that way */
static int32_t ins_skip(uint32_t k, uint32_t s, int32_t old, int32_t v)
{
    int32_t dir = v > old ? 1 : -1, i;
    if (v == old)
        return v;
    k %= NTRK;
    for (i = v; i >= 0 && i < (int32_t)INS_NLIST; i += dir) {
        uint32_t t = ins_list[i];
        if (t == FXT_NONE || (t != ins_slot[k][(s & 1u) ^ 1u] && fxi_can(k, t)))
            return i;
    }
    return old;
}
static int fxz_ins_mem(uint32_t k, uint32_t s, uint32_t t);   /* op_fxmem.c: a type with no room (FX MEMORY may make it) */
#if FXZ_ANY
static void fxz_yes(uint32_t a, uint32_t k);            /* op_fxmem.c: the make-room question's YES */
#endif
static void fxz_ins_pick(uint32_t k, uint32_t s, uint32_t prev, uint32_t t);
static int fxz_ins_q(uint32_t k, uint32_t s);            /* op_fxmem.c: this slot's type question is up */
static uint32_t fxz_ins_no(uint32_t k, uint32_t s, uint32_t prev);
/* ins_skip on the INSERTS card (2026-11-01, the user: "Some are greyed out, hard to know why"): a type with no room is
 * a stop too (its memory mark in the list, op_preset.c): picked, the message says what it needs and the make-room
 * question asks (op_fxmem.c fxz_ins_pick); the other slot's type is still skipped */
static int32_t ins_skip_mem(uint32_t k, uint32_t s, int32_t old, int32_t v)
{
    int32_t dir = v > old ? 1 : -1, i;
    if (v == old)
        return v;
    for (i = v; i >= 0 && i < (int32_t)INS_NLIST; i += dir) {
        uint32_t t = ins_list[i];
        if (t == FXT_NONE || (t != ins_slot[k % NTRK][(s & 1u) ^ 1u] && (fxi_can(k % NTRK, t) || fxz_ins_mem(k, s, t))))
            return i;
    }
    return old;
}

/* page pg's value k set to v (steps: the turn that set it): what else a value set by a knob does, as SLOOP's
 * ui_input.c edit_param (motion recording, an FX slot's type, a drum lane's value) */
static void page_set(const page_t *pg, uint32_t k, int16_t *vp, int32_t v, int32_t steps)
{
    uint32_t id = page_id(pg, k);
    int32_t was;
#if FELUCCA_ANALOG2
    if (pg->scope == SC_TRACK && a2f_is(id)) {        /* FLT 2's FTYP, MODEL, FLT B's: the stored value whole */
        *vp = (int16_t)v;
        v = a2f_word(id, v);
        vp = &TSEL->p[a2f_store(id)];
    }
#endif
    was = *vp;
    *vp = (int16_t)v;
    if (id >= PID_INST && id < PID_INST + INS_N) {      /* INSERTS: S1 / S2 TYPE (skips the other slot's type and the unavailable) */
        uint32_t prev = ins_slot[song.sel % NTRK][(id - PID_INST) & 1u];
        v = ins_skip_mem(song.sel, id - PID_INST, was, v);
        *vp = (int16_t)v;
        if (v == was && fxz_ins_q(song.sel, id - PID_INST)) {
            op_disarm();                                /* (the end of the list under its question: NO, nothing further: the question gone, */
            return;                                     /* fxz_tick gives the slot back to what it held before, as the engine list's end) */
        }
        prev = fxz_ins_no(song.sel, id - PID_INST, prev);   /* (the same encoder under that question: NO, on: the slot to go back to is the first's) */
        if (fxz_ins_mem(song.sel, id - PID_INST, ins_list[v % INS_NLIST])) {
            ins_load(song.sel, id - PID_INST, ins_list[v % INS_NLIST]);
            fxz_ins_pick(song.sel, id - PID_INST, prev, ins_list[v % INS_NLIST]);   /* (no room: said, asked) */
            return;
        }
        ins_load(song.sel, id - PID_INST, ins_list[v % INS_NLIST]);
        return;
    }
#if FELUCCA_MOTION
    if ((pg->scope == SC_TRACK || pg->scope == SC_ENGINE) && vp >= TSEL->p && vp < TSEL->p + P_COUNT) {   /* recording: a step event (motion.c) */
        motion_knob(TSEL, (uint32_t)(vp - TSEL->p), v);
        if (motion_full) {
            motion_full = 0;
            ui_message("MOTION FULL");
        }
    }
#elif FELUCCA_PLOCK
    if ((pg->scope == SC_TRACK || pg->scope == SC_ENGINE) && vp >= TSEL->p && vp < TSEL->p + P_COUNT)
        auto_knob_base(TSEL, (uint32_t)(vp - TSEL->p), v);   /* (the new patch: a lock in force lets go) */
#endif                                                  /* (a MACRO's motion: SLOOP's macro_ui.c, not here yet) */
#if SLOT_AUTO
    if (pg->scope == SC_FXSLOT) {                       /* a track slot's own value (EQ3's bands): recording, a step event */
        int32_t b = sa_find(song.sel % NTRK, vp);
        if (b >= 0 && sa_knob(song.sel % NTRK, (uint32_t)b, v, was) == 2) {
#if FELUCCA_MOTION
            motion_full = 0;                            /* (motion.c's flag: a build with PLOCK and no MOTION has none) */
#endif
            ui_message("MOTION FULL");
        }
    }
#endif
    if (pg->scope == SC_FXSLOT && fxs_type_set(id, v))  /* MST INS: the master's S1 / S2 TYPE (fx_slots.c) */
        return;
    if (pg->scope == SC_FXSLOT && id < FX_NSLOT)        /* FX > SLOTS: load the type (a type held elsewhere swaps) */
        fxs_load(id, fxs_list[v]);
#if DL_ANY
    if (pg->scope == SC_DSND && !lane_value_rec(lane_selected(), id, v))
        op_dsnd_set(id, v, steps);
#endif
}

/* LEN, coarse (the user, 2026-10-08): a detent to the next / previous of 1 2 4 8 16 32 64 within min..max; from a
 * value off the list, the next list value in the turn's direction (12: up 16, down 8) */
static int32_t len_pow2(int32_t v, int32_t s, int32_t min, int32_t max)
{
    int32_t p;
    for (; s > 0; s--) {
        for (p = 1; p <= v; p <<= 1)
            ;
        v = p > max ? max : p;
    }
    for (; s < 0; s++) {
        for (p = 1; p * 2 < v; p <<= 1)
            ;
        v = p < min ? min : p;
    }
    return v;
}
static int len_cell(const param_desc_t *d) { return d == &TP[P_SLEN]; }   /* (the PATTERN row's LEN: SOUND, STEP) */
/* an LFO's PHS (F_DEG: LFO's, LFO 2's, a lane's, the kit's), coarse (issue 129): a detent to the next / previous multiple
 * of 16 (45 degrees) within 0..max, none past it (a knob does not wrap); from a value off the grid, the next grid value in
 * the turn's direction (40: up 48, down 32) */
static int32_t phs_snap(int32_t v, int32_t s, int32_t max)
{
    int32_t n;
    for (; s > 0; s--)
        v = (n = (v / 16 + 1) * 16) <= max ? n : v;
    for (; s < 0; s++)
        v = (n = v % 16 ? v / 16 * 16 : v - 16) >= 0 ? n : v;
    return v;
}

/* a knob (fine: PRESETS, one unit a detent) or OP_RESET on page pg's value k. LEN moves in powers of two and an LFO's
 * PHS by 45 degrees unless fine or SHIFT (ui.shift, the LFO button held): then by one; every other value as ever */
static void page_turn(const page_t *pg, uint32_t k, int32_t s, int fine)
{
    int16_t *vp;
    const param_desc_t *d = page_desc(pg, k, &vp);
    uint32_t id = page_id(pg, k);
    if (!d || !vp || PARAM_HIDDEN(d) || is_go(d) || d->max == d->min)
        return;
#if FELUCCA_SD_UI && FELUCCA_SD_STREAM
    if (sdc_br_turn(pg, k, s))
        return;                                         /* (SET / a lane's SRC on SD: the folder's samples, op_sdbrowse.c) */
#endif
    if (s == OP_RESET) {
        if (pg->scope == SC_FXSLOT || (id >= PID_INST && id < PID_INST + INS_N) || (pg->scope == SC_DSND && id >= 8u && id < 16u) ||
            (pg->scope == SC_DSND && (id == 21u || id == 22u)))
            return;                                     /* (a slot's type, a lane's source, a lane slot's type: no default
                                                         * to go back to) */
        page_set(pg, k, vp, d->def, 0);
        return;
    }
    if (len_cell(d))
        page_set(pg, k, vp, fine || ui.shift ? ui_clamp(*vp + s, d->min, d->max) : len_pow2(*vp, s, d->min, d->max), s);
    else if (d->fmt == F_DEG)
        page_set(pg, k, vp, fine || ui.shift ? ui_clamp(*vp + s, d->min, d->max) : phs_snap(*vp, s, d->max), s);
    else
        page_set(pg, k, vp, param_step(d, *vp, fine ? s : k_accel(k, s, d)), s);
}

/* the ACCENT amount (core.h P_DACC), the drum track's own value (not a lane's: the SOUND row's fourth card on every
 * lane, the mixer's ACCENT row): its card and its turn, which records as motion as the track's values do */
static void acc_cell(cell_t *c) { cell_param(c, &DRUM_ACC_DESC, &TDRUM->p[P_DACC]); }
/* a value of the drum track's own (described by d: the ACCENT amount, the kit's GRIDS) turned on knob k */
static void dval_turn(uint32_t id, const param_desc_t *d, uint32_t k, int32_t s, int fine)
{
    int32_t v = s == OP_RESET ? d->def : param_step(d, TDRUM->p[id], fine ? s : k_accel(k, s, d));
    TDRUM->p[id] = (int16_t)v;
#if FELUCCA_MOTION
    motion_knob(TDRUM, id, v);
    if (motion_full) {
        motion_full = 0;
        ui_message("MOTION FULL");
    }
#elif FELUCCA_PLOCK
    auto_knob_base(TDRUM, id, v);
#endif
}
static void acc_turn(uint32_t k, int32_t s, int fine) { dval_turn(P_DACC, &DRUM_ACC_DESC, k, s, fine); }

/* YES on page pg's value k: toggle an on / off value, do a GO button (ok: confirmed; the destructive ones ask
 * first). Returns 1 when it did or asked something */
static int page_yes(uint32_t scr, uint32_t row, const page_t *pg, uint32_t k, uint32_t ok)
{
    int16_t *vp;
    const param_desc_t *d = page_desc(pg, k, &vp);
    uint32_t id = page_id(pg, k);
    if (!d || !vp || PARAM_HIDDEN(d))
        return 0;
    if (!is_go(d)) {
#if FELUCCA_SD_UI && FELUCCA_SD_STREAM
        if (sdc_br_save(pg, k))
            return 1;                                   /* SET / a lane's SRC on SD: its knob the samples <-> the source (op_sdbrowse.c) */
#endif
        if (!is_toggle(d) || d->max == d->min)
            return 0;
        page_set(pg, k, vp, *vp == d->max ? d->min : d->max, 1);
        return 1;
    }
    if (!ok) {                                          /* every GO here asks (INIT: over an unedited sound too) */
#if DL_ANY
        char kit_arg[8] = "KIT ";
#endif
        const char *arg = trk_tag(song.sel);
#if DL_ANY
        if (pg->scope == SC_DSND)                       /* "RESET SNARE?"; SAVE / ERASE name the user kit: "SAVE KIT 3?" */
            arg = id == 15u ? LANE_NAME_OF(lane_selected()) : (fmt_int(kit_arg + 4, (int32_t)dsnd_slot + 1), kit_arg);
#endif
        op_arm(scr, row, k, d->label, arg, go_danger(d));
        return 1;
    }
#if DL_ANY
    if (pg->scope == SC_DSND) {
        uint32_t l = lane_selected();
        if (id == 15u) {                                /* RESET: the sound as the kit has it */
            fm1_irq_off();
            dsnd_reset(l);
            fm1_irq_on();
            ui_say("RESET ", LANE_NAME_OF(l));
        } else {
            ukit_ui(id - 13u, dsnd_slot);               /* 13 SAVE, 14 ERASE the user kit slot (drum_kits.c) */
        }
        ui.force = 1;
        return 1;
    }
#endif
#if FELUCCA_ENG_ACID
    if (pg->scope == SC_BPSET && id == BPS_GGO) {       /* ACID GEN > GO: a new line */
        undo_level(TSEL);
        fm1_irq_off();
        acid_generate(TSEL, (uint32_t)bp_set[BPS_GDENS], (uint32_t)bp_set[BPS_GACC], (uint32_t)bp_set[BPS_GSLD],
                      fm1_ms * 2654435761u ^ rng());
        fm1_irq_on();
        ui_message("NEW LINE");
        return 1;
    }
#endif
    return op_global_go(id);                            /* op_screens.c */
}
