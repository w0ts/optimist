/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Leo Kuroshita (@kurogedelic), Hügelton Instruments */
/* Effects: per-track DIST insert, then sends into three shared buses (chorus, tempo delay, reverb).
 * Stereo dry mix; the chorus and the reverb come back in stereo, the delay in the middle. */
#ifndef FELUCCA_DLY_LEN
#define FELUCCA_DLY_LEN 65536u   /* the delay line, samples (a power of two): 1.49 s, 1/4 at 40 BPM fits; 2 bytes
                                  * each in .pool. 32768 (0.74 s: 1/4 down to 81 BPM) frees 64 KiB of pool */
#endif
#define DLY_LEN ((uint32_t)FELUCCA_DLY_LEN)
_Static_assert(FELUCCA_DLY_LEN >= 4096 && (FELUCCA_DLY_LEN & (FELUCCA_DLY_LEN - 1)) == 0, "FELUCCA_DLY_LEN: a power of two");
#define CHO_LEN 2048u
#define DLY_BUF_N (FELUCCA_FX_DELAY ? DLY_LEN : 1u)    /* the lines' samples (an FX not built: no buffer) */
#if FXZ_DLY_N > 1u
#define DLY_CUR FXSZ_DLY_LEN()                          /* the send's line now (FX MEMORY, fx_memsz.h: the project's DLY MEM) */
#else
#define DLY_CUR DLY_LEN
#endif
#define CHO_BUF_N (FELUCCA_FX_CHORUS ? CHO_LEN : 1u)
#if FXM_NEED                                            /* in the arena while a project uses them (fx/fx_arena.c) */
static int16_t *dly_buf, *cho_buf;
/* the send lines not placed (FXB_C FXB_D FXB_R, below): their buses do not run and nothing of them is touched (fx_ret_block,
 * rev_guard); fx_arena.c's, written with the interrupts off. fxm_tick: fx_ret_block's blocks (a line gated is given back
 * or cleared two blocks later: CPU1's kept reverb block, REV_LATE, has run by then) */
static volatile uint8_t fxm_off = 7u, fxm_tick;
/* (FELUCCA_FXM_IDLE_FREE, fx_arena.c: a send line only while its bus is heard) the buses that had input or a tail this
 * block, as fx_buses planned them before the gates (a chain, rs: all three), and the blocks counted; the main loop reads
 * and clears fxm_hear */
static volatile uint8_t fxm_hear;
static volatile uint32_t fxm_blk;
#define FXM_HEAR(p) (fxm_hear |= (uint8_t)((p) & 7u), fxm_blk++)
#else
static int16_t dly_buf[DLY_BUF_N] __attribute__((section(".pool"), aligned(4)));
static int16_t cho_buf[CHO_BUF_N] __attribute__((section(".pool"), aligned(4)));
#endif
/* the reverb: two input diffusers, then four delay lines mixed by a Hadamard matrix (a feedback delay
 * network: every echo feeds all four, so it thickens instead of ringing like a comb), damped in the
 * loop, one line slowly modulated (no metallic tone on long tails); left and right take different lines.
 * That is the ROOM. The algorithms built (rev_type.c: ROOM, PLATE and FDN8 in reverb_alt.c at 22.05 kHz, AIRWIN in
 * reverb_airwin.c, SPRING in spring.c) are FX > REVERB > TYPE, switched at run time (rev_bus, below); only one runs,
 * so they share one line buffer, rev_line, the size of the largest built (ROOM 8684 samples; PLATE /
 * FDN8 / AIRWIN RV_N; SPRING 4096). */
#define REV_ALT (FELUCCA_REV_PLATE || FELUCCA_REV_FDN8 || FELUCCA_REV_AIRWIN)   /* (AIRWIN: reverb_airwin.c) */
#define REV_TANK_HALF REV_ALT   /* a tank behind the half-band filters */
#if FELUCCA_REV_POOL             /* REV_POOL: the lines in the pool (main RAM is the scarcer); the same code */
#define REV_SECTION __attribute__((section(".pool")))
#else
#define REV_SECTION              /* (.bss) */
#endif
/* the ROOM's tank code (room_core, its gains rm) is built with the send's ROOM, and with the reverb for the REV insert
 * (2026-10-29, fx/insfx/fxi_send.c: the ROOM whatever the send's TYPE), the send's own state and buffers only with ROOM */
#define REV_ROOM_CODE (FELUCCA_REV_ROOM || INS_REV)
#if REV_ROOM_CODE
#define REV_MOD 12               /* samples the modulated line moves (+-) */
#define REV_N0 1559u             /* 35..63 ms, coprime */
#define REV_N1 1931u
#define REV_N2 2389u
#define REV_N3 2791u
#define REV_A0 556u
#define REV_A1 441u
static const uint16_t REV_LINE[4] = {REV_N0, REV_N1, REV_N2, REV_N3};
static const uint16_t REV_AP[2] = {REV_A0, REV_A1};
#define REV_TANK_LEN (REV_N0 + REV_N1 + REV_N2 + REV_N3 + REV_MOD + 2u)   /* (the tank's lines: the send's, a REV insert's) */
#define REV_AP_N (FELUCCA_FX_REVERB ? REV_A0 + REV_A1 : 1u)   /* (the diffusers' samples) */
#define REV_Q_TANK (REV_N3 > REV_N0 + REV_MOD + 2u ? REV_N3 : REV_N0 + REV_MOD + 2u)   /* (its longest line) */
#endif
#if FELUCCA_REV_ROOM
#define REV_ROOM_LEN REV_TANK_LEN
#if FXM_NEED
static int16_t *rev_ap;                                /* (in the arena, after the reverb's line: fx/fx_arena.c) */
#else
static int16_t rev_ap[REV_AP_N] __attribute__((section(".pool")));
#endif
#else
#if !REV_ROOM_CODE
#define REV_MOD 6                /* (fx_buses' line-0 LFO: unused by the other tanks) */
#endif
#define REV_ROOM_LEN 0u
#endif
/* the shared line buffer without PLATE / FDN8 (with them: reverb_alt.c, at least RV_N): the ROOM's, SPRING's loop */
#define REV_LINE_OWN (REV_ROOM_LEN > 4096u * FELUCCA_SPRING ? REV_ROOM_LEN : 4096u * FELUCCA_SPRING)
#if FXZ_REV_N > 1u                                      /* the ring now (FX MEMORY, fx_memsz.h: SMALL, FDN8 16 KB) */
#define REV_CUR (fxsz_rev ? (REV_LINE_OWN > 8192u ? REV_LINE_OWN : 8192u) : REV_LINE_N)
#else
#define REV_CUR REV_LINE_N
#endif
#if !REV_ALT
#define REV_LINE_N ((FELUCCA_FX_REVERB ? REV_LINE_OWN : 0u) ? REV_LINE_OWN : 1u)   /* (its samples) */
#if FXM_NEED
static int16_t *rev_line;                              /* (in the arena: fx/fx_arena.c) */
#else
static int16_t rev_line[REV_LINE_N] REV_SECTION;
#endif
#endif
#define FX_Q_MAX 0x40000000u     /* (fx_q, below: the zero-write counts stop here) */
static struct {
    uint32_t dly_w, cho_w, cho_ph, rev_ph;
    int32_t dly_f[8];               /* the delay filter's two SVF stages (dly_filt; the second for 24 dB): states, remainders */
    int32_t dly_ec;                 /* the line's rounding error, carried to the next sample written (dly_step) */
    uint16_t line_i[4], ap_i[2];
    int32_t line_lp[4];
    uint32_t cho_q, dly_q, rev_q;   /* samples since the bus last wrote a non-zero value into its lines */
} fx = {.cho_q = FX_Q_MAX, .dly_q = FX_Q_MAX, .rev_q = FX_Q_MAX};   /* at boot every line is 0
                                    * (main.c clears .bss and the pool), so the buses start idle */

/* An idle bus is skipped only when its output is exactly 0 and stays 0, never on a threshold: every
 * tail rings out to the last LSB. A bus is idle when (1) its send block is all 0, (2) for at least its
 * longest line it has written nothing but 0, so every line and diffuser cell holds 0, and (3) its
 * filters are at 0. From that state a 0 input writes 0, reads 0 and outputs 0, so skipping a block
 * only has to move the write / read indices on (the LFOs move on per block anyway). Resuming from it is
 * bit-identical to never having skipped. (The delay and reverb loops round so that a tail with no
 * input reaches exactly 0: mul_tz, fx_step, half_ap below; the delay's low-pass keeps its remainder, dly_step.) */
#if FELUCCA_REV_ROOM
#define REV_LONGEST (REV_N3 > REV_N0 + REV_MOD + 2u ? REV_N3 : REV_N0 + REV_MOD + 2u)
#define REV_Q_ROOM REV_LONGEST   /* the longest line, in output samples */
#define REV_LP_ROOM() (fx.line_lp[0] | fx.line_lp[1] | fx.line_lp[2] | fx.line_lp[3])
#else
#define REV_Q_ROOM 1u
#define REV_LP_ROOM() 0
#endif
AINL uint32_t fx_q(uint32_t q, int32_t wrote, uint32_t n)   /* the zero-write count after a block */
{
    return wrote ? 0u : q < FX_Q_MAX ? q + n : q;
}
AINL uint16_t fx_wrap(uint32_t i, uint32_t n, uint32_t len)   /* (i + n) mod len, n < len */
{
    i += n;
    return (uint16_t)(i >= len ? i - len : i);
}
AINL int32_t fx_any(const int32_t *x, uint32_t n)   /* any non-zero sample */
{
    int32_t o = 0;
    uint32_t i;
    for (i = 0; i < n; i++)
        o |= x[i];
    return o;
}

/* DIST: drive relative to the part's level. A peak follower (instant attack, ~0.37 s release) sets the
 * drive, so DST means the same amount of clipping on a quiet pluck and a loud pad (the parts' peaks
 * differ by 30 dB): the input is scaled to its peak, times the drive, through the asymmetric soft clip (a
 * little bias: even harmonics) and a one-pole tone low-pass that closes with DST (~5 kHz at 127), then
 * scaled back to the level it came in at, times a make-up that keeps the loudness about the same over the
 * knob (the top end a little louder: it bites). The band under ~55 Hz stays out of the clipper (no mud)
 * and is added back dry, so a bass keeps its weight.
 * The knob is exponential: every step of DST is the same step in dB of drive (0.31 dB), 0.5x of the peak
 * at DST 1 (barely touched) .. 48x at 127 (34 dB into the clip: a fuzz; 3x the 16x of 2026-10-07).
 * The per-block gains: dist_gains (XIP, once a block). The state: a dist_t (core.h), one per part now; the
 * same dist_run serves any other instance (a voice, an FX slot) that keeps its own dist_t. */
typedef struct {
    int32_t gi, us, go, sh, k, b0;   /* in: xs = (x - low) >> sh, u = xs * gi >> us; out: y * go >> (15 - sh); tone; softclip(bias) */
} dist_g_t;
#define DIST_BIAS 2400           /* the clip's offset (Q15): even harmonics */
#define DIST_Q(d) (((d) * 3398) >> 8)   /* the drive at DST d in 1/256 octaves over 0.5x: 0 .. 1685 (6.58 octaves: 48x) */
/* the drive at DST d (1..127), Q9 times the peak: 0.5 x 2^(DIST_Q / 256), 265 (0.52x) .. 24520 (47.9x) */
static int32_t dist_drive(int32_t d)
{
    static const int32_t EXP2[17] = {32768, 34219, 35734, 37316, 38968, 40693, 42495, 44376, 46341,
                                     48393, 50535, 52773, 55109, 57549, 60097, 62757, 65536};   /* 2^(i / 16), Q15 */
    int32_t q = DIST_Q(d), f = (q >> 4) & 15, m;
    m = EXP2[f] + (((EXP2[f + 1] - EXP2[f]) * (q & 15)) >> 4);   /* 2^(frac), Q15 (to 0.002 dB) */
    return (m << (q >> 8)) >> 7;                                 /* 0.5 = 256 (Q9): 2^15 x 2^oct >> 7 */
}
static void dist_gains(dist_t *s, int32_t d, const int32_t *b, uint32_t n, dist_g_t *o)
{
    /* the make-up (x 4096 / G, Q9) by half octave of drive (G = 0.5 x 2^(h / 2), h 0..13); 2^28 / the peak's step (no divides) */
    static const int32_t MKG[15] = {67824, 46901, 37272, 26997, 23068, 19125, 17980, 15569, 15861, 14822, 14768,
                                    15500, 16700, 18000, 19300};   /* (from 16x on: +2 dB at 127, it bites) */
    static const uint16_t INV[12] = {58254, 47663, 40330, 34953, 30840, 27594, 24966, 22795, 20972, 19418, 18079, 16913};
    int32_t e = s->env, q = DIST_Q(d), g = dist_drive(d), gi, us = 9, mkg, sh = 0, j, h = q >> 7;
    uint32_t i;
    if (!e) {                                           /* coming on: no stale states (a thump), the peak of this block */
        s->lo = b[0];
        s->l1 = 0;
        for (i = 0; i < n; i++)
            e = b[i] > e ? b[i] : -b[i] > e ? -b[i] : e;
    }
    e -= e >> 9;                                        /* the peak's release, ~0.37 s (blocks of 32; the attack: dist_run) */
    e = e > 4096 ? e : 4096;                            /* (a floor: near silence is not driven up to full scale; never 0: on) */
    s->env = e;
    while (sh < 30 && (e >> sh) >= 16384)           /* (bounded: a shift past 31 is undefined, the loop could not end) */
        sh++;
    j = ((e >> sh) >> 10) - 4;                          /* the peak in steps of 1024 (4096 .. 16383): in and out alike, */
    mkg = MKG[h] + (((MKG[h + 1] - MKG[h]) * (q & 127)) >> 7);   /* (so the small-signal gain is exact) */
    gi = (g * INV[j]) >> 13;                            /* x / peak x G, in the clip's units (32768 = 1) x 2^us */
    while (gi >= 65536)                                 /* (|xs| < 2^15: the product fits 32 bits) */
        gi >>= 1, us--;
    o->gi = gi, o->us = us;
    o->go = (((j + 4) * 1024 + 512) * mkg) >> 15;       /* back to the input's level, / G, x make-up: y * go < 2^31 */
    o->sh = sh;
    o->k = 32000 - d * 120;                             /* tone: open .. ~5 kHz at 127 (one pole), Q15 */
    o->b0 = softclip(DIST_BIAS);
}
/* one DIST insert over n samples of b at DST d (1..127; 0: off, its states restart when it comes back) */
static HOT void dist_run(dist_t *s, int32_t d, int32_t *b, uint32_t n)
{
    int32_t i, m = 0, lo, l1;
    dist_g_t g;
    if (!d) {
        s->env = 0;
        return;
    }
    FAR(dist_gains)(s, d, b, n, &g);
    lo = s->lo, l1 = s->l1;
    for (i = 0; i < (int32_t)n; i++) {
        int32_t x = b[i], y;
        lo += (x - lo + 64) >> 7;                       /* ~55 Hz: the low band, kept out of the clipper */
        x = clamp((x - lo) >> g.sh, -32767, 32767);     /* (2x the peak and more: x * gi fits 32 bits) */
        y = x < 0 ? -x : x;                             /* the block's peak (for the next block's gains) */
        m = y > m ? y : m;
        y = softclip(((x * g.gi) >> g.us) + DIST_BIAS) - g.b0;
        l1 += mulq15(y - l1, g.k);                      /* tames the fizz */
        b[i] = ((l1 * g.go) >> (15 - g.sh)) + lo;       /* the input's level again, the low band back dry */
    }
    s->lo = lo, s->l1 = l1;
    m <<= g.sh;
    if (m > s->env)                                     /* the follower's attack (one block late: the clamp holds) */
        s->env = m;
}

/* master: peak limiter in front of the soft clipper. Fast attack (~0.1 ms),
 * ~150 ms release, threshold where tanh is still nearly linear, so chords
 * get quieter instead of crushed. */
#define LIM_T 18000
static volatile uint8_t fx_lowcut;     /* this block's output correction before the limiter (outcorr.c OC_*: SPK LOWCUT
                                        * ~110 Hz 12 dB/oct or BASS+ on the speaker, HPHN BASS on headphones; 0 none) */
static int32_t lc_l1, lc_l2, lc_r1, lc_r2;
/* the output stage's state, the DC blocker's and the limiter's: the FM-1's own output's (mo), and USB's MASTER's own
 * (ua_mo: the same stage at full volume, ua_mst_out) */
typedef struct {
    int32_t lim_env, dc_l, dc_r, dce_l, dce_r;
} mout_t;
static mout_t mo = {LIM_T, 0, 0, 0, 0};
AINL mout_t mo_rest(void)                               /* (at rest: no DC, the limiter let go) */
{
    mout_t r = {LIM_T, 0, 0, 0, 0};
    return r;
}

/* DC blocker (~2 Hz), always on: a leaky integrator of the input (Q6 state) subtracted from it.
 * The >> 12 step keeps its remainder (error feedback, 0..4095) and adds it to the next one, so no
 * part of the step is lost: the state follows the input exactly, down to 0 after the sound stops.
 * (It was rounded, and a rounded step of (x - dc) / 4096 stops moving at |x - dc| < 2048: a
 * constant offset of up to +-31 stayed at the output after silence.) */
AINL int32_t dc_block(int32_t x, int32_t *dc, int32_t *err)
{
    int32_t e = (x << 6) - *dc + *err, d = e >> 12;
    *err = e - (d << 12);
    *dc += d;
    return x - ((*dc + 32) >> 6);
}

static int32_t lce[4];
#define lowcut1(x, lc, err) lowcut_ef(x, lc, err, 6)     /* x minus its one-pole low-pass (dsp_common.h) */

/* the output stage: linear up to KNEE (a clean low end: no tanh harmonics on a loud sine), above it
 * a tanh knee with the same slope at the joint, to full scale */
#define KNEE 16384
AINL int32_t knee(int32_t x) { return soft_knee(x, KNEE); }   /* (dsp.c) */

#include "bassplus/bassplus.c"          /* the menu's LOWCUT: BASS+ for the small speaker (from Felucca 1.0) */
#include "outcorr.c"                    /* SPK LOWCUT / HPHN BASS by the headphone jack, the codec output only */
AINL void master_dc(mout_t *s, int32_t *l, int32_t *r)   /* the DC blocker (master_pre; USB's MASTER: ua_mst_out) */
{
    *l = dc_block(*l, &s->dc_l, &s->dce_l);
    *r = dc_block(*r, &s->dc_r, &s->dce_r);
}
AINL void master_pre(int32_t *l, int32_t *r)   /* the DC blocker and the output's correction (master_out; LIMIT:
                                                * master_comp.c): SPK LOWCUT / HPHN BASS, the block's (outcorr.c) */
{
    master_dc(&mo, l, r);
    if (fx_lowcut)
        oc_apply(fx_lowcut, l, r);
}
AINL void master_lim(mout_t *s, int32_t *l, int32_t *r)   /* the limiter and the knee (master_out, ua_mst_out) */
{
    int32_t al, ar, a, e = s->lim_env;
    al = *l < 0 ? -*l : *l;
    ar = *r < 0 ? -*r : *r;
    a = al > ar ? al : ar;
    if (a > e)
        e += (a - e) >> 2;
    else if (e > LIM_T)
        e -= ((e - LIM_T) >> 12) + 1;
    s->lim_env = e;
    if (e > LIM_T) {
        int32_t g = (int32_t)(((uint32_t)LIM_T << 15) / (uint32_t)e);   /* < 32768 */
        *l = ((*l >> 4) * g) >> 11;                      /* >> 4 first: |l| may be far above Q15 */
        *r = ((*r >> 4) * g) >> 11;
    }
    *l = knee(*l);
    *r = knee(*r);
}
static inline HOT void master_out(int32_t *l, int32_t *r)
{
    master_pre(l, r);
    master_lim(&mo, l, r);
}
/* the mix bus (Q15) times MASTER (Q12, 4096 at most): 2 bits dropped before the product, so the bus' last 2 bits never
 * reach the output, and a low MASTER leaves the DAC's 24 bits 16 (a quarter turn: 11 used). MIX_EXACT: a 64-bit product,
 * none dropped, and the 7 bits under each Q15 out sample kept for audio.c audio_block (the DAC's 24; USB, Bluetooth and
 * the card take the Q15 as before). The master's DC blocker, low cut and limiter after it leave the 7 bits off by under
 * a Q15 step: never further than the step dropped before (mix_finish, master_comp.c mlim_block) */
static uint8_t mst_frac[2u * CTL];
AINL int32_t master_vol(int32_t x, int32_t m, uint8_t *f)
{
    int64_t p = (int64_t)x * m;
    *f = (uint8_t)((uint32_t)(p >> 5) & 127u);
    return (int32_t)(p >> 12);
}
#define MASTER_VOL(x, m, k) master_vol((x), (m), &mst_frac[k])
/* the output stage of a block without LIMIT (mix_finish): the master volume ramped over the block, master_pre (the DC
 * blocker, the low cut), the limiter and the knee. own: the FM-1's own output (s = &mo); 0: USB's MASTER (ua_mst_out: at
 * 4096, the DC blocker alone, on its own state; under MIX_EXACT its bits under it, 0 at 4096, rewritten by the output's
 * block after it) */
static HOT2 __attribute__((noinline)) void mout_block(mout_t *s, const int32_t *ml, const int32_t *mr, int32_t *out,
                                                     uint32_t n, int32_t m0, int32_t m1, uint32_t own)
{
    uint32_t i;
    for (i = 0; i < n; i++) {
        int32_t m = m0 + (((m1 - m0) * (int32_t)i) >> CTL_LOG2);
        int32_t l = MASTER_VOL(ml[i], m, 2u * i);
        int32_t r = MASTER_VOL(mr[i], m, 2u * i + 1u);
        if (own)
            master_pre(&l, &r);
        else
            master_dc(s, &l, &r);
        master_lim(s, &l, &r);
        out[2u * i] = l;
        out[2u * i + 1u] = r;
    }
}
#if FELUCCA_MASTER_COMP
#include "master_comp/master_comp.c"       /* GLO > COMP / LIMIT: the bus compressor, the brickwall limiter (mix_finish) */
_Static_assert(OC_LA == MLIM_N, "outcorr.c OC_LA: LIMIT's lookahead");
#endif
#if FELUCCA_USB_AUDIO
/* USB's MASTER (io/usb/ua_tap.h ua_mst): the master bus through the output stage of its own, as the FM-1's own output
 * would be at full volume, whatever the knob says (the user, 2026-10-29: "same limiter as the output"): MASTER_VOL at
 * 4096, the DC blocker, then the limiter and the knee, or LIMIT's brickwall (its CEIL, its lookahead) when it is on.
 * Not the menu's LOWCUT / BASS+ (the small speaker's). Its own state (ua_mo, ua_mlim), started from rest each time the
 * host starts taking MASTER (ua_mo_on). Only while MASTER is routed and the host records (mix_finish: ua_mst_live) */
static mout_t ua_mo;
static uint8_t ua_mo_on;                                /* ua_mo, ua_mlim in use (0: started from rest at the next) */
#if FELUCCA_MASTER_COMP
static mlim_t ua_mlim __attribute__((section(".pool")));   /* (the pool: main RAM is full) */
#endif
static HOT2 __attribute__((noinline)) void ua_mst_out(const int32_t *ml, const int32_t *mr, uint32_t n)
{
    if (!ua_mo_on) {
        ua_mo.lim_env = LIM_T;                          /* (at rest; field by field: a struct copy is a memcpy, XIP) */
        ua_mo.dc_l = ua_mo.dc_r = ua_mo.dce_l = ua_mo.dce_r = 0;
#if FELUCCA_MASTER_COMP
        ua_mlim.on = 0;
#endif
        ua_mo_on = 1;
    }
#if FELUCCA_MASTER_COMP
    if (mlim.on && (!ua_mlim.on || ua_mlim.c8 != mlim.c8)) {   /* LIMIT's CEIL, as mlim_set sets the output's */
        if (!ua_mlim.on)
            mlim_reset(&ua_mlim);                       /* (from OFF: an empty lookahead) */
        ua_mlim.c8 = mlim.c8;
        ua_mlim.clin = mlim.clin;
    }
    ua_mlim.on = mlim.on;
    if (ua_mlim.on) {                                   /* (the output's code on this state, as the output's block */
        mlim_block(&ua_mlim, &ua_mo, ml, mr, ua_mst, n, 4096, 4096, 0u);   /* below: before it, which writes the */
        return;                                         /* bits under it after) */
    }
#endif
    mout_block(&ua_mo, ml, mr, ua_mst, n, 4096, 4096, 0u);
}
#endif
#if OC_REC
#if FELUCCA_MASTER_COMP
static mlim_t sd_mlim __attribute__((section(".pool")));   /* (LIMIT's brickwall for the recorder's stage) */
#endif
/* the card's recorder while the codec's output is corrected (outcorr.c oc_rec): the output stage of its own on the plain
 * bus, as the output's without the correction (the knob's volume, the DC blocker, the limiter and the knee, or LIMIT's
 * brickwall), its state taken over from the output's when it starts; before the output's
 * block (MIX_EXACT: the bits under it are the output's, written after). XIP (FAR): it runs only while the card records */
static __attribute__((noinline)) void sd_mst_out(const int32_t *ml, const int32_t *mr, uint32_t n, int32_t m0, int32_t m1)
{
    if (!sd_mo_on) {                                    /* (the output's state: no step in the recording. Its lookahead */
        sd_mo = mo;                                     /* only when it holds no corrected sample: else from empty) */
#if FELUCCA_MASTER_COMP
        if (oc_clean)
            sd_mlim = mlim;
        else
            sd_mlim.on = 0;
#endif
        sd_mo_on = 1;
    }
#if FELUCCA_MASTER_COMP
    if (mlim.on && (!sd_mlim.on || sd_mlim.c8 != mlim.c8)) {   /* LIMIT's CEIL, as the output's (from OFF: empty) */
        if (!sd_mlim.on)
            mlim_reset(&sd_mlim);
        sd_mlim.c8 = mlim.c8;
        sd_mlim.clin = mlim.clin;
    }
    sd_mlim.on = mlim.on;
    if (sd_mlim.on) {
        FAR(mlim_block)(&sd_mlim, &sd_mo, ml, mr, sd_mst, n, m0, m1, 0u);   /* (RAM code: from the XIP, far) */
        return;
    }
#endif
    FAR(mout_block)(&sd_mo, ml, mr, sd_mst, n, m0, m1, 0u);   /* (as above) */
}
#endif



AINL uint32_t delay_samples(void)
{
    uint32_t s = dly_samples((uint32_t)song.g[G_DTIME]);   /* (DLY_DOT: 1/8D, 1/16D; a too long one halves below:
                                                          * 1/8D -> 1/16D, still dotted, where 2.4 clamps) */
    while (s >= DLY_LEN)
        s >>= 1;                                        /* longer than the line: half of it, still on the beat
                                                         * (X0X 892a3b5 by Charles Vestal, GPL-3.0-only, unchanged
                                                         * in X0X 1.0.6); cutting it short is not */
    return s < 16u ? 16u : s >= DLY_LEN ? DLY_LEN - 1u : s;
}

/* The delay and reverb loops round so that a tail with no input decays to exactly 0 (and the bus can
 * then be skipped, above). With floor rounding everywhere a small state below 0 stopped for ever:
 * a filter step k * (x - lp) / 2^15 below +1 rounded to 0 (lp never reached x from below), a loop gain
 * g < 1 kept -1 at -1 (floor(-g) = -1), and so did a diffuser cell (-1 >> 1 = -1). The three spots
 * now differ from floor only where it stalled: a step moves at least 1 (fx_step), the loop gains round
 * toward 0 (mul_tz: every pass shrinks a non-zero value), a cell of -1 halves to 0 (half_ap). */
/* (mul_tz: dsp_common.h) */
AINL int32_t fx_step(int32_t a, int32_t b)              /* a * b / 2^15, floor; 1 for 0 < a * b < 2^15 */
{
    int32_t p = a * b;
    return p > 0 && p < 0x8000 ? 1 : p >> 15;
}
AINL int32_t half_ap(int32_t x) { return x == -1 ? 0 : x >> 1; }   /* x / 2, floor; -1 -> 0 */

/* one sample of each bus (inlined into the bus' loop); *wr collects the values written into the
 * bus' lines (0: it wrote only 0) */
#define FX_STEP static inline __attribute__((always_inline))
/* chorus: two modulated short delays, 5..15 ms, the LFO half a turn apart: left and right move apart.
 * r0, r1: the two read points, Q8 samples back */
/* (2026-10-29) the state the caller's: the send's (cho_buf, fx.cho_w) and each CHO insert's (fxi_send.c): its line b
 * (CHO_LEN samples) and write count *w; the send's cho_step is this on its own, inlined as before */
FX_STEP int32_t cho_core(int16_t *b, uint32_t *w, int32_t in, int32_t r0, int32_t r1, int32_t *yr, int32_t *wr)
{
    int32_t v = clamp(in >> 1, -32768, 32767), c0, c1, d0, d1;
    uint32_t i0 = (uint32_t)r0 >> 8, i1 = (uint32_t)r1 >> 8, p = *w;
    b[p & (CHO_LEN - 1u)] = (int16_t)v;
    *wr |= v;
    c0 = b[(p - i0) & (CHO_LEN - 1u)], c1 = b[(p - i0 - 1u) & (CHO_LEN - 1u)];
    d0 = b[(p - i1) & (CHO_LEN - 1u)], d1 = b[(p - i1 - 1u) & (CHO_LEN - 1u)];
    *w = p + 1u;
    *yr = (d0 + (((d1 - d0) * (r1 & 255)) >> 8)) << 1;
    return (c0 + (((c1 - c0) * (r0 & 255)) >> 8)) << 1;
}
FX_STEP int32_t cho_step(int32_t in, int32_t r0, int32_t r1, int32_t *yr, int32_t *wr)
{
    return cho_core(cho_buf, &fx.cho_w, in, r0, r1, yr, wr);
}
/* the chorus' two read points (Q8 samples back) at phase ph, the depth's sweep cd (FX > REV/CHO DEPTH x 6): fx_buses'
 * ca / cb, for each CHO insert (fxi_send.c: it sweeps as the send) */
AINL void cho_points(uint32_t ph, int32_t cd, int32_t *ca, int32_t *cb)
{
    int32_t s = osc_sine(ph);
    *ca = (400 << 8) + ((s + 32768) * cd >> 8), *cb = (400 << 8) + ((32767 - s) * cd >> 8);
}

/* FDBK (0..120, shown 0..100 %) -> the delay's loop gain, Q15. Up to 85 % (102) the line it always had, 230 a step
 * (the default 60: 0.421 a repeat); above it 1 - gain shrinks with the square of the distance to the top (continuous
 * at 102: 0.716, about 21 repeats to -60 dB; 95 %: 0.968, 213; 99 %: 0.9991, ~8000) to exactly 1 at 100 %: the
 * repeats never fade (dub). At 32768 mul_tz is exact (lp x 2^15 >> 15) and the COLOR low-pass reaches its input
 * exactly (its step keeps its remainder, dly_step), so the DC gain of the loop is 1: the lows hold for ever, the highs
 * still fade by COLOR.
 * (tests/delay_test.c measures the gain of each repeat over FDBK and COLOR.) */
#define DLY_FB_KNEE 102
#if defined(MAC_DFDBK_MAX)
_Static_assert(MAC_DFDBK_MAX <= DLY_FB_KNEE, "macro.c: a macro alone never pushes the delay into its endless top");
#endif
AINL int32_t dly_fb(int32_t v)
{
    int32_t u = 120 - v;
    return v <= DLY_FB_KNEE ? v * 230 : 32768 - ((u * u * 7355) >> 8);   /* (7355 / 2^8 = 9308 / 18^2) */
}
/* a return level (core.h G_CRET G_DRET G_RRET, 0..127) -> its gain, Q15: 127 unity (32768: the mix of before, sample
 * for sample), below it v / 128 (64: one half exactly) */
#define FX_RETQ(v) ((v) >= 127 ? 32768 : (int32_t)(v) << 8)
/* a return's MUTE (2026-10-16; bit j = line j: CHO DLY REV, as G_CRET + j; fx_rec.c FXRET_TLV's 4th byte, op_mixer.c, ed_solo.c op 7): its level
 * reads 0 at the gain sites below (RET_LV), while the plan (fx_ret_block) still sees the stored level: the bus runs and its tail is there
 * when it is unmuted (a level of 0 stops the bus and clears its line) */
static volatile uint8_t fx_rmute;
#define RET_LV(j) ((fx_rmute >> (j) & 1u) ? 0 : song.g[G_CRET + (j)])
/* a bus line whose return has an insert (fx_slots.c rp_ty: PRE or POST, or one letting go): its bus at unity, the line's
 * level and mute after its POST instead (rp_post_bus: send -> PRE -> FX -> POST -> level, mute). rp_lvm: those lines,
 * bit j (rp_block, a block's start); RET_LVB: the level a bus applies itself */
static volatile uint8_t rp_lvm;
#define RET_LVB(j) ((rp_lvm >> (j) & 1u) ? (song.g[G_CRET + (j)] ? 127 : 0) : RET_LV(j))
#define FXS_IN(x) (FXS_ON(x) && !(fx_imute >> FXS_LN(x) & 1u))   /* (a send heard: a return takes it, its input not muted) */
#define FX_ZCHUNK 512u          /* a return at 0: its bus' line cleared this many samples a block (fx_zclear) */
static struct {
    uint32_t cclr, dclr;         /* the chorus' and the delay's line cleared up to here (0: not clearing) */
} fxz;
/* a return at 0 (fx_buses): its bus is not run, and what its line holds is cleared, FX_ZCHUNK samples a block (XIP; no
 * 64 KB clear in one half), before it may run again (no old echo when it comes back). b: the line, len samples; c:
 * cleared so far; returns the new count, 0 when the line is clear */
static __attribute__((noinline)) uint32_t fx_zclear(int16_t *b, uint32_t len, uint32_t c)
{
    uint32_t e = c + FX_ZCHUNK < len ? c + FX_ZCHUNK : len;
    for (; c < e; c++)
        b[c] = 0;
    return e < len ? e : 0u;
}
static __attribute__((noinline)) void cho_zero(void)   /* (CHO RET 0: a block, the line not clear yet) */
{
    if (fx.cho_q < CHO_LEN || fxz.cclr)
        if (!(fxz.cclr = fx_zclear(cho_buf, CHO_BUF_N, fxz.cclr)))
            fx.cho_q = FX_Q_MAX;                        /* (idle: every cell 0) */
}
#define DLY_FST() (fx.dly_f[0] | fx.dly_f[1] | fx.dly_f[4] | fx.dly_f[5])   /* (the delay filter not at rest) */
static __attribute__((noinline)) void dly_zero(void)   /* (DLY RET 0: the same, and its low-pass) */
{
    if (fx.dly_q < DLY_LEN || DLY_FST() || fxz.dclr) {
        memset(fx.dly_f, 0, sizeof fx.dly_f);
        fx.dly_ec = 0;
        if (!(fxz.dclr = fx_zclear(dly_buf, FELUCCA_FX_DELAY ? DLY_CUR : 1u, fxz.dclr)))
            fx.dly_q = FX_Q_MAX;
    }
}
/* the delay filter for a block (dly_block): the SVF's coefficients at FREQ (G_DCOLOR, the synths' cutoff curve) with
 * the damping of RES (2.0 .. 0.5, Q12: at most +6 dB at the cutoff, so a resonant loop rings into the saturator rather
 * than screaming), TYPE, and a second stage for 24 dB */
typedef struct {
    tsvf_t c;
    int32_t k;
    uint8_t type, two;
} dlyf_t;
/* the delay's values for a block: from XIP, through FAR (RAMTEXT is full; once a block, for a running delay): the
 * loop gain, the filter, the wet level (its MIX times its return, DLY RET: exact at unity); returns the length */
static __attribute__((noinline)) uint32_t dly_block(int32_t *fb, dlyf_t *f, int32_t *dmix)
{
    int32_t n;
    f->k = 8192 - song.g[G_DFRES] * 6144 / 127;
    tsvf_coef_k(&f->c, song.g[G_DCOLOR] << 8, f->k);
    f->type = (uint8_t)song.g[G_DFTYPE];
    f->two = (uint8_t)(song.g[G_DFSLOPE] != 0);
    /* the loop gain over the filter's peak (Q12; LP / HP about 1 / k, PEAK 2 / k, BP 1, per stage): the first echo has
     * the resonance, the repeats at the cutoff fade as without the filter (FDBK below 100 % never runs away), the rest
     * faster; at 100 % the cutoff holds for ever. RES 0 (k 2): 4096, the loop as before, exact at 100 % */
    n = f->type == DLYF_BP ? 4096 : f->type == DLYF_PEAK ? f->k >> 1 : (f->k < 4096 ? f->k : 4096);
    if (f->two)
        n = (n * n) >> 12;
    *fb = (dly_fb(song.g[G_DFDBK]) * n) >> 12;
    *dmix = (int32_t)((uint32_t)(song.g[G_DMIX] * 258) * (uint32_t)FX_RETQ(RET_LVB(1)) >> 15);
    return delay_samples();
}
/* the loop's saturator (it was a clamp to int16): linear up to K = 28416 (-1.2 dB), above it a quadratic knee 8192
 * wide (slope 1 at the joint, 0 at its top) to 32512, under the int16 rails: no table, a few instructions only past
 * the knee. On a held loop (FDBK 100 %) more input saturates softly instead of clipping hard. (Measured on the golden
 * renders: the loud default-FDBK ones that reached the old clamp move least with this knee; one twice as wide moved
 * them 7 dB more.) */
/* the line's samples (2026-10-18: the tails sounded low-bit on the FM-1): the loop runs DLY_Q bits finer than the bus
 * (in << DLY_Q, 8x) and each sample is stored as a 16-bit float: sign, a 3-bit exponent, a 12-bit mantissa, cut toward
 * zero. Below 4096 (512 of the bus, -36 dBFS) it is linear at 1/8 of the bus' step, so a fading tail stays smooth 18 dB
 * further down and still ends at exactly 0 (the bus goes idle); above, 12 bits relative to the sample itself. Was int16
 * at half the bus' scale (in >> 1), each repeat cut to the bus' step. */
#define DLY_Q 3
AINL int16_t dly_enc(int32_t v)                     /* |v| <= 32512 << DLY_Q (the saturator's top) */
{
    uint32_t a = (uint32_t)(v < 0 ? -v : v), e = 0, t = a;
    while (t >= 4096u)
        t >>= 1, e++;                                   /* (at most 6 shifts: 260096 -> 4064) */
    if (e) {                                            /* (rounded to nearest: a held loop, FDBK 100 %, loses nothing on */
        a = (a + (1u << (e - 1u))) >> e;                /* average; below 4096 the sample is exact, so mul_tz still */
        if (a >= 4096u)                                 /* takes every tail to 0) */
            a >>= 1, e++;
    }
    return (int16_t)((v < 0 ? 0x8000u : 0u) | (e << 12) | a);
}
AINL int32_t dly_dec(int16_t c)
{
    uint32_t u = (uint16_t)c;
    int32_t m = (int32_t)((u & 0x0FFFu) << ((u >> 12) & 7u));
    return u & 0x8000u ? -m : m;
}
#define DLY_SAT_S 14
#define DLY_SAT_H (1 << (DLY_SAT_S - 2))
#define DLY_SAT_K (32512 - DLY_SAT_H)
AINL int32_t dly_sat(int32_t v)                     /* (v at DLY_Q: the knee on its integer part) */
{
    int32_t a = (v < 0 ? -v : v) >> DLY_Q;
    if (a > DLY_SAT_K) {
        a -= DLY_SAT_K;
        a = a > 2 * DLY_SAT_H ? 2 * DLY_SAT_H : a;
        a = (DLY_SAT_K + a - ((a * a) >> DLY_SAT_S)) << DLY_Q;   /* e - e^2 / 4H: H at e = 2H */
        v = v < 0 ? -a : a;
    }
    return v;
}

/* one SVF stage of the delay filter (dsp.c tsvf_tick's, st: its two states, then its two shifts' remainders carried to
 * the next sample: no bias, no dead band, and silence settles to exactly 0 by itself. tsvf_tick's floor shifts left an offset of a few hundred at low cutoffs, where
 * its a3 is tiny: the bus never went idle and 24 dB measured no steeper than 12). LP, HP (in - k bp - lp), BP (k bp:
 * unity at the cutoff), PEAK (lp - hp: unity away from the cutoff, the resonance's lift at it) */
FX_STEP int32_t dly_filt(const dlyf_t *f, int32_t s, int32_t *st)
{
    const tsvf_t *c = &f->c;
    int32_t v3 = s - st[1], v1, lp, kb;
    int64_t a = (int64_t)c->a1 * st[0] + (int64_t)c->a2 * v3 + st[2];
    v1 = (int32_t)(a >> 13);
    st[2] = (int32_t)(a - ((int64_t)v1 << 13));
    a = (int64_t)c->a2 * st[0] + (int64_t)c->a3 * v3 + st[3];
    lp = st[1] + (int32_t)(a >> 13);
    st[3] = (int32_t)(a - ((a >> 13) << 13));
    st[0] = clamp(2 * v1 - st[0], -(150000 << DLY_Q), 150000 << DLY_Q);
    st[1] = clamp(2 * lp - st[1], -(150000 << DLY_Q), 150000 << DLY_Q);
    if (f->type == DLYF_LP)
        return lp;
    kb = (int32_t)(((int64_t)f->k * v1) >> 12);
    if (f->type == DLYF_BP)
        return kb;
    return f->type == DLYF_HP ? s - kb - lp : lp - (s - kb - lp);
}

/* the delay: what goes into the line (the input and the feedback) through the filter, so the first echo is filtered
 * once and each repeat once more. The state is the caller's (2026-10-29: the send's, fx.dly_*, and each TDLY insert's,
 * fxi_send.c): its line buf (DLY_LEN samples), the write count *wp, the carried rounding *ec, the filter's states st[8];
 * the send's dly_step is this on its own, inlined as before */
FX_STEP int32_t dly_core(int16_t *buf, uint32_t m, uint32_t *wp, int32_t *ec, int32_t *st, int rd, int32_t in,
                         uint32_t dl, const dlyf_t *f, int32_t fb, int32_t dmix, int32_t *wr)
{                                                       /* (rd 0: the line not read, as 0: an insert from rest; m: its
                                                         * length - 1, FX MEMORY's for the send) */
    int32_t x = rd ? dly_dec(buf[(*wp - dl) & m]) : 0, v;     /* (DLY_Q: x << 1 of the bus, 8x finer) */
    int64_t p = (int64_t)x * fb;
    v = dly_filt(f, (in << (DLY_Q - 1)) + (int32_t)((p < 0 ? p + 0x7FFF : p) >> 15), st);   /* (mul_tz, 64-bit) */
    if (f->two)
        v = dly_filt(f, v, st + 4);
    v = dly_sat(v);
    {                                                   /* (the rounding error carried on: the stored stream keeps the exact sum,
                                                         * a held loop loses nothing; below 4096 a sample is exact, the carry 0) */
        int32_t w = v + *ec;
        int16_t c = dly_enc(w);
        *ec = w - dly_dec(c);
        buf[*wp & m] = c;
    }
    *wr |= v;
    (*wp)++;
    return mulq15(x >> (DLY_Q - 1), dmix);
}
FX_STEP int32_t dly_step(int32_t in, uint32_t dl, const dlyf_t *f, int32_t fb, int32_t dmix, int32_t *wr)
{
    return dly_core(dly_buf, DLY_CUR - 1u, &fx.dly_w, &fx.dly_ec, fx.dly_f, 1, in, dl, f, fb, dmix, wr);
}

#if REV_ROOM_CODE || REV_ALT
#include "reverb/rev_math.c"          /* 2^-x (XIP: when SIZE / DAMP change) */
#endif
#if REV_ALT
#include "reverb/reverb_alt.c"        /* PLATE (rvp_*), FDN8 (rvf_*), the shared line buffer */
#if FELUCCA_REV_AIRWIN
#include "reverb/reverb_airwin.c"     /* AIRWIN (rva_*): Airwindows' VerbTiny in the same ring */
#else
#define RVA_BUSY() 0
#define rva_clear() ((void)0)
#endif
#define REV_Q (RV_Q > REV_Q_ROOM ? RV_Q : REV_Q_ROOM)   /* the longest a value stays in a built tank, output samples */
#define REV_LP_BUSY() (REV_LP_ROOM() | RV_LP_BUSY() | RVA_BUSY())
#else
#define REV_Q REV_Q_ROOM
#define REV_LP_BUSY() REV_LP_ROOM()
#endif

#if REV_ROOM_CODE
/* reverb: two diffusers, then the four lines; r: line 0's read offset (Q8); returns left, *yr right */
#define REV_L0 (REV_N0 + REV_MOD + 2u)
#define REV_B1 REV_L0
#define REV_B2 (REV_B1 + REV_N1)
#define REV_B3 (REV_B2 + REV_N2)
/* fx_step for the lines' one-poles: their input (the Hadamard sum / 2) spans +-65535, so x - lp reaches +-131070
 * and a * b (b up to 32767 at DAMP 0) passed 2^31: the filter jumped far out of range, and after loud noise at a
 * low DAMP the loop held at the rails for ever. Here with b = 2 c + o: floor(a b / 2^15) = floor((a c + o (a >> 1))
 * / 2^14) (o a / 2 adds less than 1 / 2^14 past the floor), and |a c + (a >> 1)| < 131070 * 16383 + 65536 < 2^31.
 * fx_step's "at least 1" is max(p, min(a, 1)): 1 for a > 0, and for a <= 0 p >= a already (0 < b < 2^15). The
 * same value as fx_step wherever that did not overflow: bit-identical (every a, every b of both rates, checked).
 * (b is the block's, so b >> 1 and -(b & 1) are hoisted; with lpk = 32767 - 200 DAMP, odd, the mask folds away) */
AINL int32_t rev_lp_step(int32_t a, int32_t b)
{
    int32_t p = (a * (b >> 1) + ((a >> 1) & -(b & 1))) >> 14, m = a < 1 ? a : 1;
    return p > m ? p : m;
}
/* the ROOM's tank, its state the caller's (2026-10-29: the send's, rev_ap rev_line fx.ap_i fx.line_i fx.line_lp, and each
 * ROOM insert's, fxi_send.c): the diffusers' cells ap (REV_AP_N), the lines ln (REV_ROOM_LEN), their indices ai li, the
 * lines' one-poles lp. The send's rev_step is this on its own, inlined as before */
typedef struct {
    int16_t *ap, *ln;
    uint16_t *ai, *li;
    int32_t *lp;
} room_st_t;
FX_STEP int32_t room_core(const room_st_t *t, int32_t in, int32_t r, int32_t g, int32_t lpk, int32_t *yr, int32_t *wr)
{
    int32_t a = mulq15(in, 13000), o0, o1, o2, o3;
    uint32_t k;
    uint16_t *ai = t->ai, *li = t->li;
    int32_t *lp = t->lp;
    {
        int16_t *c = t->ap;
        for (k = 0; k < 2u; k++) {
            int32_t b = c[ai[k]], v = a + half_ap(b), w = clamp(v, -32768, 32767);
            c[ai[k]] = (int16_t)w;
            *wr |= w;
            a = b - (v >> 1);
            if (++ai[k] >= REV_AP[k])
                ai[k] = 0;
            c += REV_AP[k];
        }
    }
    {
        int16_t *c = t->ln;
        int32_t s0, s1, d0, d1, w0, w1, w2, w3;
        uint32_t ri = li[0] + ((uint32_t)r >> 8), rj;
        if (ri >= REV_L0)                               /* (the oldest sample is at line_i: reading */
            ri -= REV_L0;                               /* past it shortens line 0 by 0..2 REV_MOD) */
        rj = ri + 1u >= REV_L0 ? 0u : ri + 1u;
        o0 = c[ri] + (((c[rj] - c[ri]) * (r & 255)) >> 8);
        o1 = c[REV_B1 + li[1]];
        o2 = c[REV_B2 + li[2]];
        o3 = c[REV_B3 + li[3]];
        s0 = o0 + o1, d0 = o0 - o1, s1 = o2 + o3, d1 = o2 - o3;   /* Hadamard / 2: each feeds all four */
        lp[0] += rev_lp_step(((s0 + s1) >> 1) - lp[0], lpk);
        lp[1] += rev_lp_step(((d0 + d1) >> 1) - lp[1], lpk);
        lp[2] += rev_lp_step(((s0 - s1) >> 1) - lp[2], lpk);
        lp[3] += rev_lp_step(((d0 - d1) >> 1) - lp[3], lpk);
        w0 = clamp(mul_tz(lp[0], g) + a, -32768, 32767);
        w1 = clamp(mul_tz(lp[1], g) - a, -32768, 32767);
        w2 = clamp(mul_tz(lp[2], g) + a, -32768, 32767);
        w3 = clamp(mul_tz(lp[3], g) - a, -32768, 32767);
        c[li[0]] = (int16_t)w0;
        c[REV_B1 + li[1]] = (int16_t)w1;
        c[REV_B2 + li[2]] = (int16_t)w2;
        c[REV_B3 + li[3]] = (int16_t)w3;
        *wr |= w0 | w1 | w2 | w3;
        if (++li[0] >= REV_L0) li[0] = 0;
        if (++li[1] >= REV_LINE[1]) li[1] = 0;
        if (++li[2] >= REV_LINE[2]) li[2] = 0;
        if (++li[3] >= REV_LINE[3]) li[3] = 0;
    }
    *yr = o1 - o3;
    return o0 + o2;
}
#if FELUCCA_REV_ROOM
#define ROOM_SEND {rev_ap, rev_line, fx.ap_i, fx.line_i, fx.line_lp}   /* (the send's tank) */
FX_STEP int32_t rev_step(int32_t in, int32_t r, int32_t g, int32_t lpk, int32_t *yr, int32_t *wr)
{
    const room_st_t t = ROOM_SEND;
    return room_core(&t, in, r, g, lpk, yr, wr);
}
#endif
/* The ROOM above SIZE 90 (room_long, below, sets its gains): rev_step with every rounding in the loop unbiased. The
 * one-poles' steps and the loop gains' products round at random while the value is RM_RT or more (floor of the
 * product plus a uniform 0 .. 2^14 - 1 / 2^15 - 1), toward 0 below, as FDN8's (reverb_alt.c rv_rnd); the Hadamard's
 * halving adds a random bit, line 0's read rounds to the nearest. Rounding toward 0 took ~1/2 LSB a pass: at a long
 * SIZE a quiet send's tail sank out early (SIZE 126, a burst 20 dB down: RT60 11 s against 23 s loud; 127: 14 s);
 * with only that unbiased, the halving's floor (-1/4 LSB a pass) held a DC in the loop (-12 at SIZE 120, for ever).
 * A 0 stays 0 and a lone small value dies, so the tail still rings out to exactly 0. The products fit: the
 * one-pole's as rev_lp_step's plus u < 2^14 (131070 x 16383 + 65535 + 16383 < 2^31), the gain's 65535 x 32767 +
 * 32767 < 2^31. One function (the default's rev_step stays inlined as it was; this copy costs a call a sample, only
 * above the knee); the send x rm.in, 2^(-doublings / 8) (as FDN8's: a long tail
 * builds up, its headroom) */
#define RM_RT 8                  /* (FDN8: 32; here 8: a quiet send's long tail rings ~1.5 x longer, the floor dies) */
static struct {
    int32_t key, g, lpk;         /* the SIZE / DAMP the gains are for (RM_KEY; 0: not yet), the gains */
    int32_t in;                  /* the send's gain, Q15 (13000 up to the knee) */
    uint32_t rq;                 /* the random rounding's generator */
} rm;                            /* (.bss: room_gains fills it at the first block) */
#define RM_KEY() ((song.g[G_RSIZE] << 8 | song.g[G_RDAMP]) + 1)
#define RM_BIG(a) ((uint32_t)(a) + (RM_RT - 1u) > 2u * RM_RT - 2u)   /* |a| >= RM_RT */
AINL int32_t rev_lp_rnd(int32_t a, int32_t b, int32_t u)   /* rev_lp_step, at random (u: 0 .. 2^14 - 1) */
{
    int big = RM_BIG(a), m = a < 1 ? a : 1, p = (a * (b >> 1) + ((a >> 1) & -(b & 1)) + (big ? u : 0)) >> 14;
    return big || p > m ? p : m;
}
AINL int32_t rev_mul_rnd(int32_t a, int32_t g, int32_t u)  /* mul_tz, at random (u: 0 .. 2^15 - 1) */
{
    int32_t p = a * g;
    return (p + (RM_BIG(a) ? u : p < 0 ? 0x7FFF : 0)) >> 15;
}
/* (its state the caller's, as room_core's; gin the send's gain, *rq the random rounding's generator: the send's rm.in,
 * rm.rq, each ROOM insert's own generator) */
AINL int32_t room_long_core(const room_st_t *t, int32_t gin, uint32_t *rq, int32_t in, int32_t r, int32_t g, int32_t lpk,
                            int32_t *yr, int32_t *wr)
{
    int32_t a = mulq15(in, gin), o0, o1, o2, o3, w, any = 0;
    uint32_t k, q = *rq, ri, rj;
    int16_t *const ln = t->ln;
    uint16_t *ai = t->ai, *li = t->li;
    int32_t *lp = t->lp;
    for (k = 0; k < 2u; k++) {                          /* (the diffusers: rev_step's) */
        int16_t *c = t->ap + (k ? REV_A0 : 0u);
        int32_t b = c[ai[k]], x = a + half_ap(b);
        w = clamp(x, -32768, 32767);
        c[ai[k]] = (int16_t)w;
        any |= w;
        a = b - (x >> 1);
        if (++ai[k] >= REV_AP[k])
            ai[k] = 0;
    }
    ri = li[0] + ((uint32_t)r >> 8);
    if (ri >= REV_L0)
        ri -= REV_L0;
    rj = ri + 1u >= REV_L0 ? 0u : ri + 1u;
    o0 = ln[ri] + (((ln[rj] - ln[ri]) * (r & 255) + 128) >> 8);   /* (to the nearest) */
    o1 = ln[REV_B1 + li[1]];
    o2 = ln[REV_B2 + li[2]];
    o3 = ln[REV_B3 + li[3]];
    /* a line k (a constant: li / lp stay apart, rev_step's code at the default as before): its one-pole
     * toward v / 2 (the Hadamard x 2), the gain, the send (+-a), written; its index on */
#define RM_LN(k, v, sa, base, len)                                                                              \
    q = q * 1664525u + 1013904223u;                                                                             \
    lp[k] += rev_lp_rnd((((v) + (int32_t)((q >> 17) & 1u)) >> 1) - lp[k], lpk, (int32_t)(q >> 18));            \
    w = clamp(rev_mul_rnd(lp[k], g, (int32_t)((q >> 2) & 0x7FFFu)) + (sa), -32768, 32767);                      \
    ln[(base) + li[k]] = (int16_t)w;                                                                            \
    any |= w;                                                                                                   \
    if (++li[k] >= (len))                                                                                       \
        li[k] = 0
    RM_LN(0, o0 + o1 + o2 + o3, a, 0u, REV_L0);
    RM_LN(1, o0 - o1 + o2 - o3, -a, REV_B1, REV_N1);
    RM_LN(2, o0 + o1 - o2 - o3, a, REV_B2, REV_N2);
    RM_LN(3, o0 - o1 - o2 + o3, -a, REV_B3, REV_N3);
#undef RM_LN
    *rq = q;
    *wr |= any;
    *yr = o1 - o3;
    return o0 + o2;
}
/* one sample of a tank above the knee, its state t (the send's, a REV insert's: one copy of the code for both, 2026-10-29) */
static HOT __attribute__((noinline)) int32_t room_long_step(const room_st_t *t, uint32_t *rq, int32_t in, int32_t r,
                                                            int32_t g, int32_t lpk, int32_t *yr, int32_t *wr)
{
    return room_long_core(t, rm.in, rq, in, r, g, lpk, yr, wr);
}
#if FELUCCA_REV_ROOM
AINL int32_t room_step_long(int32_t in, int32_t r, int32_t g, int32_t lpk, int32_t *yr, int32_t *wr)
{
    const room_st_t t = ROOM_SEND;
    return room_long_step(&t, &rm.rq, in, r, g, lpk, yr, wr);
}
static HOT __attribute__((noinline)) void room_run_long(const int32_t *in, int32_t *wl, int32_t *wr, uint32_t n,
                                                        int32_t ma, int32_t mb, int32_t g, int32_t lpk, int32_t *wv)
{                                                       /* (a block at the full rate: out of fx_buses, whose ROOM */
    uint32_t i;                                         /*  loop keeps its code and registers) */
    const room_st_t t = ROOM_SEND;
    for (i = 0; i < n; i++) {
        int32_t rr;
        wl[i] += room_long_step(&t, &rm.rq, in[i], ma + (((mb - ma) * (int32_t)i) >> CTL_LOG2), g, lpk, &rr, wv);
        wr[i] += rr;
    }
}
#endif
/* SIZE up to RM_KNEE (90, the default): the loop gain 17000 + 104 SIZE (RT60 0.5 .. 1.44 s at DAMP 60), as ever. Above
 * it, as FDN8 (reverb_alt.c): the decay time doubles every RM_STEPS / 10 steps (exponential in RT60, even to the ear)
 * and 127 adds RM_FRZ8 / 8 doublings, a near-freeze; the loop runs room_step_long (unbiased rounding: above). The
 * loop gain's loss a pass (dB) is the knee's times rho = 2^-doublings. DAMP's one-pole lp = o + c (lp - o) loses
 * 10 log10(1 + K q) dB at w (q = c / (1 - c)^2, K = 2 - 2 cos w): q goes to q rho, so its loss shrinks with the
 * decay too (exactly at a light DAMP, the treble a little darker than the ratio at a heavy one: DAMP 127 at rho 1/2,
 * 4 kHz loses 1.4 x the ideal; FDN8's exact rv_lpc did not fit in flash): the treble's RT60 keeps about its ratio to
 * the bass', DAMP still sets it, a long tail does not go dull. Both once when SIZE / DAMP change (XIP). Measured:
 * tests/reverb_test.c t_long. 5b5ad0c's overflow safety holds: lpk stays 1 .. 32767 (rev_lp_step), g below 32768 */
#define RM_KNEE 90
#define RM_LONG() (song.g[G_RSIZE] > RM_KNEE)   /* above the knee: room_step_long */
#define RM_STEPS 90              /* SIZE steps per doubling of the decay time above the knee, x 10 */
#define RM_FRZ8 10               /* SIZE 127: this many eighths of a doubling more */
#define RM_L90 (5266993u >> 8)   /* -log2(26360 / 32768), the knee's loop gain, Q16 */
#define RM_INSH 3                /* the send above the knee: x 2^(-doublings / 2^RM_INSH), as FDN8 (RV_INSH) */
static uint32_t room_isqrt(uint32_t x)
{
    uint32_t r = 0, b = 1u << 30;
    for (; b; b >>= 2)
        if (x >= r + b)
            x -= r + b, r = (r >> 1) + b;
        else
            r >>= 1;
    return r;
}
static __attribute__((noinline)) void room_long(void)   /* the gains (XIP: rare; fx_buses calls it FAR) */
{
    int32_t s = song.g[G_RSIZE], d = song.g[G_RDAMP], y = s > RM_KNEE ? s - RM_KNEE : 0;
    uint32_t e = (uint32_t)y * ((10u << 24) / RM_STEPS) + (s >= 127 ? (uint32_t)RM_FRZ8 << 21 : 0u), rho, c, r, q;
    rm.key = RM_KEY();
    if (!y) {                                           /* up to the knee: as before the stretch */
        rm.g = 17000 + s * 104, rm.lpk = 32767 - d * 200, rm.in = 13000;
        return;
    }
    rho = (uint32_t)rv_exp2n(e);                        /* 2^(-e / 2^24), Q15 */
    rm.g = rv_exp2n((RM_L90 * rho) >> 7);               /* (Q16 x Q15 >> 7: Q24; < 2^31) */
    c = 1u + 200u * (uint32_t)d;                        /* DAMP's pole (32768 - lpk), Q15: 1 .. 25401 */
    r = 32768u - c;                                     /* (>= 7367: r r >> 15 >= 1656) */
    q = (((c << 15) / ((r * r) >> 15)) * (rho >> 3)) >> 12;   /* q rho, Q15 (q <= 15.4 x 2^15, x rho / 8: < 2^31) */
    c = ((2u * q) << 7) / ((2u * q + 32768u + (room_isqrt((4u * q + 32768u) << 9) << 3)) >> 8);   /* 2q / (2q + 1 + */
    rm.lpk = c >= 32767u ? 1 : 32768 - (int32_t)c;      /* sqrt(4q + 1)): the pole for q, Q15 */
    rm.lpk = rm.lpk > 32767 ? 32767 : rm.lpk;
    rm.in = (13000 * rv_exp2n(e >> RM_INSH)) >> 15;
}
AINL void room_gains(int32_t *g, int32_t *lpk)          /* this block's loop gain and damping (fx_buses) */
{
    if (rm.key != RM_KEY())
        FAR(room_long)();
    *g = rm.g, *lpk = rm.lpk;
}
AINL void room_skip_ix(uint16_t *ai, uint16_t *li, uint32_t n)   /* idle: the indices move on n tank samples (n <= CTL: */
{                                                                /* shorter than every line) */
    ai[0] = fx_wrap(ai[0], n, REV_AP[0]);
    ai[1] = fx_wrap(ai[1], n, REV_AP[1]);
    li[0] = fx_wrap(li[0], n, REV_L0);
    li[1] = fx_wrap(li[1], n, REV_LINE[1]);
    li[2] = fx_wrap(li[2], n, REV_LINE[2]);
    li[3] = fx_wrap(li[3], n, REV_LINE[3]);
}
AINL void room_skip(uint32_t n) { room_skip_ix(fx.ap_i, fx.line_i, n); }
#endif
/* every built tank's cells and filters but the shared line to 0: the ROOM's diffusers and low-passes, PLATE / FDN8's
 * low-passes and allpasses, AIRWIN's */
static void rev_cells_clear(void)
{
    uint32_t i;
#if REV_ALT
    rv_cells_clear();
    rva_clear();
#endif
#if FELUCCA_REV_ROOM
    for (i = 0; i < REV_AP_N; i++)
        rev_ap[i] = 0;
    for (i = 0; i < 4u; i++)
        fx.line_lp[i] = 0;
#endif
    (void)i;
}
/* every built tank's cells and filters to 0 (the bus then idle): the shared line and the rest */
static void rev_tank_clear(void)
{
    uint32_t i;
    for (i = 0; i < REV_CUR; i++)
        rev_line[i] = 0;
    rev_cells_clear();
}

#if REV_TANK_HALF
/* The half-rate tanks (PLATE, FDN8, AIRWIN): a tank step once per two output samples, on lines half as long as at 44.1 kHz. Only the reverb's send and return change; the dry mix and the other buses stay at 44.1 kHz.
 *   in:  a half-band low-pass, 15 taps (-14, 0, 39, 0, -90, 0, 321, 512, 321, 0, -90, 0, 39, 0, -14) / 1024
 *        (least squares: +-0.12 dB to 8 kHz, -0.8 dB at 9 kHz, -6 dB at 11 kHz, -37 dB or less from 14.5 kHz),
 *        then every second sample;
 *   out: the same filter at gain 2 between each two tank samples, per side (the first output of a pair: the
 *        eight-tap sum; the second: the tank sample three back).
 * Four multiplies a filter per pair; the latency 14 samples (0.32 ms, a little more pre-delay). Same loop
 * gain per pass and lines as long in seconds: the same decay time. The damping (rev_half_run): the one-pole
 * whose response at 22.05 kHz, with line 0's linear interpolation, is nearest the full rate's from 50 Hz to
 * 9 kHz (least squares in dB, fitted as a quadratic in lpk; tests/reverb_test.c checks the RT60). Every value
 * is an FIR of the send or the tank: at 0 in, 0 out (the idle skip, above, also waits for rev_half_any() to be
 * 0). Blocks are CTL long: an even number of samples. */
_Static_assert((CTL & 1) == 0, "the half-rate reverbs take the block in pairs");
static struct {
    int32_t e[16], l[16], r[16]; /* rings of 8, each value twice: h[j .. j + 7] newest first, no shifting. e: the */
    int32_t o[8];                /* send's newer sample of each pair, o (4): its older one; l, r: the tank's out */
    uint32_t j;
} rev_half;
AINL int32_t rev_half_any(void)                         /* any filter cell non-zero */
{
    return fx_any(rev_half.e, 16) | fx_any(rev_half.o, 8) | fx_any(rev_half.l, 16) | fx_any(rev_half.r, 16);
}
AINL int32_t rev_hb(const int32_t *h)                   /* the half-band's eight outer taps, x 1024 */
{
    return -14 * (h[0] + h[7]) + 39 * (h[1] + h[6]) - 90 * (h[2] + h[5]) + 321 * (h[3] + h[4]);
}
/* one sample of tank t at 22.05 kHz (t is a constant at every call: this folds to that tank's step) */
FX_STEP int32_t rev_tank_step(uint32_t t, int32_t y, int32_t r, int32_t g, int32_t lpk, int32_t *yr, int32_t *wv)
{
#if FELUCCA_REV_PLATE
    if (t == RT_PLATE)
        return rvp_step(y, yr, wv);
#endif
#if FELUCCA_REV_FDN8
    if (t == RT_FDN8)
        return rvf_step(y, yr, wv);
#endif
#if FELUCCA_REV_AIRWIN
    if (t == RT_AIRWIN)
        return rva_step(y, yr, wv);
#endif
    (void)t, (void)y, (void)r, (void)g, (void)lpk, (void)wv;
    *yr = 0;
    return 0;
}
/* one pair: in[0], in[1] -> tank t -> w*[0], w*[1] (added) */
FX_STEP void rev_half_pair(uint32_t t, const int32_t *in, int32_t *wl, int32_t *wr, int32_t r, int32_t g, int32_t lpk,
                           int32_t *wv)
{
    uint32_t j = rev_half.j = (rev_half.j - 1u) & 7u, q = j & 3u;
    int32_t y, ol, orr, *e = rev_half.e + j, *l = rev_half.l + j, *rr = rev_half.r + j;
    e[0] = e[8] = in[1];
    rev_half.o[q] = rev_half.o[q + 4u] = in[0];
    y = (rev_hb(e) + (rev_half.o[q + 3u] << 9)) >> 10;
    ol = rev_tank_step(t, y, r, g, lpk, &orr, wv);
    l[0] = l[8] = ol;
    rr[0] = rr[8] = orr;
    wl[0] += rev_hb(l) >> 9;
    wr[0] += rev_hb(rr) >> 9;
    wl[1] += l[3];
    wr[1] += rr[3];
}
/* a block of tank t (fx_buses' run_r); ma, mb: line 0's modulation at both ends */
FX_STEP void rev_half_run(uint32_t t, const int32_t *rev_in, int32_t *wl, int32_t *wr, uint32_t n, int32_t ma,
                          int32_t mb, int32_t g, int32_t lpk, int32_t *wv)
{
    uint32_t i;
#if FELUCCA_REV_PLATE
    if (t == RT_PLATE) {
        if (song.g[G_RSIZE] != rv.size || song.g[G_RDAMP] != rv.damp)
            FAR(rvp_params)();                          /* (reverb_alt.c: XIP, only when SIZE / DAMP changed) */
        rvp_lfo();
    }
#endif
#if FELUCCA_REV_FDN8
    if (t == RT_FDN8) {
        if (song.g[G_RSIZE] != rv.size || song.g[G_RDAMP] != rv.damp)
            FAR(rvf_params)();
        rvf_lfo();
    }
#endif
#if FELUCCA_REV_AIRWIN
    if (t == RT_AIRWIN && (song.g[G_RSIZE] != rv.size || song.g[G_RDAMP] != rv.damp))
        FAR(rva_params)();
#endif
    for (i = 0; i < n; i += 2u)
        rev_half_pair(t, rev_in + i, wl + i, wr + i, ma + (((mb - ma) * (int32_t)i) >> CTL_LOG2), g, lpk, wv);
}
FX_STEP void rev_half_skip(uint32_t t, uint32_t n)      /* idle: n output samples, n / 2 in the tank */
{
    n >>= 1;
#if REV_ALT
    rv.p -= n;
#endif
    (void)t;
}
static void rev_half_clear(void)                        /* its cells to 0 */
{
    uint32_t i;
    for (i = 0; i < 16u; i++)
        rev_half.e[i] = rev_half.l[i] = rev_half.r[i] = rev_half.o[i & 7u] = 0;
}
#define REV_HALF_BUSY() rev_half_any()
#else
#define REV_HALF_BUSY() 0
#endif

#if FELUCCA_SPRING
#include "spring/spring.c"            /* SPRING (from Felucca 1.0) */
#endif

/* one block of tank t (a constant at every call); ma, mb: line 0's modulation at both ends of the block; run: the
 * tank is not idle (fx_buses: run_r), else its indices move on. SPRING keeps its own idle state (spring.c) */
FX_STEP void rev_tank_run(uint32_t t, const int32_t *rev_in, int32_t *wl, int32_t *wr, uint32_t n, int32_t ma,
                          int32_t mb, int32_t g, int32_t lpk, int run, int32_t *wv)
{
#if FELUCCA_SPRING
    if (t == RT_SPRING) {
        spring_run(rev_in, wl, wr, n);
        return;
    }
#endif
#if FELUCCA_REV_ROOM
    if (t == RT_ROOM) {
        uint32_t i;
        if (run && RM_LONG()) {                         /* (above the knee: unbiased rounding, room_step_long) */
            room_run_long(rev_in, wl, wr, n, ma, mb, g, lpk, wv);
        } else if (run) {
            lpk |= 1;                                   /* (32767 - 200 DAMP up to the knee, odd already: said so, */
            for (i = 0; i < n; i++) {                   /*  rev_lp_step's mask folds away as before room_long) */
                int32_t rr;
                wl[i] += rev_step(rev_in[i], ma + (((mb - ma) * (int32_t)i) >> CTL_LOG2), g, lpk, &rr, wv);
                wr[i] += rr;
            }
        } else {
            room_skip(n);
        }
        return;
    }
#endif
#if REV_TANK_HALF
    if (run)
        rev_half_run(t, rev_in, wl, wr, n, ma, mb, g, lpk, wv);
    else
        rev_half_skip(t, n);
#endif
    (void)t, (void)rev_in, (void)wl, (void)wr, (void)n, (void)ma, (void)mb, (void)g, (void)lpk, (void)run, (void)wv;
}

/* the reverb bus for one block (fx_buses): the tank TYPE picks. FELUCCA_REV_PROFILE (a measurement build): a function
 * of its own, so the emulator's FM1_HOT counts it apart; else ROOM alone is inlined (RAM code), the others run from
 * main RAM (RAMTEXT is full) */
#if FELUCCA_REV_PROFILE
#define REV_BUS_FN static HOT __attribute__((noinline))
#elif REV_MULTI || !FELUCCA_REV_ROOM
#define REV_BUS_FN static HOT2 __attribute__((noinline))
#else
#define REV_BUS_FN FX_STEP
#endif
#if REV_MULTI
/* Several built: TYPE (rev_type.c) picks one. A change: the running tank fades out over REV_FADE blocks (~6 ms, as
 * a mute), then every tank is cleared (no old tail left in the shared line) and the new one starts from silence,
 * idle until it is sent something. An idle old tank (nothing in its lines) is switched at once. The tanks' blocks
 * run from main RAM, the change itself from XIP (rare) */
#define REV_FADE 8u
_Static_assert(REV_FADE * CTL == 256u, "the fade's gain: a shift");
static struct {
    uint8_t type, fade;          /* the tank running (RT_*), the fade's blocks left (0: none) */
} rsel = {REV_FIRST, 0};
static HOT2 __attribute__((noinline)) void rev_run(uint32_t t, const int32_t *rev_in, int32_t *wl, int32_t *wr,
                                                   uint32_t n, int32_t ma, int32_t mb, int32_t g, int32_t lpk, int run,
                                                   int32_t *wv)
{
#if FELUCCA_REV_ROOM
    if (t == RT_ROOM) {
        rev_tank_run(RT_ROOM, rev_in, wl, wr, n, ma, mb, g, lpk, run, wv);
        return;
    }
#endif
#if FELUCCA_REV_PLATE
    if (t == RT_PLATE) {
        rev_tank_run(RT_PLATE, rev_in, wl, wr, n, ma, mb, g, lpk, run, wv);
        return;
    }
#endif
#if FELUCCA_REV_FDN8
    if (t == RT_FDN8) {
        rev_tank_run(RT_FDN8, rev_in, wl, wr, n, ma, mb, g, lpk, run, wv);
        return;
    }
#endif
#if FELUCCA_REV_AIRWIN
    if (t == RT_AIRWIN) {
        rev_tank_run(RT_AIRWIN, rev_in, wl, wr, n, ma, mb, g, lpk, run, wv);
        return;
    }
#endif
#if FELUCCA_SPRING
    if (t == RT_SPRING)
        spring_run(rev_in, wl, wr, n);
#endif
}
AINL uint32_t rev_want(void)                            /* TYPE's algorithm (rev_type.c rev_cur, inlined: no call */
{                                                       /* from RAM code to XIP) */
    uint32_t i = (uint32_t)bp_set[BPS_RTYPE];
    return REV_ALGO[i < REV_NLIST ? i : 0u];
}
/* the change done (XIP: rare): every tank to silence, TYPE's from the next block */
static __attribute__((noinline)) void rev_switch(void)
{
    rev_tank_clear();
#if REV_TANK_HALF
    rev_half_clear();
#endif
#if FELUCCA_SPRING
    spring_clear();
#endif
#if REV_ALT
    rv.size = -1;                                       /* (the new tank's gains: its rv_params, next block) */
#endif
    fx.rev_q = FX_Q_MAX;                                /* (idle: every cell 0) */
    rev_seen();                                         /* (TYPE turned: a stand-in no more, rev_type.c) */
    rsel.type = (uint8_t)rev_cur();
}
#endif
REV_BUS_FN void rev_bus(const int32_t *rev_in, int32_t *wl, int32_t *wr, uint32_t n, int32_t ma, int32_t mb,
                        int32_t g, int32_t lpk, int run, int32_t *wv)
{
#if REV_MULTI
    uint32_t t = rsel.type, i, f;
    int32_t tl[CTL], tr[CTL];
    if (rev_want() != t && !rsel.fade) {
        if (!run && t != RT_SPRING) {                   /* (nothing in the old tank: the wet stays 0) */
            FAR(rev_switch)();
            return;
        }
        rsel.fade = REV_FADE;
    }
    if (!rsel.fade) {
        rev_run(t, rev_in, wl, wr, n, ma, mb, g, lpk, run, wv);
        return;
    }
    for (i = 0; i < n; i++)                             /* fading: the old tank's block, its gain going down */
        tl[i] = tr[i] = 0;
    rev_run(t, rev_in, tl, tr, n, ma, mb, g, lpk, run, wv);
    f = rsel.fade;
    for (i = 0; i < n; i++) {
        uint32_t gg = ((f << CTL_LOG2) - i) << 8;       /* 65536 .. 256 over the REV_FADE x CTL samples */
        wl[i] += mulq16(tl[i], gg);
        wr[i] += mulq16(tr[i], gg);
    }
    if (--rsel.fade == 0) {
        FAR(rev_switch)();
        *wv = 0;                                        /* (what it wrote is cleared: the bus idle) */
    }
#else
    rev_tank_run(REV_FIRST, rev_in, wl, wr, n, ma, mb, g, lpk, run, wv);
#endif
}

#if FELUCCA_FX_REVERB
/* The reverb bus' off state, for the CPU guard and for REV RET at 0 (2026-10-12: every build with the reverb; the
 * guard's level is the constant 0 without FELUCCA_CPU_GUARD).
 * The CPU guard's REVERB level (cpuguard.h CG_L_REVERB; docs/CPU-GUARD.md). An overloaded half is late, and a late
 * half clicks: with the reverb on, the tank alone costs about as much as the rest of an idle mix (FDN8 at SIZE 124
 * in the emulator at 96 MHz: 584 -> 1524 us a half), and a tail sounds on with nothing left to shed. From this level
 * on the bus' wet fades out over one half (REV_GFADE blocks, as the TYPE change), then the bus is off: its send not
 * heard, its tank not run; the line is cleared a chunk a block (REV_GCHUNK samples, from XIP: no 16 or 32 KB clear in
 * one half of an overloaded interrupt), then its filters. When the level comes off (the load the reverb saved fits
 * again: cpuguard.c, its gain) the send comes back into a silent tank, its tail building up anew. rev_live: what the
 * bus runs, or would, now (cpuguard.c cg_useful): a REV RET at 0 runs nothing, nothing to shed there.
 * REV RET at 0 (core.h G_RRET): the bus off at once (no fade: its gain is 0 already), the line cleared as the guard's,
 * then off; turned up again, the bus comes back into a silent tank, as after the guard */
#define CG_REV 1
#define REV_GFADE (HALF_FRAMES / CTL)
#define REV_GCHUNK 512u
_Static_assert(REV_GFADE * CTL == 256u, "the guard's fade: a shift");
enum { RG_ON, RG_FADE, RG_CLEAR, RG_OFF };
static struct {
    uint8_t st;                  /* RG_*: on, fading out, off while the line is cleared, off */
    uint8_t fade;                /* the fade's blocks left */
    uint32_t clr;                /* the line cleared up to here (RG_CLEAR) */
} rgd;
static volatile uint8_t rev_live;
static __attribute__((noinline)) void rev_gclear(void)  /* (XIP: a block while RG_CLEAR) */
{
    uint32_t i = rgd.clr, e = i + REV_GCHUNK, len = REV_CUR;
    e = e < len ? e : len;
    for (; i < e; i++)
        rev_line[i] = 0;
    rgd.clr = e;
    if (e < len)
        return;
    rev_cells_clear();
#if REV_TANK_HALF
    rev_half_clear();
#endif
#if FELUCCA_SPRING
    spring_clear();
#endif
    fx.rev_q = FX_Q_MAX;                                /* (idle: every cell 0) */
    rgd.st = RG_OFF;
}
/* a block's start: the state from the level (cpuguard.h) and what the bus would run -> RG_* for this block. Not
 * before the line is clear does the bus come back on */
AINL uint32_t rev_guard(int run)
{
    int z = !song.g[G_RRET];                            /* (REV RET at 0) */
#if FXM_NEED
    if (fxm_off & 4u) {                                 /* (FXB_R: its line not placed, fx_arena.c: off, nothing */
        rev_live = 0;                                   /* cleared nor run; placed again, the main loop clears it) */
        rgd.st = RG_OFF;
        return RG_OFF;
    }
#endif
    rev_live = (uint8_t)(run && !z);
    if (CG_LEVEL >= CG_L_REVERB || z) {
        if (rgd.st == RG_ON) {                          /* (an idle tank: every cell 0 already, nothing to clear) */
            rgd.st = !run ? RG_OFF : z ? RG_CLEAR : RG_FADE;
            rgd.fade = REV_GFADE;
            rgd.clr = 0;
        }
    } else if (rgd.st == RG_OFF) {
        rgd.st = RG_ON;
    }
    return rgd.st;
}
/* the reverb's block but the common one (the bus on, REV RET at unity: the tank straight into the wet), from main RAM
 * (HOT2: RAMTEXT is full). rev_pre: the wet so far (the chorus, the delay) into tl / tr and the wet to 0, so that the
 * tank's block (fx_buses, into the wet as ever) is the reverb's alone; rev_post: the guard fading (its gain down over
 * REV_GFADE blocks) and REV RET (Q15) together on it, tl / tr added back; off: no tank, the line cleared a chunk a
 * block. At REV RET unity the fade is the guard's as before, sample for sample */
static HOT2 __attribute__((noinline)) void rev_pre(uint32_t rg, int32_t *tl, int32_t *tr, int32_t *wl, int32_t *wr,
                                                   uint32_t n)
{
    uint32_t i;
    for (i = 0; (rg == RG_ON || rg == RG_FADE) && i < n; i++) {
        tl[i] = wl[i], tr[i] = wr[i];
        wl[i] = wr[i] = 0;
    }
}
static HOT2 __attribute__((noinline)) void rev_post(uint32_t rg, const int32_t *tl, const int32_t *tr, int32_t *wl,
                                                    int32_t *wr, uint32_t n, int32_t *wv)
{
    uint32_t i, f = rg == RG_FADE ? rgd.fade : 0u, rq = (uint32_t)FX_RETQ(RET_LVB(2));
    if (rg != RG_ON && rg != RG_FADE) {
        if (rg == RG_CLEAR)
            FAR(rev_gclear)();
        *wv = 0;
        return;
    }
    for (i = 0; i < n; i++) {
        uint32_t gg = f ? (((f << CTL_LOG2) - i) << 8) * rq >> 15 : rq << 1;   /* Q16: the fade 65536 .. 256, x REV RET */
        wl[i] = tl[i] + mulq16(wl[i], gg);
        wr[i] = tr[i] + mulq16(wr[i], gg);
    }
    if (f) {
        if (--rgd.fade == 0) {
            rgd.st = RG_CLEAR;
            rgd.clr = 0;
        }
        *wv = 1;                                        /* (the line holds the tail until it is cleared) */
    }
}
#else
#define CG_REV 0
#endif
/* the returns' part of a block's plan (fx_buses), from main RAM (HOT2: RAMTEXT is full; a call a block): run, the buses
 * with something to run (FXB_C the chorus, FXB_D the delay, FXB_R the reverb) -> those that run: a return at 0 not
 * (core.h G_CRET G_DRET; its line cleared from XIP first, cho_zero / dly_zero), the reverb as rev_guard says (the CPU
 * guard, REV RET at 0); FXB_CG: CHO RET below unity (cho_gain); FXB_RS: the reverb's slow path (rev_pre / rev_post);
 * the reverb's RG_* from bit FXB_RG on */
#define FXB_C 1u
#define FXB_D 2u
_Static_assert(FXB_C == 1u && FXB_D == 2u, "fx_ret_block: fxl_lent's bits (fx_slots.c) are FXB_C FXB_D");
#define FXB_R 4u                                        /* (rev_guard's fxm_off test: 4) */
#define FXB_BUILT ((FELUCCA_FX_CHORUS ? FXB_C : 0u) | (FELUCCA_FX_DELAY ? FXB_D : 0u) | (FELUCCA_FX_REVERB ? FXB_R : 0u))
#define FXB_CG 8u
#define FXB_RS 16u
#define FXB_RG 8
static HOT2 __attribute__((noinline)) uint32_t fx_ret_block(uint32_t run)
{
#if FXM_NEED
    fxm_tick++;
    run &= ~(uint32_t)fxm_off;                         /* a line not in the arena (fx_arena.c): its bus not run */
#endif
#if INS_LIM
    run &= ~(uint32_t)fxl_lent;                        /* a line lent to the inserts (fxi.c, the main loop): its bus not
                                                        * run, its line untouched (no step, no RET-0 clear) until it is
                                                        * handed back (FXB_C FXB_D: fxl_lent's bits 0 1) */
#endif
#if CG_REV
    uint32_t rg = rev_guard((int)(run & FXB_R));
    if (rg != RG_ON && rg != RG_FADE)
        run &= ~FXB_R;                                  /* (off: no tank run, the wet not written by the bus) */
    run |= rg << FXB_RG | (rg != RG_ON || RET_LVB(2) < 127 ? FXB_RS : 0u);
#endif
    if ((run & FXB_C) && (!song.g[G_CRET] || fxz.cclr)) {
        run &= ~FXB_C;
        FAR(cho_zero)();
    }
    if ((run & FXB_D) && (!song.g[G_DRET] || fxz.dclr)) {
        run &= ~FXB_D;
        FAR(dly_zero)();
    }
    return run | ((run & FXB_C) && RET_LVB(0) < 127 ? FXB_CG : 0u);
}
/* CHO RET between 0 and unity (fx_buses; core.h G_CRET): the chorus' block (the wet so far, its alone) times its
 * return, Q15 (< 32768: no overflow), from main RAM (HOT2); returns the right's last (the returns' tap). Unity: not
 * called, the chorus as before */
static HOT2 __attribute__((noinline)) int32_t cho_gain(int32_t *wl, int32_t *wr, uint32_t n)
{
    int32_t g = FX_RETQ(RET_LVB(0));
    uint32_t i;
    for (i = 0; i < n; i++) {
        wl[i] = (wl[i] * g) >> 15;
        wr[i] = (wr[i] * g) >> 15;
    }
    return wr[n - 1u];
}
/* the mixer's MASTER page (op_mixdraw.c): the FX returns' levels, CHO DLY REV. One sample of each return a block (its
 * last: the chorus' right, the delay's, the reverb's right as what it added to wet_r), the largest |value| kept, never
 * lowered here: the main loop empties it (ui/meters.c meter_tap), as trk.peak. Out of the per-sample loops and out of
 * RAMTEXT (HOT2: main RAM): fx_buses pays a call a block. 32767 = 0 dBFS, as a track's peak */
static volatile int32_t fx_ret_pk[3];
#if FELUCCA_USB_AUDIO
/* SYSTEM > USB AUDIO's RET A B C (io/usb/ua_tap.h ua_ret): a stage of line j: what it adds to l / r is its output.
 * UA_RET_SUB before it, UA_RET_ADD after it (or ADD alone for a stage that writes l / r whole: the chorus). The test
 * inline, a test a line a block while none is routed; the loop a call, here (HOT2: with the stages, a sound-side file's,
 * so the release keeps it beside them in RAM) */
static HOT2 __attribute__((noinline)) void ua_ret_acc(uint32_t j, const int32_t *l, const int32_t *r, uint32_t n, int32_t sg)
{
    int32_t *a = ua_ret[j % 3u][0], *b = ua_ret[j % 3u][1];
    uint32_t i;
    if (sg < 0)
        for (i = 0; i < n; i++)
            a[i] -= l[i], b[i] -= r[i];
    else
        for (i = 0; i < n; i++)
            a[i] += l[i], b[i] += r[i];
}
#define UA_RET_SUB(j, l, r, n) do { if (ua_ret_live >> (j) & 1u) ua_ret_acc(j, l, r, n, -1); } while (0)
#define UA_RET_ADD(j, l, r, n) do { if (ua_ret_live >> (j) & 1u) ua_ret_acc(j, l, r, n, 1); } while (0)
#else
#define UA_RET_SUB(j, l, r, n) ((void)0)
#define UA_RET_ADD(j, l, r, n) ((void)0)
#endif
/* the SCOPE on a return (the user, 2026-10-31: "if i am on, say, ret C on mixer, i click home ... it should go to scope ret C"):
 * scope_src SCOPE_RET0 + line j, the line's output after its POST and level (what it gives the master), into the visualiser's
 * ring: SC_RET with sg -1 before the stage that adds it (a mark), 1 after (the take), 0 for a block written whole. A test a
 * line a block, the copy only for the one looked at (scope_ret_acc, below with the ring; RAM code, HOT2, with the stages) */
static volatile uint8_t scope_src;
static HOT2 __attribute__((noinline)) void scope_ret_acc(const int32_t *l, const int32_t *r, uint32_t n, int32_t sg);
#define SCOPE_RET0 5u
#define SC_RET(j, l, r, n, sg) do { if (scope_src == SCOPE_RET0 + (j)) scope_ret_acc(l, r, n, sg); } while (0)
static int32_t ret_cd[CTL];                             /* the wet (right) before the reverb: the chorus and the delay's, to tell the reverb's own */
/* the tap: each return's largest |sample| of the block, as a track's peak (fx_mix_part: the block's largest, post level) */
static HOT2 __attribute__((noinline)) int32_t fx_rev_pk(const int32_t *wr, uint32_t n)
{
    int32_t a, v = 0;
    uint32_t i;
    for (i = 0; i < n; i++) {                           /* (the reverb: what it added to the right wet) */
        a = wr[i] - ret_cd[i];
        a = a < 0 ? -a : a;
        v = a > v ? a : v;
    }
    return v;
}
static HOT2 __attribute__((noinline)) void fx_ret_tap(int32_t cpk, int32_t dpk, int32_t rpk)
{
    int32_t v[3], k;
    v[0] = cpk, v[1] = dpk, v[2] = rpk;
    for (k = 0; k < 3; k++)
        if (v[k] > fx_ret_pk[k])
            fx_ret_pk[k] = v[k];
}
/* The reverb one block late on the second core (FELUCCA_DUAL 2, perf/mots-asm 2026-10-13; DUAL_REV=0: never). While
 * CPU1 is up (dual.c sets rev_late each block it posts a job), fx_buses does not run the reverb's block: it keeps the
 * send and the block's decisions (the LFO's read points, the ROOM's gains, fx_ret_block's plan: the guard, REV RET),
 * and the tank runs them during the next block's render, on whichever core dual.c's split gives it (rev_job), its
 * wet heard then: 32 samples (0.73 ms) later than the dry. The tank's state moves in the same order as inline (the
 * decision of a block, its tank, the next decision), so the wet is the inline wet one block later, sample for
 * sample. With CPU1 down (a DUAL build with 2ND CORE OFF, never up, or put down by a fault or a timeout) the reverb
 * runs inline as before; at the switch (CPU1 going down with a block kept) that block's tank runs on CPU0 and its
 * wet is skipped: the tail jumps one block (32 samples) once, in the block after the fault's own late half. Never in a single-core build: the
 * host's renders (tests/golden.txt) are unchanged */
#ifndef DUAL_REV
#define DUAL_REV 1
#endif
#define REV_LATE (DUAL_RENDER && DUAL_REV && FELUCCA_FX_REVERB)
#if REV_LATE
static struct {
    int32_t in[CTL];             /* the block's send */
    int32_t l[CTL], r[CTL];      /* its wet (rev_job) */
    int32_t ma, mb, g, lpk, wv;  /* the block's read points and ROOM gains; what the tank wrote (fx_q) */
    uint32_t plan;               /* fx_ret_block's plan: FXB_R, FXB_RS, the guard's RG_* */
    uint8_t pend, done;          /* a block kept, not heard yet; its tank run */
} rvj;
static uint8_t rev_late;         /* this block: keep the reverb's block for the next (dual.c: CPU1 has a job) */

/* the reverb's block added into l / r: the tank and the guard's / REV RET's gain on it (rev_pre / rev_post keep what
 * l / r held apart). fx_buses' inline block (on the wet) and the kept block's (rev_job, on zeroes) alike */
static HOT2 __attribute__((noinline)) void rev_block(const int32_t *in, int32_t *l, int32_t *r, int32_t ma,
                                                     int32_t mb, int32_t g, int32_t lpk, uint32_t plan, int32_t *wv)
{
#if CG_REV
    {
        int32_t tl[CTL], tr[CTL];
        uint32_t rg = plan >> FXB_RG;
        int slow = (int)(plan & FXB_RS);
        if (slow)
            rev_pre(rg, tl, tr, l, r, CTL);
        if (rg == RG_ON || rg == RG_FADE)
            rev_bus(in, l, r, CTL, ma, mb, g, lpk, (plan & FXB_R) != 0, wv);
        if (slow)
            rev_post(rg, tl, tr, l, r, CTL, wv);
    }
#else
    rev_bus(in, l, r, CTL, ma, mb, g, lpk, (plan & FXB_R) != 0, wv);
#endif
}
static HOT2 __attribute__((noinline)) void rev_job(void)   /* the kept block's tank (either core: dual.c dual_run) */
{
    uint32_t i;
    for (i = 0; i < CTL; i++)
        rvj.l[i] = rvj.r[i] = 0;
    rvj.wv = 0;
    rev_block(rvj.in, rvj.l, rvj.r, rvj.ma, rvj.mb, rvj.g, rvj.lpk, rvj.plan, &rvj.wv);
    rvj.done = 1;
}
#endif

/* ---- the sends between the returns (fx_slots.c rs_amt: A -> B, A -> C, B -> C). rs_block (mix_finish, a call a block)
 * plans the block: the lines in the returns' order (rs_ord: A's line, B's, C's, then any line with no return), the sends
 * heard (rs_on: bit k for rs_amt[k], its gain ramped over the block from rs_cur to rs_to, Q15 as a track's send) and the
 * line each comes from and goes to. Every send at 0 (and ramped down): rs_on 0, the returns render as before (rt_run,
 * then fx_buses' buses in their own order), nothing else runs. Else fx_buses runs the returns in rs_ord, each return's
 * output (the difference it made to the wet, or to the mix for a return holding another type: rt_line) tapped (rs_mark,
 * rs_tap) into the lines to its right before they run: one order, no loop back, no latency added */
static int32_t send_c[CTL], send_d[CTL], send_r[CTL], mix_l[CTL], mix_r[CTL];   /* (defined below) */
static HOT2 __attribute__((noinline)) void rt_line(uint32_t j, uint32_t n);    /* (below) */
static uint32_t rs_on, rs_srcm;                       /* (rs_srcm: the lines a send leaves) */
static uint8_t rs_ord[3] = {0, 1, 2}, rs_sl[RS_N], rs_dl[RS_N];
static int32_t rs_cur[RS_N], rs_to[RS_N];
#define RS_FBG 65                                       /* (a feedback send's gain law: 127 x 65 / 32768, 0.25) */
static int32_t rs_pre_v[CTL] __attribute__((section(".pool")));   /* a source's output before its stage (mono) */
static int32_t rs_tl[CTL] __attribute__((section(".pool"))), rs_tr[CTL] __attribute__((section(".pool")));   /* the wet
                                                        * before the chorus (a chain); (the pool: main RAM is full) */
#if FELUCCA_RET_FB
/* the feedback sends (RET_FB: B -> A, C -> A, C -> B). A line a feedback send leaves keeps its output of the block (rs_fbv,
 * mono), DC-blocked (rs_dcx / rs_dcy), levelled (rs_fbe / rs_fbg: a limiter, the block's peak held over RS_FBT, -12 dBFS,
 * released over ~0.4 s) and soft-clipped (rs_soft); the return it goes to (to its left: it runs first) adds that copy the
 * next block. So the loop's latency is one block (32 samples, 0.73 ms), nothing in a block hears itself, and what goes
 * round is bounded: no loop runs away whatever the returns hold (DIST, a delay at FDBK 120); a loop with more than unity
 * gain (a resonant delay) settles at the limiter's level instead of climbing. Its gain law: a quarter of a forward send's
 * (127: 0.25, RS_FBG). rs_fbm: the lines keeping a copy; rs_fbnz: those whose copy was not all 0 (a woken bus, rs_wake).
 * All on the core that runs mix_finish: nothing crosses to the second core */
#define RS_FBT 8192
static int32_t rs_fbv[3][CTL] __attribute__((section(".pool")));   /* (the pool: main RAM is full) */
static int32_t rs_dcx[3], rs_dcy[3], rs_fbe[3], rs_fbg[3] = {32768, 32768, 32768};
static uint32_t rs_fbm, rs_fbnz;
AINL int32_t rs_soft(int32_t x)                         /* |x| up to 0.5 FS as it is, above it a quarter, 1.0 FS at most */
{
    int32_t a = x < 0 ? -x : x;
    a = a > 16384 ? 16384 + ((a - 16384) >> 2) : a;
    a = a > 32767 ? 32767 : a;
    return x < 0 ? -a : a;
}
#endif
static __attribute__((noinline)) uint32_t rs_block(void)   /* (XIP: a call a block, FAR) */
{
    uint32_t k, j, on = 0, s, n = 0, srcm = 0, lnl = fxs_lnl;
    uint8_t ln[FX_NSLOT] = {0xFF, 0xFF, 0xFF, 0xFF};    /* a return slot's line (none: 0xFF) */
    for (j = 0; j < 3u; j++)
        if (lnl >> j & 1u)
            ln[fxs_rsl[j] % FX_NSLOT] = (uint8_t)j;
    for (k = 0; k < RS_N; k++) {
        int ok = ln[RS_SRC[k]] < 3u && ln[RS_DST[k]] < 3u;
        rs_to[k] = ok ? rs_amt[k] * (k < RS_NF ? 258 : RS_FBG) : 0;   /* (a feedback send: a quarter, RS_FBG) */
        if (!ok)
            rs_cur[k] = 0;                              /* (a return emptied: its sends gone, at once) */
        if (rs_to[k] | rs_cur[k])
            on |= 1u << k, rs_sl[k] = ln[RS_SRC[k]], rs_dl[k] = ln[RS_DST[k]], srcm |= 1u << rs_sl[k];
    }
    rs_srcm = srcm;
#if FELUCCA_RET_FB
    {
        uint32_t fbm = 0;
        for (k = RS_NF; k < RS_N; k++)
            fbm |= (on >> k & 1u) << rs_sl[k] % 3u;
        for (j = 0; j < 3u; j++)
            if ((fbm >> j & 1u) && !(rs_fbm >> j & 1u)) {   /* (a line starting a copy: none of an old one) */
                for (k = 0; k < CTL; k++)
                    rs_fbv[j][k] = 0;
                rs_dcx[j] = rs_dcy[j] = rs_fbe[j] = 0, rs_fbg[j] = 32768;
                rs_fbnz &= ~(1u << j);
            }
        rs_fbm = fbm;
    }
#endif
    if (on) {
        for (s = 1; s < FX_NSLOT; s++)
            if (ln[s] < 3u)
                rs_ord[n++] = ln[s];
        for (j = 0; j < 3u; j++)
            if (!(lnl >> j & 1u))
                rs_ord[n++] = (uint8_t)j;
    }
    return rs_on = on;
}
/* the lines that hear a send from a line that may sound (live: a bit a line, from the buses' run and the returns holding
 * another type; in the returns' order, so a chain A -> B -> C wakes C): the buses to run although their own send is quiet */
static __attribute__((noinline)) uint32_t rs_wake(uint32_t live)   /* (XIP: a call a block, FAR) */
{
    uint32_t k;
#if FELUCCA_RET_FB
    for (k = RS_NF; k < RS_N; k++)                      /* (a feedback send: the copy of the block before) */
        if ((rs_on >> k & 1u) && (rs_fbnz >> rs_sl[k] & 1u))
            live |= 1u << rs_dl[k];
#endif
    for (k = 0; k < RS_NF; k++)
        if ((rs_on >> k & 1u) && (live >> rs_sl[k] & 1u))
            live |= 1u << rs_dl[k];
    return live;
}
/* a chain's stages (fx_buses, from main RAM: a call a line a block). rs_start: the wet cleared (every bus adds into it,
 * the chorus' block too: rs_cho0 / rs_cho1 keep what the wet held around it, as rev_pre / rev_post), its place kept */
static int32_t *rs_w[2];
static HOT2 __attribute__((noinline)) void rs_start(int32_t *wl, int32_t *wr, uint32_t n, int idle)
{
    uint32_t i;
    rs_w[0] = wl, rs_w[1] = wr;
    for (i = 0; !idle && i < n; i++)
        wl[i] = wr[i] = 0;
}
static HOT2 __attribute__((noinline)) void rs_cho0(uint32_t n)
{
    uint32_t i;
    for (i = 0; i < n; i++)
        rs_tl[i] = rs_w[0][i], rs_tr[i] = rs_w[1][i];
}
static HOT2 __attribute__((noinline)) void rs_cho1(uint32_t n)
{
    uint32_t i;
    for (i = 0; i < n; i++)
        rs_w[0][i] += rs_tl[i], rs_w[1][i] += rs_tr[i];
}
/* the lines whose return holds another type (their send heard in rt_line, not by the bus) */
static HOT2 __attribute__((noinline)) uint32_t rs_gen(void)
{
    return (uint32_t)(fxs_rty[0] != FXT_NONE) | (uint32_t)(fxs_rty[1] != FXT_NONE) << 1 | (uint32_t)(fxs_rty[2] != FXT_NONE) << 2;
}
/* line j's output: the wet's (a bus), the mix's (a return holding another type: rt_line) */
#define RS_OUT(j, k) ((rs_gen() >> (j) & 1u) ? ((k) ? mix_r : mix_l) : rs_w[k])
/* before line j's stage: its output so far (a source of a send), then its return when it holds another type (rt_line) */
static HOT2 __attribute__((noinline)) void rs_pre(uint32_t j, uint32_t n)
{
    uint32_t i;
#if FELUCCA_RET_FB
    {   /* the feedback sends to line j: the copies of the block before, into its send, ramped */
        int32_t *const snd[3] = {send_c, send_d, send_r};
        uint32_t k;
        for (k = RS_NF; k < RS_N; k++) {
            int32_t g0 = rs_cur[k], d = rs_to[k] - g0, *o = snd[j % 3u];
            const int32_t *c = rs_fbv[rs_sl[k] % 3u];
            if (!(rs_on >> k & 1u) || rs_dl[k] != j)
                continue;
            for (i = 0; i < n; i++)
                o[i] += mulq15(c[i], g0 + ((d * (int32_t)(i + 1u)) >> CTL_LOG2));
        }
    }
#endif
    if (rs_srcm >> j & 1u) {
        const int32_t *l = RS_OUT(j, 0), *r = RS_OUT(j, 1);
        for (i = 0; i < n; i++)
            rs_pre_v[i] = (l[i] >> 1) + (r[i] >> 1);
    }
    rt_line(j, n);
}
/* after it: what line j added (its output, mono) into the lines it sends to (to its right: not run yet), each send ramped */
static HOT2 __attribute__((noinline)) void rs_post(uint32_t j, uint32_t n)
{
    int32_t *const snd[3] = {send_c, send_d, send_r};
    const int32_t *l, *r;
    uint32_t k, i;
    if (!(rs_srcm >> j & 1u))
        return;
    l = RS_OUT(j, 0), r = RS_OUT(j, 1);
#if FELUCCA_RET_FB
    if (rs_fbm >> j & 1u) {                             /* (a feedback send leaves it: the block's copy) */
        int32_t *c = rs_fbv[j % 3u], x0 = rs_dcx[j % 3u], y = rs_dcy[j % 3u], nz = 0, pk = 0, e, g0 = rs_fbg[j % 3u], dg;
        for (i = 0; i < n; i++) {
            int32_t x = clamp((l[i] >> 1) + (r[i] >> 1) - rs_pre_v[i], -65535, 65535);
            y += (x - x0) * 256 - (y >> 10);            /* (DC blocked: a one-pole high-pass, ~7 Hz, Q8 state) */
            x0 = x;
            c[i] = clamp(y >> 8, -65535, 65535);
            pk = (c[i] < 0 ? -c[i] : c[i]) > pk ? (c[i] < 0 ? -c[i] : c[i]) : pk;
        }
        e = rs_fbe[j % 3u] - (rs_fbe[j % 3u] >> 9);     /* (the level: the block's peak, held, released ~0.4 s) */
        e = pk > e ? pk : e;
        rs_fbe[j % 3u] = e;
        rs_fbg[j % 3u] = e > RS_FBT ? (RS_FBT << 15) / e : 32768;   /* (over RS_FBT: down to it; a divide a block) */
        dg = rs_fbg[j % 3u] - g0;
        for (i = 0; i < n; i++) {
            c[i] = rs_soft((c[i] * ((g0 + ((dg * (int32_t)(i + 1u)) >> CTL_LOG2)) >> 1)) >> 14);
            nz |= c[i];
        }
        rs_dcx[j % 3u] = x0, rs_dcy[j % 3u] = y;
        rs_fbnz = nz ? rs_fbnz | 1u << j : rs_fbnz & ~(1u << j);
    }
#endif
    for (k = 0; k < RS_NF; k++) {
        int32_t g0 = rs_cur[k], d = rs_to[k] - g0;
        int32_t *o = snd[rs_dl[k] % 3u];
        if (!(rs_on >> k & 1u) || rs_sl[k] != j)
            continue;
        for (i = 0; i < n; i++) {
            int32_t x = clamp((l[i] >> 1) + (r[i] >> 1) - rs_pre_v[i], -65535, 65535);   /* (mulq15 fits) */
            o[i] += mulq15(x, g0 + ((d * (int32_t)(i + 1u)) >> CTL_LOG2));
        }
    }
}
/* the block's end: every ramp at its target */
static __attribute__((noinline)) void rs_done(void)   /* (XIP: a call a block, FAR) */
{
    uint32_t k;
    for (k = 0; k < RS_N; k++)
        rs_cur[k] = rs_to[k];
}

/* the read points' ramp over the block (dca, dcb): the whole block's change, i/CTL of it each sample (as the CHRS insert,
 * fxi_kern.c; the builder's CHO_EXACT, always on since 2026-10-29). The old step a sample cut short once a block left the
 * read point up to ~0.12 sample behind by the block's end, back at the next: a 1378 Hz jitter, grit around every partial,
 * 12-15 dB over the exact ramp at 220 Hz-1 kHz (measured on the host 2026-10-26) */
#define CHO_RAMP(d, i) (((d) * (int32_t)(i)) >> CTL_LOG2)
#define CHO_SLOPE(a0, a1) ((a1) - (a0))
/* the chorus' block into wl / wr (its read points ab: ca0 dca cb0 dcb), its CHO RET (cg); -> the block's largest |right|
 * (the mixer's return meter). The delay's into wl / wr added (its divide in dly_block, flash); -> its largest |sample|.
 * From main RAM (HOT2: RAMTEXT is full; fx_buses calls each once a block) */
/* n samples of a chorus line, its state the caller's (the send's, each CHO insert's, fxi_send.c: one copy of the code for
 * both, 2026-10-29): its line b and write count *w, the read points ab -> yl / yr */
static HOT2 __attribute__((noinline)) void cho_blk(int16_t *b, uint32_t *w, const int32_t *in, int32_t *yl, int32_t *yr,
                                                   uint32_t n, const int32_t *ab, int32_t *wc)
{
    uint32_t i;
    for (i = 0; i < n; i++)
        yl[i] = cho_core(b, w, in[i], ab[0] + CHO_RAMP(ab[1], i), ab[2] + CHO_RAMP(ab[3], i), &yr[i], wc);
}
static HOT2 __attribute__((noinline)) int32_t cho_run(const int32_t *in, int32_t *wl, int32_t *wr, uint32_t n,
                                                      const int32_t *ab, int32_t *wc, uint32_t cg)
{
    uint32_t i;
    int32_t pk = 0;
    cho_blk(cho_buf, &fx.cho_w, in, wl, wr, n, ab, wc);   /* (as cho_step) */
    if (cg)                                             /* (CHO RET below unity: the chorus' wet alone so far) */
        (void)cho_gain(wl, wr, n);
    for (i = 0; i < n; i++) {
        int32_t a = wr[i] < 0 ? -wr[i] : wr[i];
        pk = a > pk ? a : pk;
    }
    return pk;
}
/* n samples of a delay line, its state the caller's (the send's, each DLY insert's, fxi_send.c: one copy of the code for
 * both, 2026-10-29): in -> y; fill: the samples written since it started (DLY_LEN: all, the send's), a read before
 * the time's first sample is 0 */
static HOT2 __attribute__((noinline)) void dly_blk(int16_t *buf, uint32_t m, uint32_t *wp, int32_t *ec, int32_t *st,
                                                   uint32_t fill, const int32_t *in, int32_t *y, uint32_t n, uint32_t dl,
                                                   const dlyf_t *f, int32_t fb, int32_t dmix, int32_t *wd)
{                                                       /* (m: the line's length - 1, a power of two) */
    uint32_t i;
    for (i = 0; i < n; i++)
        y[i] = dly_core(buf, m, wp, ec, st, fill + i >= dl, in[i], dl, f, fb, dmix, wd);
}
#if FXZ_DLY_N > 1u
static volatile uint8_t fxsz_dly_cut;                   /* the send's TIME halved to fit a short DLY MEM (op_fxmem.c says it) */
#endif
static HOT2 __attribute__((noinline)) int32_t dly_run(const int32_t *in, int32_t *wl, int32_t *wr, uint32_t n, int32_t *wd)
{
    uint32_t i, dl;
    int32_t fb, dmix, x, pk = 0, y[CTL];
    dlyf_t f;
    dl = FAR(dly_block)(&fb, &f, &dmix);                /* (its divide: only for a running delay) */
#if FXZ_DLY_N > 1u
    if (dl >= DLY_CUR) {                                /* (a short DLY MEM: half the time again, still on the beat) */
        while (dl >= DLY_CUR)
            dl >>= 1;
        fxsz_dly_cut = 1;
    }
#endif
    dly_blk(dly_buf, DLY_CUR - 1u, &fx.dly_w, &fx.dly_ec, fx.dly_f, DLY_LEN, in, y, n, dl, &f, fb, dmix, wd);   /* (as dly_step) */
    for (i = 0; i < n; i++) {
        x = y[i];
        wl[i] += x;
        wr[i] += x;
        pk = (x < 0 ? -x : x) > pk ? (x < 0 ? -x : x) : pk;
    }
    return pk;
}

/* process the three buses for one block; sends in, wet out (stereo). The LFOs (chorus, reverb line)
 * are computed per block and ramped: no sine per sample. Each bus runs in its own loop; an idle one
 * (see above) is skipped. Returns 0 when every bus was idle: wet_l / wet_r were not written (they would
 * be all 0; FELUCCA_SKIP), else 1 */
/* (below, after the returns' states: XIP, FAR) */
static void rp_line_in(uint32_t j, int32_t *wl, int32_t *wr, uint32_t n, uint32_t how);
static int32_t rp_line_out(uint32_t j, int32_t *wl, int32_t *wr, uint32_t n);
static HOT int fx_buses(const int32_t *cho_in, const int32_t *dly_in, const int32_t *rev_in, int32_t *wet_l,
                     int32_t *wet_r, uint32_t n)
{
    uint32_t i;
    int32_t g, lpk;                                     /* the ROOM's loop gain (RT60 0.5 s .. a near-freeze), damping */
    int32_t cdepth = song.g[G_CDEPTH] * 6;
    int32_t ca0, ca1, cb0, cb1, ma, mb, dca, dcb, wc = 0, wd = 0, wv = 0;
    int run_c, run_d, run_r;
    uint32_t plan, s, gen, rs = rs_on;               /* (rs: a chain of the returns, rs_block) */
    uint32_t rpl = rp_lvm;                           /* (the bus lines whose return has an insert: rp_post_bus) */
    int32_t rpk = 0;                                    /* the reverb's */
    int32_t cpk = 0, dpk = 0;                           /* the chorus', the delay's largest |sample| of the block (the mixer's returns) */
#if REV_LATE
    int had = rvj.pend;                                 /* a kept block to hear now */
#else
    const int had = 0;
#endif
#if CG_REV && !REV_LATE
    uint32_t rg;
#endif
    {   /* the chorus' two read points (Q8 samples back) and line 0's extra length, at both ends of the block */
        int32_t s0 = osc_sine(fx.cho_ph), s1, m0 = osc_sine(fx.rev_ph), m1;
        fx.cho_ph += LFO_INC[song.g[G_CRATE] & 127];
        fx.rev_ph += LFO_INC[30];
        s1 = osc_sine(fx.cho_ph);
        m1 = osc_sine(fx.rev_ph);
        ca0 = (400 << 8) + ((s0 + 32768) * cdepth >> 8), ca1 = (400 << 8) + ((s1 + 32768) * cdepth >> 8);
        cb0 = (400 << 8) + ((32767 - s0) * cdepth >> 8), cb1 = (400 << 8) + ((32767 - s1) * cdepth >> 8);
        ma = (REV_MOD << 8) + ((m0 * REV_MOD) >> 7), mb = (REV_MOD << 8) + ((m1 * REV_MOD) >> 7);
        dca = CHO_SLOPE(ca0, ca1), dcb = CHO_SLOPE(cb0, cb1);
    }
#if FELUCCA_REV_ROOM
    room_gains(&g, &lpk);
#elif REV_ROOM_CODE
    room_gains(&g, &lpk);                               /* (the REV inserts' gains, rm, once a block as with the ROOM's:
                                                         * fxi_send.c) */
    g = lpk = 0;                                        /* (only the ROOM's) */
#else
    g = lpk = 0;                                        /* (only the ROOM's) */
#endif
#if REV_LATE
    if (had && !rvj.done)                               /* (CPU1 down before it ran the kept block: here) */
        rev_job();
    if (had)                                            /* (the kept block's tank, before this block's decisions: */
        fx.rev_q = fx_q(fx.rev_q, rvj.wv, n);           /* the order inline has) */
#endif
    /* (the input scan only once the bus' lines are clear. A chain (rs_on): a line whose return holds another type hears
     * its send in rt_line, not here; a line a send reaches may sound although its own send is quiet: rs_wake) */
    gen = rs ? rs_gen() : 0u;
    run_c = FELUCCA_FX_CHORUS && (fx.cho_q < CHO_LEN || (!(gen & 1u) && fx_any(cho_in, n)));   /* (registry.h: an FX not built) */
    run_d = FELUCCA_FX_DELAY && (fx.dly_q < DLY_LEN || DLY_FST() || (!(gen & 2u) && fx_any(dly_in, n)));
    run_r = FELUCCA_FX_REVERB && (fx.rev_q < REV_Q || REV_LP_BUSY() ||
                                  REV_HALF_BUSY() || (!(gen & 4u) && fx_any(rev_in, n)));   /* (the half-rate tanks: their filters too) */
    plan = (uint32_t)run_c | (uint32_t)run_d << 1 | (uint32_t)run_r << 2;
    if (rs)                                          /* (a chain: a PRE's tail keeps its bus running, its send is PRE'd in the loop) */
        plan |= (uint32_t)rp_m & 7u & ~gen & FXB_BUILT;
    if (rs)
        plan |= FAR(rs_wake)(plan | (uint32_t)had << 2 | gen) & ~gen & FXB_BUILT;
#if FXM_NEED
    FXM_HEAR(rs ? 7u : plan);                           /* (fx_arena.c FELUCCA_FXM_IDLE_FREE: what each bus would run) */
#endif
    plan = fx_ret_block(plan);                          /* (the returns, the guard) */
    run_c = (plan & FXB_C) != 0, run_d = (plan & FXB_D) != 0, run_r = (plan & FXB_R) != 0;
#define FX_ALL_IDLE (FELUCCA_SKIP && !FELUCCA_SPRING && !(run_c | run_d | run_r | had | (int)rpl))   /* (SPRING: its own state) */
    if (rs)
        rs_start(wet_l, wet_r, n, FX_ALL_IDLE);         /* (a chain: every bus adds into the wet) */
#pragma clang loop unroll(disable)
    for (s = 0; s < 3u; s++) {                          /* the lines: CHO DLY REV, a chain's in the returns' order */
        uint32_t j = rs ? rs_ord[s] : s, rpw = rpl >> j & 1u;
        if (rs)
            rs_pre(j, n);                               /* (a chain: the source's mark, a return holding another type) */
        if (rpw)                                        /* (its return has an insert: the line's output alone in the wet; a
                                                         * chain: its PRE on the send it has now) */
            FAR(rp_line_in)(j, wet_l, wet_r, n, (uint32_t)(!rs && s == 0u) | (uint32_t)(rs && !(gen >> j & 1u)) << 1);
        if (j == 0u) {
            if (run_c) {
                const int32_t ab[4] = {ca0, dca, cb0, dcb};
                int32_t pk;
                if (rs)
                    rs_cho0(n);                         /* (a chain: the wet so far kept, the chorus' alone below) */
                pk = cho_run(cho_in, wet_l, wet_r, n, ab, &wc, plan & FXB_CG);
                UA_RET_ADD(0u, wet_l, wet_r, n);        /* (the chorus alone in the wet here, a chain's too: USB RET, ua_tap.h) */
                if (!rpw)
                    SC_RET(0u, wet_l, wet_r, n, 0);     /* (the SCOPE on RET's CHO; with an insert: rp_line_out) */
                cpk = pk;
                (void)pk;
                if (rs)
                    rs_cho1(n);
            } else {                                    /* idle: every cell holds 0, the output is 0 */
                if (!FX_ALL_IDLE && !rs)                /* (all idle: the wet is not added, below; a chain's: cleared) */
                    for (i = 0; i < n; i++)
                        wet_l[i] = wet_r[i] = 0;
                fx.cho_w += n;
            }
        } else if (j == 1u) {
            if (run_d) {
                int32_t pk;
                UA_RET_SUB(1u, wet_l, wet_r, n);        /* (what the delay adds: USB RET) */
                if (!rpw)
                    SC_RET(1u, wet_l, wet_r, n, -1);
                pk = dly_run(dly_in, wet_l, wet_r, n, &wd);
                UA_RET_ADD(1u, wet_l, wet_r, n);
                if (!rpw)
                    SC_RET(1u, wet_l, wet_r, n, 1);
                dpk = pk;
                (void)pk;
            } else {
                fx.dly_w += n;
            }
        } else {
            if (!FX_ALL_IDLE) {
                for (i = 0; i < n; i++)
                    ret_cd[i] = wet_r[i];               /* (the wet before the reverb: to tell its own, fx_rev_pk) */
                UA_RET_SUB(2u, wet_l, wet_r, n);        /* (what the reverb adds, a kept block's too: USB RET) */
                if (!rpw)
                    SC_RET(2u, wet_l, wet_r, n, -1);
            }
#if REV_LATE
            if (rev_late) {                             /* kept for the next block (rev_job); the last one heard */
                for (i = 0; i < n; i++)
                    rvj.in[i] = rev_in[i];
                if (had)
                    for (i = 0; i < n; i++) {
                        wet_l[i] += rvj.l[i];
                        wet_r[i] += rvj.r[i];
                    }
                rvj.ma = ma, rvj.mb = mb, rvj.g = g, rvj.lpk = lpk, rvj.plan = plan;
                rvj.pend = 1, rvj.done = 0;
                wv = 0;                                 /* (fx.rev_q: when its tank has run) */
            } else {                                    /* inline (the same code as the kept block's). CPU1 just */
                rvj.pend = 0;                           /* gone down with a block kept: its tank ran (above), its */
                rev_block(rev_in, wet_l, wet_r, ma, mb, g, lpk, plan, &wv);   /* wet is skipped: the tail jumps a block */
            }
#elif CG_REV
            {   /* the bus on, REV RET at unity: the tank into the wet, as before; else (the guard fading or off, REV RET
                 * below unity) rev_pre / rev_post around it */
                int32_t tl[CTL], tr[CTL];
                int slow = (int)(plan & FXB_RS);
                rg = plan >> FXB_RG;
                if (slow)
                    rev_pre(rg, tl, tr, wet_l, wet_r, n);
                if (rg == RG_ON || rg == RG_FADE)
                    rev_bus(rev_in, wet_l, wet_r, n, ma, mb, g, lpk, run_r, &wv);   /* (the tank TYPE picks) */
                if (slow)
                    rev_post(rg, tl, tr, wet_l, wet_r, n, &wv);
            }
#else
            rev_bus(rev_in, wet_l, wet_r, n, ma, mb, g, lpk, run_r, &wv);   /* (the tank TYPE picks) */
#endif
            if (!FX_ALL_IDLE) {
                rpk = fx_rev_pk(wet_r, n);
                UA_RET_ADD(2u, wet_l, wet_r, n);
                if (!rpw)
                    SC_RET(2u, wet_l, wet_r, n, 1);
            }
        }
        if (rpw) {                                      /* POST, the level and the mute on the line's output, the rest back */
            int32_t pk = FAR(rp_line_out)(j, wet_l, wet_r, n);
            cpk = j == 0u ? pk : cpk, dpk = j == 1u ? pk : dpk, rpk = j == 2u ? pk : rpk;
        }
        if (rs)
            rs_post(j, n);                              /* (its output into the lines to its right, before they run) */
    }
    if (rs)
        FAR(rs_done)();
    if (!FX_ALL_IDLE)                                   /* (all idle: wet_r not written, every return 0) */
        fx_ret_tap(cpk, dpk, rpk);
    fx.cho_q = fx_q(fx.cho_q, wc, n);
    fx.dly_q = fx_q(fx.dly_q, wd, n);
#if REV_LATE
    if (!rev_late)                                      /* (kept: counted when its tank runs, above) */
#endif
        fx.rev_q = fx_q(fx.rev_q, wv, n);
    return !FX_ALL_IDLE;
#undef FX_ALL_IDLE
}

/* one block of the whole mix (shared with tests/hostsim.c): events -> each part
 * -> dist -> SLICER -> level / pan / sends -> drums (-> SLICER) -> buses -> master; out: stereo Q15 */
static void events_block(uint32_t n);                    /* seq.c */
static int32_t send_c[CTL], send_d[CTL], send_r[CTL], wet_l[CTL], wet_r[CTL], mix_l[CTL], mix_r[CTL], part_buf[CTL];
#if FELUCCA_BENCH
static void bench_sig(uint32_t k, const int32_t *b, uint32_t n);   /* bench.c */
#define BENCH_SIG(k, b, n) bench_sig(k, b, n)
#else
#define BENCH_SIG(k, b, n) ((void)0)
#endif
#if FELUCCA_BENCH && FELUCCA_DUAL >= 2
/* (bench builds: CPU0's ticks in each stage of the dual block, summed since boot: the emulator reads bpt_sum) */
enum { BPT_EVENTS, BPT_PREREST, BPT_POLD, BPT_MERGE, BPT_UT, BPT_RETS, BPT_MST, BPT_OUT, BPT_N };
static uint32_t bpt_sum[BPT_N], bpt_t;
#define BPT0() (bpt_t = fm1_ticks())
#define BPT(k)                                                                                                         \
    do {                                                                                                               \
        uint32_t bpt_n = fm1_ticks();                                                                                  \
        bpt_sum[k] += bpt_n - bpt_t;                                                                                   \
        bpt_t = bpt_n;                                                                                                 \
    } while (0)
#else
#define BPT0() ((void)0)
#define BPT(k) ((void)0)
#endif
#if DUAL_RENDER
/* dual core (dual.c): each core mixes its parts into its own accumulators; MX(x) names them */
typedef struct { int32_t send_c[CTL], send_d[CTL], send_r[CTL], mix_l[CTL], mix_r[CTL], part_buf[CTL]; } mixacc_t;
#define MX(x) (A->x)
#define MIXACC_PARAM , mixacc_t *A
#else
#define MX(x) x
#define MIXACC_PARAM
#endif

/* ---- mute / solo: a track that goes silent fades out over ~6 ms (and back in) */
#define MUTE_STEP 4096                                  /* Q15 per block: 8 blocks */
static HOT int32_t gain_next(track_t *t)                    /* the track's mute gain at the end of this block */
{
    int32_t to = trk_silent(t) ? 32767 : 0, a = t->att;
    t->att = a < to ? (to - a > MUTE_STEP ? a + MUTE_STEP : to) : (a - to > MUTE_STEP ? a - MUTE_STEP : to);
    return 32767 - t->att;
}

/* ---- DUCK: every kick (the drum track's KICK / KICK 2) dips the synth parts, which come back over an
 * eighth note: depth G_DUCK, the curve (1 - t / T)^2. drum_on sets drums.kick. */
static struct {
    uint32_t t;                                         /* units since the kick */
    int32_t g0, g1;                                     /* the parts' gain at the block start, end (Q15) */
} duck = {0xFFFFFFFFu, 32767, 32767};

static HOT void duck_block(uint32_t adv)
{
    int32_t depth = song.g[G_DUCK] * 258, x;
    uint32_t len = BEAT_U / 2u;
    duck.g0 = duck.g1;
    if (drums.kick) {
        drums.kick = 0;
        duck.t = 0;
    }
    if (!depth || duck.t >= len) {
        duck.g1 = 32767;
        return;
    }
    x = 32767 - (int32_t)((duck.t << 10) / (len >> 5));      /* 1 - t / T, Q15 (t < len < 2^21) */
    if (x < 0)
        x = 0;
    duck.g1 = 32767 - mulq15(depth, mulq15(x, x));
    duck.t = duck.t + adv < duck.t ? 0xFFFFFFFFu : duck.t + adv;
}

/* Glides (always built since 2026-10-19; after X0X 0.10.1-beta by Charles Vestal, charlesvestal/fm1-x0x 49b1fc8, GPL-3.0: "part
 * volume, pan and sends, the master volume and every drum voice's pan glide over about 10 ms instead of jumping (no
 * zippering)"). X0X glides each gain per sample in float; here, in fixed point, a gain moves once a block by a one-pole
 * step toward its target (GLIDE_K: a time constant of ~10 ms at CTL frames a block); level and pan are ramped
 * linearly across the block (the sends, into the buses, step once a block), so a knob's steps (a LEVEL or PAN detent, a send, MASTER) blend into one move instead of a step every
 * block. Settled, the gain is its target exactly and the sound is as before, sample for sample. A part that stops
 * sounding settles its gains at once (as X0X's silent kit). */
/* (GLIDE_K, glide_next: dsp.c) */

#if TFLT_ON
/* ---- the track FILTER (SLOOP 2.4, isod89/sloop-fm1 v2.4 8d3823f fx.c djf_block / tflt_run, GPL-3.0-only; P_TFLT,
 * FX > FILTER, FX + KNOB 4): the master DJ filter's (djf_process) on each track, v < 0 a low-pass closing, > 0 a
 * high-pass opening, 0 off: the cutoff glides to the knob (no zipper), back at 0 it opens fully, then the filter is
 * bypassed (one compare a block). A part: its mono signal after the SLICER, before LEVEL / PAN / the sends (as 2.4).
 * The drum track: unlike 2.4 (its one reverb send), the bus as the lanes sum into it, L, R and all three sends
 * (drum_sends.c: each lane its own REV / DLY / CHO), so a closed filter darkens the drums' echoes too. The FX bypass
 * (P_FXOFF) opens it (it glides open, then off). */
typedef struct {
    int32_t cut;                                        /* now, 0..127 << 8 (CUTOFF_HZ index) */
    int8_t mode;                                        /* -1 LP, 1 HP, 0 off */
    uint8_t seed;                                       /* bit per state: the LP starts from its next input (tflt_run) */
    int32_t z[5][2];                                    /* the SVF states: a part's [0]; the drums' L R REV DLY CHO */
    uint8_t e[5][2];                                    /* their roundings left over, the top 8 of 13 bits (tflt_run) */
} tflt_t;
static tflt_t tflt[NTRK + 2];                           /* (the tracks', then the master's: its DJ filter, fx-rework; the USB
                                                         * input's, stage 3) */

/* the SVF states to zero: a loop, not memset (memset is XIP code and this runs from RAM: build.py refuses the call) */
static HOT void tflt_clear(tflt_t *f)
{
    uint32_t i;
    for (i = 0; i < 5; i++)
        f->z[i][0] = f->z[i][1] = 0, f->e[i][0] = f->e[i][1] = 0;
}

/* FILTER RESO (SLOOP 2.8 fx.c tflt_reso, GPL-3.0-only; builder item TFLT_RESO): the SVF resonance of the tracks', the drum
 * track's and the drum lanes' FILTER, 40 (clean, as it always was) + 7 a step up to 110 (Q ~2.5: no self-oscillation). The
 * master's DJ filter and the stereo slots' FILTER (the returns', the USB input's: sto_ins) keep 40 */
#define TFLT_RESO0 40
#if FELUCCA_TFLT_RESO
AINL int32_t tflt_reso(void) { return TFLT_RESO0 + clamp(song.g[G_TFRES], 0, 10) * 7; }
#else
#define tflt_reso() TFLT_RESO0
#endif
/* the knob v -> this block's coefficients in *c at resonance reso (tsvf_coef's); 0 = bypassed (nothing to do) */
static HOT int tflt_block(tflt_t *f, int32_t v, tsvf_t *c, int32_t reso)
{
    int32_t to;
    if (v < 0 && f->mode >= 0) {                        /* (switching side: from open) */
        f->mode = -1;
        f->cut = 127 << 8;
        tflt_clear(f);
        f->seed = 31;                                   /* (SLOOP 2.6: from rest the LP's output began at 0 under a
                                                         * sounding note, a click; it starts where the signal is) */
    } else if (v > 0 && f->mode <= 0) {
        f->mode = 1;
        f->cut = 0;
        tflt_clear(f);
        f->seed = 0;                                    /* (the HP from 0: its output is in - LP, 0 from rest) */
    }
    if (!f->mode)
        return 0;
    to = f->mode < 0 ? (v < 0 ? (127 << 8) + v * 90 * 4 : 127 << 8) : (v > 0 ? v * 90 * 4 : 0);
    f->cut += clamp(to - f->cut, -384, 384);            /* ~1.5 index a block */
    if (!v && f->cut == to) {
        f->mode = 0;                                    /* fully open again: off */
        return 0;
    }
    tsvf_coef(c, f->cut, reso);
    return 1;
}
/* one step of dsp.c tsvf_tick (the low-pass out) with its two roundings carried (first-order error feedback): the bits the
 * >> 13 drops are added back into the next sample's sum (*r: v1's, v2's, 0 .. 8191 each; between blocks their top 8 bits).
 * Truncated alone, with the small coefficients of a low cutoff (a3 of 0 at the bottom) the states stopped short of rest:
 * the low-pass's held a value, the high-pass (x - LP) gave it out as a DC on silence (G_FILT 1: 726, -33 dBFS, after the
 * music stopped; the vumeter test found it 2026-10-31). Carried, silence comes to 0 (+-1) and a closed low-pass's stop
 * band follows its slope instead of a rounding floor (~-35 dB at FILT -64); the coefficients and the response are the
 * same (tests/djfilt_test.c). TFLT_FINE: at the samples' own scale, the products 64 bits, the states' range 150000 << sh
 * (the same headroom as at 2^sh below, without its rounding; a high-pass at a low cutoff: x - y left that rounding as
 * loud as a quiet part, 18-20 dB lower, measured on the host 2026-10-26) */
#if FELUCCA_TFLT_FINE
typedef int64_t tflt_acc_t;
#else
typedef int32_t tflt_acc_t;
#endif
AINL int32_t tflt_tick_e(const tsvf_t *c, int32_t in, int32_t *ic1, int32_t *ic2, int32_t *r1, int32_t *r2, int32_t lim)
{
    int32_t v3 = in - *ic2;
    tflt_acc_t s1 = (tflt_acc_t)c->a1 * *ic1 + (tflt_acc_t)c->a2 * v3 + *r1;
    tflt_acc_t s2 = (tflt_acc_t)c->a2 * *ic1 + (tflt_acc_t)c->a3 * v3 + *r2;
    int32_t v1 = (int32_t)(s1 >> 13), v2 = *ic2 + (int32_t)(s2 >> 13);
    *r1 = (int32_t)s1 & 8191;
    *r2 = (int32_t)s2 & 8191;
    *ic1 = clamp(2 * v1 - *ic1, -lim, lim);
    *ic2 = clamp(2 * v2 - *ic2, -lim, lim);
    return v2;
}
/* n samples of b through state ch, at 2^sh below their level (the SVF's range: +-140000; TFLT_FINE: at their level, the
 * range 140000 << sh) */
static HOT void tflt_run(tflt_t *f, const tsvf_t *c, int32_t *b, uint32_t n, uint32_t ch, uint32_t sh)
{
    uint32_t i;
    int32_t *z = f->z[ch], lp = f->mode < 0, z0, z1, r1 = f->e[ch][0] << 5, r2 = f->e[ch][1] << 5;
#if FELUCCA_TFLT_FINE
    int32_t in_max = 140000 << sh, st_max = 150000 << sh;   /* (an owner always runs at its own sh: its states at that scale) */
#define TFLT_IN(v) clamp(v, -in_max, in_max)
#else
    const int32_t st_max = 150000;
#define TFLT_IN(v) clamp((v) >> sh, -140000, 140000)
#endif
    if ((f->seed >> ch) & 1u) {                         /* (SLOOP 2.6 d30d655 fx.c djf_run, GPL-3.0-only) the LP's first */
        f->seed &= (uint8_t)~(1u << ch);                /* block: at rest on its input, the output is the input (DC: */
        if (lp && n) {                                  /* exact), not 0 */
            z[0] = 0;
            z[1] = TFLT_IN(b[0]);
            r1 = r2 = 0;
        }
    }
    z0 = z[0], z1 = z[1];
    for (i = 0; i < n; i++) {
        int32_t x = TFLT_IN(b[i]), y = tflt_tick_e(c, x, &z0, &z1, &r1, &r2, st_max);
#if FELUCCA_TFLT_FINE
        b[i] = lp ? y : x - y;
#else
        b[i] = (lp ? y : x - y) << sh;
#endif
    }
    z[0] = z0, z[1] = z1;
    f->e[ch][0] = (uint8_t)(r1 >> 5), f->e[ch][1] = (uint8_t)(r2 >> 5);
#undef TFLT_IN
}
/* a part's (b: before its level, up to +-884000: 3 bits down) at amount v (0: it opens, then off) */
static HOT2 __attribute__((noinline)) void tflt_part(const track_t *t, int32_t v, int32_t *b, uint32_t n)
{
    tflt_t *f = &tflt[(uint32_t)(t - trk) % NTRK];
    tsvf_t c;
    if (tflt_block(f, v, &c, tflt_reso()))
        tflt_run(f, &c, b, n, 0, 3);
}
#endif

#if FELUCCA_MASTER_COMP
/* ---- the COMP insert (fx_slots.c, an FX slot type; the master COMP's mc_run, master_comp.c): a track's amount 0..127
 * is its threshold, -1 .. -30 dB under full scale, with make-up of half the static reduction at full scale; RATIO ATK
 * REL are the track's own (D6: fx_slots.c ins_cset, FX > CMP, the master COMP's lists; the drum sounds' the drum
 * track's). Pre-fader, in the track's insert slots (ins_part, dbus_run). At 0 it lets go (the reduction falls back),
 * then costs one compare a block */
static mc_t tcomp[NPART] = {{0, 0, 8192, 0}, {0, 0, 8192, 0}, {0, 0, 8192, 0}};   /* (the parts'; the drum bus's:
                                                        * dbus_comp below) */
/* the settings of a COMP insert at amount amt (1..127), track k's RATIO ATK REL */
AINL void tcomp_settings(mc_set_t *s, int32_t amt, uint32_t k)
{
    const int16_t *cs = INS_CSET(k % NTRK);
    int32_t thr = amt > 0 ? -1 - (amt - 1) * 29 / 126 : 0;
    mc_settings(s, thr, cs[0], cs[1], cs[2], cs[3] > 0 ? cs[3] - 1 : (-thr * MC_SLOPE[cs[0] & 7]) >> 15);   /* (GAIN 0: AUTO) */
}
AINL int tcomp_rest(const mc_t *c) { return !c->gr16 && c->g13 == 8192; }
/* DYN's limiter on a track (fx-rework, 2026-10-14: the compressor and the limiter one effect): track k's CEIL (its own,
 * fx_slots.c INS_CSET(k)[4]; OFF by default) after its compressor and gain, the master's lookahead brickwall at half
 * its lookahead (master_comp.c tlim_block) on the track's block (a part: mono; the drum bus: L / R). Off at amount 0 with
 * the rest of DYN. 0.73 ms of delay while it is on */
static tlim_t tlim[NTRK];
static int32_t tlim_dr[TLIM_N];                         /* (the drum bus's right line) */
#define TLIM_DR(k) (IS_DRUMK((k) % NTRK) ? tlim_dr : (int32_t *)0)
static HOT2 __attribute__((noinline)) void tcomp_run(mc_t *c, int32_t amt, int32_t *l, int32_t *r, uint32_t n, uint32_t k)
{
    mc_set_t s;
    tlim_set(&tlim[k % NTRK], TLIM_DR(k), amt ? INS_CSET(k % NTRK)[4] : 0);
    if (!amt && tcomp_rest(c))
        return;                                         /* (off and at rest) */
    tcomp_settings(&s, amt, k);
    mc_run(c, &s, l, r, l, r != l ? r : 0, n);          /* (mono: the key one side, the gain once) */
    if (tlim[k % NTRK].on)
        tlim_block(&tlim[k % NTRK], 0, l, 0, n);         /* (a part: mono) */
}

/* a part not heard this block (silent, or MUTE / SOLO): its insert is not on the mix, yet its state must not freeze
 * (the next note would start under the last one's reduction). In a slot it lets go on the cleared buffer (silence: the
 * key 0) until the reduction is gone; at 0 or in no slot, or once let go, it rests (nothing is heard: no step) */
static HOT2 __attribute__((noinline)) void tcomp_quiet(track_t *t, int32_t *b, uint32_t n)
{
    uint32_t k = (uint32_t)(t - trk) % NPART;
    mc_t *c = &tcomp[k];
    int32_t amt = fx_on(t) && INS_ON(k, FXT_COMP) ? t->p[P_TCOMP] : 0;
    if (amt && (c->gr16 | c->slow16)) {
        tcomp_run(c, amt, b, b, n, k);
        if (c->gr16 | c->slow16)
            return;
    }
    c->gr16 = c->slow16 = 0;
    c->g13 = 8192;
    tlim[k].on = 0;                                     /* (its lookahead starts empty with the next note) */
}
/* the Optimist UI's mixer rows (ui/optimist/op_mixdraw.c): part k's COMP insert's gain reduction now, dB x 4 (as
 * master_comp.c mc_take_gr scales it); read only, one word, no lock (a block's value either side is as good) */
static uint32_t tcomp_gr_q4(uint32_t k)
{
    int32_t c = (tcomp[k % NPART].gr16 * 3083) >> 23;
    return (uint32_t)(c < 0 ? 0 : c > 127 ? 127 : c);
}
#endif

/* The Optimist UI's SCOPE (ui/optimist/op_scope.c): the visualiser's ring below, one source at a time. scope_src, set
 * by the main loop only: 0 the master (the mix, as the visualiser takes it), 1..3 part 1..3's block after its inserts
 * (DIST, SLICER, FILTER, COMP; before its level and pan: mix_part), 4 the drum track (the mix after the drums less the
 * mix before them: mix_block), SCOPE_RET0 + j return line j's output (SC_RET). The ISR reads the byte once a part and a block;
 * one ring, never five */
static volatile uint8_t scope_src;
static __attribute__((noinline)) void vis_tap_block(const int32_t *l, const int32_t *r, uint32_t n);
#define SCOPE_DR 4u
/* The visualiser's ring (below, vis_tap_block). With the arena's buffers (FXM_NEED: core/arena_bufs.c ARB_VIS) a block
 * of it lent only while something draws a trace: SCOPE shown, or the web editor's SCOPE asked in the last 2 s (op_scope.c
 * scope_tick sets vis_ui); else 0, and the taps keep only each block's left peak (vis_bpk), which the mixer's MASTER
 * meter reads instead (op_mixdraw.c mx_master_pk: the same peak over the last 736 frames, 23 blocks). The ISR reads the
 * pointer once a tap; it is set and cleared with the interrupts off and given back two blocks later */
#define VIS_RING 1024u                                  /* a multiple of CTL */
#if FXM_NEED
#define VIS_LEND 1
static int32_t (*volatile vis_pcm)[VIS_RING];
static volatile uint8_t vis_ui;                         /* the UI draws a trace (scope_tick): the ring wanted */
static int32_t vis_bpk[VIS_RING / CTL];                 /* while not lent: block b's largest |left| (b = vis_wr / CTL) */
#else
#define VIS_LEND 0
static int32_t vis_pcm[2][VIS_RING] __attribute__((section(".pool")));   /* (the pool: main RAM keeps the undo history) */
#endif

/* ---- DUST (an insert type since 2026-10-14, fx-rework: was the master's own): an old sampler and a record. Its amount
 * 0..127 turns up together: drive into a soft clip, a lower sample rate (held samples, 44.1 -> 11 kHz), fewer bits
 * (15 -> 8), a one-pole low-pass (open -> ~3 kHz), a little hiss and crackle. The hiss and the crackle are the record
 * turning: they fade in with PLAY and out (~0.1 s) at STOP, so a stopped SLOOP is silent. Stereo (r: 0, a part's mono
 * block: the left side's alone), ~25 ops a sample. The master's (mst_dust) is the master DUST of before, sample for
 * sample */
typedef struct {
    int32_t hl, hr, hn;                                 /* held samples, samples left to hold */
    int32_t ll, lr;                                     /* low-pass states */
    int32_t rnd, click;                                 /* noise state, a crackle decaying */
    int32_t bed;                                        /* hiss / crackle level, Q15: 0 stopped, 32767 playing */
} dust_t;
static dust_t mst_dust = {0, 0, 0, 0, 0, 0x2545F491, 0, 0};
#if FELUCCA_FX_DUST
static dust_t tdust[NTRK] = {{0, 0, 0, 0, 0, 0x2545F491, 0, 0}, {0, 0, 0, 0, 0, 0x1F123BB5, 0, 0},
                             {0, 0, 0, 0, 0, 0x369BF4C1, 0, 0}, {0, 0, 0, 0, 0, 0x5E2D58D9, 0, 0}};
#endif
static HOT2 __attribute__((noinline)) void dust_run(dust_t *s, int32_t d, int32_t *l, int32_t *r, uint32_t n)
{
    int32_t hold, shift, a, drive, hiss, i, bed0, bed1;
    uint32_t pc;
    if (!d) {
        s->bed = 0;
        return;
    }
    hold = 1 + d * 3 / 127;
    shift = d / 18;
    a = 32767 - d * 165;                                /* one-pole coefficient, Q15 */
    drive = 4096 + d * 24;                              /* Q12: 1x .. 1.75x */
    hiss = d * 2;
    pc = (uint32_t)d * 7u;                              /* crackle: chance per sample, x 2^-22 */
    bed0 = s->bed;                                      /* ~0.1 s from 0 to full (238 a block of 32) */
    bed1 = s->bed = clamp(s->bed + (song.playing ? 238 : -238), 0, 32767);
    for (i = 0; i < (int32_t)n; i++) {
        int32_t x = l[i], y = r ? r[i] : 0;
        int32_t bed = bed0 + (((bed1 - bed0) * i) >> CTL_LOG2);
        uint32_t nz = noise32(&s->rnd);
        if (--s->hn <= 0) {                             /* sample and hold, then the bits */
            s->hn = hold;
            s->hl = softclip(((x >> 2) * drive) >> 10);
            s->hr = r ? softclip(((y >> 2) * drive) >> 10) : 0;
            if (shift) {
                s->hl = crush_tz(s->hl, shift);         /* fewer bits, toward 0: no DC from tails */
                s->hr = crush_tz(s->hr, shift);
            }
        }
        s->ll += mulq15(s->hl - s->ll, a);
        if (r)
            s->lr += mulq15(s->hr - s->lr, a);
        if ((nz >> 10) < pc)                            /* a speck of dust */
            s->click = mulq15(((int32_t)(nz & 0x3FFu) - 512) * d / 8, bed);
        x = s->ll + s->click + mulq15(((int32_t)(nz >> 16) - 32768) * hiss >> 15, bed);
        y = s->lr + s->click + mulq15(((int32_t)(nz & 0xFFFFu) - 32768) * hiss >> 15, bed);
        s->click -= s->click >> 2;
        l[i] = x;
        if (r)
            r[i] = y;
    }
}

/* a part's sample x (|x| < 2^21) times its pan gain g (Q12, 4096 at most) into the mix (mix_part, insfx.c ifx_side_mix):
 * a 64-bit product, no bit dropped (issue 107, 2026-10-28; MIX_FINE and MIX_EXACT, always since 2026-10-31), rounded to
 * the nearest (issue 132): a fading note's tail no longer ends on a floor's -1 square wave */
#define MIX_PAN(x, g) ((int32_t)(((int64_t)(x) * (g) + 2048) >> 12))
/* a part's sample b (the voices' sum) times its LEVEL lv (Q12) and its mute x duck gain g (Q15, applied under 32767):
 * the value that goes to its pan, sends and USB stem (mix_part, insfx.c ifx_side_mix). One 64-bit product of all three,
 * rounded to the nearest (|b| < 2^20, lv g < 2^29; issue 132, after SLOOP 2.8.4's "clean fades"). LEVEL dropped 2 bits
 * of b before its product (a part reached the bus in steps of 4 x its level: 4 LSB of the output at 0 dB), then the
 * mute x duck gain floored it again (always: at rest it is mulq15(32767, 32767) = 32766) */
AINL int32_t mix_lg(int32_t b, int32_t lv, int32_t g)
{
    return (int32_t)(((int64_t)clamp(b, -884000, 884000) * (lv * (g < 32767 ? g : 32768)) + (1 << 26)) >> 27);
}
#include "insfx/insfx.c"            /* the further insert types FOLD FUZZ PHSR FLNG FRMT WIDE CHRS ECHO (ins_one, dbus_ins) */
#include "insfx/fxi.c"              /* the limited types' instances (CHRS ECHO): the main loop hands them out, fxi_poll */
#include "fx_arena.c"               /* FELUCCA_FX_ARENA: the effects' lines in the arena while used (fxm_poll) */
#include "../core/arena_bufs.c"     /* ... and the other buffers only some projects use (arb_poll) */
#include "rev_diag.c"               /* why the reverb's return is silent now (rev_why: the console, the LG readout, the stats) */
/* the second-core test image can switch the inserts off (outside the DINS block: the track strips use it too) */
#if defined(FELUCCA_DUALCFG) && FELUCCA_DUALCFG && FELUCCA_DUAL
#define FX_INS_BYPASS fm1_ins_bypass                    /* (the second-core test image: dualcfg ins off, hal/fm1_dual.h) */
#else
#define FX_INS_BYPASS 0
#endif
#if DINS
/* ---- each drum sound's two insert slots (fx-rework 2026-10-14; FX slots phase 5 had DIST and COMP fixed): per drum
 * voice (NDRUM states a slot, not per lane: two hits of a sound may overlap), the types and amounts of the voice's lane
 * (fx_slots.c lin_slot, drum_sends.c dins_amt), S1 then S2, each state restarted when the voice is triggered
 * (dins_restart, drums.c drum_on). A voice whose lane has a slot with an amount and the drums' FX on (or whose state still
 * lets go: DYN's reduction, a fading insert) skips its own mix in drums_mix: its block (its sink's buf, the samples after its
 * level, its lane's CUT and DECAY) runs its slots here, then its pan, mix and sends, as drums_mix would have mixed it. So a
 * DYN's threshold is against the level heard (G_DRLVL, the velocity). DYN on a voice: its compressor, the drum track's
 * RATIO ATK REL, no CEIL. The X0X kits' channels mix apart (drum_x0x.c): no per-sound insert there */
#define DINS_SH(t) ((uint32_t)(t) >= FXT_SH0 && (LIN_OK >> (t) & 1u))   /* a shaper a drum voice runs (built, of LIN_T) */
typedef union {                                         /* a voice's slot: the state of the type it holds */
    dist_t d;
#if FELUCCA_MASTER_COMP
    mc_t c;
#endif
#if TFLT_ON
    tflt_t f;
#endif
    dust_t u;
#if IFX_DRV || IFX_MOD
    ifx_drv_t v;                                        /* (FOLD FUZZ, the shapers) */
#endif
#if FELUCCA_INS_PHASER
    ifx_ph_t p;
#endif
#if FELUCCA_INS_FORMANT
    ifx_fm_t m;
#endif
    eq_st_t e;
    int32_t w;
} dins_st_t;
static dins_st_t dins_st[DINS_N][INS_N];
static uint8_t dins_ty[DINS_N][INS_N];                    /* the type each state holds (its restart, the guard) */
static uint32_t dins_ran[DINS_N];                         /* the types (a bit each) that ran on each voice in the last block
                                                         * (cpuguard.c), and this block's */
static uint32_t dins_now[DINS_N];
/* voice k's slot s at rest for type t (as a new voice: a hit starts clean), wet at once at amount a (no fade in) */
static __attribute__((noinline)) FAST(seq) void dins_rest(uint32_t k, uint32_t s, uint32_t t, int32_t a)
{
    dins_st_t *st = &dins_st[k % DINS_N][s & 1u];
    uint32_t i;
    for (i = 0; i < sizeof *st / 4u; i++)
        ((int32_t *)st)[i] = 0;
    dins_ty[k % DINS_N][s & 1u] = (uint8_t)t;
#if FELUCCA_MASTER_COMP
    if (t == FXT_DYN)
        st->c.g13 = 8192;
#endif
    if (t == FXT_DUST)
        st->u.rnd = 0x2545F491 ^ (int32_t)(k * 2654435761u + s);
#if IFX_DRV || IFX_MOD
    if ((t == FXT_FOLD || t == FXT_FUZZ || DINS_SH(t)) && a)
        st->v.w = 32768, st->v.a = (uint8_t)a;
#endif
#if FELUCCA_INS_PHASER
    if (t == FXT_PHSR && a)
        st->p.w = (a > 64 ? 64 : a) * 512, st->p.a = (uint8_t)a;
#endif
#if FELUCCA_INS_FORMANT
    if (t == FXT_FRMT && a)
        st->m.w = 32768, st->m.a = (uint8_t)a;
#endif
    if (t == FXT_EQ3 && a && !eq3_flat(EQ3_V(TRK_DRUM)))
        eq3_engage(&st->e, EQ3_V(TRK_DRUM));         /* (a hit from silence: engaged at once, the drum track's bands) */
    (void)a;
}
static FAST(seq) void dins_restart(uint32_t k)          /* voice k triggered: its lane's slots from rest */
{
    uint32_t l = drums.lane[k % NDRUM], s;
    for (s = 0; s < INS_N; s++)
        dins_rest(k, s, l < DRUM_LANES ? lin_slot[l][s] : (uint32_t)FXT_NONE, l < DRUM_LANES ? lin_amt(l, s) : 0);
}
/* voice k's slot s still letting go at amount 0 (DYN's reduction, an insert's wet share fading) */
AINL int dins_busy(uint32_t k, uint32_t s)
{
    const dins_st_t *st = &dins_st[k][s];
    switch (dins_ty[k][s]) {
#if FELUCCA_MASTER_COMP
    case FXT_DYN: return !tcomp_rest(&st->c);
#endif
#if TFLT_ON
    case FXT_FILT: return st->f.mode != 0;
#endif
#if IFX_DRV || IFX_MOD
    case FXT_FOLD: case FXT_FUZZ: case FXT_SFLD: case FXT_WRAP: case FXT_RECT: case FXT_HARM: case FXT_RING: case FXT_SLEW:
        return st->v.w != 0;
#endif
#if FELUCCA_INS_PHASER
    case FXT_PHSR: return st->p.w != 0;
#endif
#if FELUCCA_INS_FORMANT
    case FXT_FRMT: return st->m.w != 0;
#endif
    case FXT_EQ3: return st->e.w != 0;
    default: return 0;
    }
    (void)st;
}
/* voice k playing note: do its inserts run this block? (on: the drums' FX) */
static HOT2 __attribute__((noinline)) uint32_t dins_of(uint32_t k, uint32_t note, int32_t on)
{
    on = on && !FX_INS_BYPASS;                          /* (dualcfg ins off: the lanes' inserts fade to rest) */
    uint32_t l = dnote_lane(note), a = 0, s;
    for (s = 0; s < INS_N; s++) {
        if (l < DRUM_LANES && dins_ty[k][s] != lin_slot[l][s])
            FAR(dins_rest)(k, s, lin_slot[l][s], 0);    /* (the slot's type changed under the voice: from rest; XIP) */
        if (on && l < DRUM_LANES && (LIN_OK >> lin_slot[l][s] & 1u))
            a |= (uint32_t)(lin_amt(l, s) != 0);      /* (always heard: no master slot needed) */
        a |= (uint32_t)dins_busy(k, s);
    }
    return a;
}
/* type t at amount a on voice k's slot s, n samples of b */
static HOT2 __attribute__((noinline)) void dins_one(uint32_t k, uint32_t s, uint32_t t, int32_t a, int32_t *b, uint32_t n)
{
    dins_st_t *st = &dins_st[k][s];
    if (!a && !dins_busy(k, s))
        return;
    ASTAGE0(0xF0 + ((s & 1u) << 3) + (t & 7u));        /* (a drum lane's insert: slot s, type t's low bits; core.h) */
    dins_now[k] |= FXT_BIT(t);
    switch (t) {
#if FELUCCA_FX_DIST
    case FXT_DIST: dist_run(&st->d, a, b, n); break;
#endif
#if FELUCCA_MASTER_COMP
    case FXT_DYN: {
        mc_set_t c;
        tcomp_settings(&c, a, TRK_DRUM);
        mc_run(&st->c, &c, b, b, b, 0, n);              /* (mono: the key one side, the gain once) */
        break;
    }
#endif
#if TFLT_ON
    case FXT_FILT: {
        tsvf_t c;
        if (tflt_block(&st->f, a, &c, tflt_reso()))
            tflt_run(&st->f, &c, b, n, 0, 2);
        break;
    }
#endif
#if FELUCCA_FX_DUST
    case FXT_DUST: dust_run(&st->u, a, b, 0, n); break;
#endif
#if FELUCCA_INS_FOLD
    case FXT_FOLD: FAST_CALL(insx, ifx_drive)(&st->v, 0, a, b, n); break;
#endif
#if FELUCCA_INS_FUZZ
    case FXT_FUZZ: FAST_CALL(insx, ifx_drive)(&st->v, 1, a, b, n); break;
#endif
#if FELUCCA_INS_PHASER
    case FXT_PHSR: FAST_CALL(insx, ifx_phaser)(&st->p, a, b, n, 3); break;
#endif
#if FELUCCA_INS_FORMANT
    case FXT_FRMT: FAST_CALL(insx, ifx_formant)(&st->m, a, b, n, 3); break;
#endif
#if IFX_DRV || IFX_MOD
    case FXT_SFLD: case FXT_WRAP: case FXT_RECT: case FXT_HARM: case FXT_RING: case FXT_SLEW:
        if (DINS_SH(t))
            ifx_sh_run(&st->v, t, a, b, n);
        break;
#endif
    case FXT_EQ3: (void)FAST_CALL(insx, eq3_run)(&st->e, EQ3_VF(TRK_DRUM), a, b, 0, n); break;   /* (the drum track's bands) */
    default: break;
    }
    (void)st, (void)b, (void)n;
}
static HOT2 __attribute__((noinline)) void dins_post(uint32_t k, uint32_t note, uint32_t i0, uint32_t i1, uint32_t n,
                                                    const dins_mix_t *x)
{
    uint32_t l = dnote_lane(note), i, s;
    dsink_t *H = x->h;                                  /* (the drum half's: its block, its sends, its stem) */
    int32_t *b = H->buf;
    for (i = 0; i < i0; i++)
        b[i] = 0;                                       /* (the block outside the voice: silence) */
    for (i = i1; i < n; i++)
        b[i] = 0;
    for (s = 0; s < INS_N; s++)                         /* S1, then S2 */
        dins_one(k, s, dins_ty[k][s], x->on && l < DRUM_LANES && (LIN_OK >> lin_slot[l][s] & 1u) ? lin_amt(l, s) : 0, b, n);
#if FELUCCA_USB_AUDIO
    dlt_add(l, b, 0, n);                                /* its lane's USB tap after the inserts (ua_tap.h) */
#endif
    /* the mix's pointers and gains in locals: read through x, every store into the mix (an int32_t) would read them
     * again, a sample at a time (each sum as it was: the same products, the same order) */
    int32_t *ml = x->ml, *mr = x->mr, *rev = x->rev, *mono = x->mono, *sr = H->sr, *sd = H->sd, *sc = H->sc;
    int32_t gl0 = x->gl0, gld = x->gld, gr0 = x->gr0, grd = x->grd, r = x->r, d = x->d, c = x->c, rs = mono ? (x->pre ? r : 0) : r;
    for (i = 0; i < n; i++) {
        int32_t y = b[i], ys = clamp(y, -65535, 65535);   /* (the sends: mulq15 fits) */
        if (mono) {
            mono[i] += y;
            if (rs)
                sr[i] += mulq15(ys, rs);
        } else {
            ml[i] += (y * (gl0 + ((gld * (int32_t)i) >> CTL_LOG2))) >> 12;
            mr[i] += (y * (gr0 + ((grd * (int32_t)i) >> CTL_LOG2))) >> 12;
#if FELUCCA_USB_AUDIO
            DCAP(H, i) += y;
#endif
            if (rs)
                rev[i] += mulq15(ys, rs);
        }
        if (d)
            sd[i] += mulq15(ys, d);
        if (c)
            sc[i] += mulq15(ys, c);
    }
}
#if DINS_X0X
/* X0X lane l's channel (drum_x0x.c drums_x0x: not a drums.v voice): b 0, -> 1 its inserts run this block (on: the drums'
 * FX); else the lane's slots on n samples of b, the lane's own state (DINS_XK) */
static __attribute__((noinline)) uint32_t dins_x0x(uint32_t l, int32_t on, int32_t *b, uint32_t n)
{
    uint32_t k = DINS_XK(l), s;
    l %= DRUM_LANES;
    if (!b)
        return FAR(dins_of)(k, DLANE_NOTE(l), on);
    for (s = 0; s < INS_N; s++)
        FAR(dins_one)(k, s, dins_ty[k][s], on && (LIN_OK >> lin_slot[l][s] & 1u) ? lin_amt(l, s) : 0, b, n);
    return 1;
}
#endif
#if FELUCCA_MASTER_COMP
/* the meters (meters.c): voice k's DYN reduction (its slot holding DYN; 0 none) */
static int32_t dins_gr16(uint32_t k)
{
    uint32_t s;
    for (s = 0; s < INS_N; s++)
        if (dins_ty[k % DINS_N][s] == FXT_DYN)
            return dins_st[k % DINS_N][s].c.gr16;
    return 0;
}
#endif
#endif

/* the inserts a track's block calls while in none of its slots, at 0 (they let go, then rest): DIST FILTER COMP (their
 * own rest tests), the further types only while not at rest (insfx.c ifx_awake: built and in no slot, nothing a block) */
#if INS_FX
#define INS_IDLE(k) ((uint32_t)ifx_awake[(k) % NTRK])
#else
#define INS_IDLE(k) 0u
#endif
#define INS_OUT(k, s0, s1) (FXT_BUILT & FXT_INSLOT & ((FXT_BIT(FXT_DIST) | FXT_BIT(FXT_FILT) | FXT_BIT(FXT_COMP) | FXT_BIT(FXT_DUST)) | \
                                                     INS_IDLE(k)) & ~(FXT_BIT(s0) | FXT_BIT(s1)))

/* ---- the drum bus (FX slots, design phase 4; the track insert slots, 2026-10-12): the drum track's own amounts, kept in
 * its P_DIST P_TFLT P_TCOMP (inserts) and P_CHOR P_DLY P_REV (its bus sends; the FX record carries them: fx_slots.c;
 * project_t's slots stay 0), each heard while the drum track's FX are on (P_FXOFF) and, an insert, while one of its two
 * slots holds it (fx_slots.c ins_slot). mix_block renders the drums first, alone on the accumulators, then the SLICER,
 * then here:
 *   S1, S2       the drum track's inserts in its slots' order (DIST, FILTER, COMP): on the bus, L, R and the three
 *                send accumulators the drum sounds filled (D7). DIST a state each (a send's only while it carries a
 *                signal, and one block after), FILTER an SVF state each, COMP one detector on L / R (stereo-linked)
 *                whose gain every channel takes, so the echoes duck with the drums. At the guard's QUALITY level they
 *                run on L / R only (the echoes take the bus before them: cpuguard.h, D9)
 *   (no sends)   the drum bus sends nothing of its own (2026-10-18, replacing D5's bus sends): the drum track's REV DLY
 *                CHO scale each sound's own send (drum_sends.c dsend_kit)
 * At 0 each costs a compare a block; nothing here touches a sample then (the mix of before, sample for sample) */
static int32_t *const DBUS_CH[5] = {mix_l, mix_r, send_r, send_d, send_c};
#define DBUS_NC() (CG_LEVEL >= CG_L_QUALITY ? 2u : 5u)   /* the channels the inserts run on */
#if FELUCCA_FX_DIST
static dist_t dbus_dist[5];
static uint8_t dbus_live, dbus_don;                     /* the channels that carried a signal last block; DIST ran */
static HOT2 __attribute__((noinline)) void dbus_dist_run(int32_t d, uint32_t n, uint32_t nc)
{
    uint32_t c, i, live = 0;
    for (c = 0; c < nc; c++) {
        int32_t *b = DBUS_CH[c], any = 0;
        for (i = 0; i < n; i++)
            any |= b[i];
        live |= any ? 1u << c : 0u;
        if (any || (dbus_live >> c & 1u))
            dist_run(&dbus_dist[c], d, b, n);
        else
            dbus_dist[c].env = 0;                       /* (silent: it restarts with the next signal) */
    }
    for (; c < 5u; c++)
        dbus_dist[c].env = 0;                           /* (QUALITY: the sends' states restart when they come back) */
    dbus_live = (uint8_t)live;
}
#endif
#if FELUCCA_MASTER_COMP
static mc_t dbus_comp = {0, 0, 8192, 0};
static int32_t dbus_g[CTL];                             /* the detector's gain over the block, Q13 */
static HOT2 __attribute__((noinline)) void dbus_comp_run(int32_t amt, uint32_t n, uint32_t nc)
{
    mc_set_t s;
    uint32_t c, i;
    for (i = 0; i < n; i++)
        dbus_g[i] = 8192;                               /* (mc_mul13(8192, g) = g: mc_run writes the gain itself) */
    tcomp_settings(&s, amt, TRK_DRUM);
    mc_run(&dbus_comp, &s, mix_l, mix_r, dbus_g, 0, n);   /* (the gain alone, into dbus_g) */
    for (c = 0; c < nc; c++) {
        int32_t *b = DBUS_CH[c];
        for (i = 0; i < n; i++)
            b[i] = mc_mul13(b[i], dbus_g[i]);           /* (as mc_run applies it: unity is exact) */
    }
}
static HOT2 __attribute__((noinline)) void dbus_dyn(int32_t a, uint32_t n, uint32_t nc)   /* DYN: COMP, then CEIL on L / R */
{
    tlim_set(&tlim[TRK_DRUM], tlim_dr, a ? INS_CSET(TRK_DRUM)[4] : 0);
    if (a || !tcomp_rest(&dbus_comp))                   /* (at 0 it lets go first) */
        dbus_comp_run(a, n, nc);
    if (tlim[TRK_DRUM].on)
        tlim_block(&tlim[TRK_DRUM], tlim_dr, mix_l, mix_r, n);
}
#endif
/* insert type t on the drum bus; live: in a slot and FX on (else at 0: DIST restarts, FILTER opens, COMP lets go) */
static HOT2 __attribute__((noinline)) void dbus_ins(uint32_t t, int32_t live, uint32_t n, uint32_t nc)
{
    const int16_t *p = TDRUM->p;
#if FELUCCA_FX_DIST
    if (t == FXT_DIST) {
        int32_t d = live ? p[P_DIST] : 0;
        if (d) {
            dbus_dist_run(d, n, nc);
            dbus_don = 1;
        } else if (dbus_don) {                          /* (off: every state restarts when it comes back) */
            uint32_t c;
            for (c = 0; c < 5u; c++)
                dbus_dist[c].env = 0;
            dbus_don = 0, dbus_live = 0;
        }
    }
#endif
#if TFLT_ON
    if (t == FXT_FILT) {                                /* the drum track's FILTER (2.4's): the bus holds the drums alone */
        tflt_t *f = &tflt[TRK_DRUM];
        tsvf_t c;
        uint32_t ch;
        if (tflt_block(f, live ? p[P_TFLT] : 0, &c, tflt_reso()))
            for (ch = 0; ch < nc; ch++)
                tflt_run(f, &c, DBUS_CH[ch], n, ch, 2);
    }
#endif
#if FELUCCA_MASTER_COMP
    if (t == FXT_COMP)
        dbus_dyn(live ? p[P_TCOMP] : 0, n, nc);
#endif
#if INS_FX
    if (IFX_TYPE(t) && FXT_AMT[t] != 0xFFu)   /* (insfx.c: L and R; at 0 it fades
                                                        * out, then rests; JUNO CHORUS: fxi_kern.c) */
        ifx_bus(t, live ? p[FXT_AMT[t]] : 0, mix_l, mix_r, n);
#endif
#if FELUCCA_FX_DUST
    if (t == FXT_DUST)                                  /* (the bus's L / R; at 0 its bed falls to 0) */
        dust_run(&tdust[TRK_DRUM], live ? p[P_TDUST] : 0, mix_l, mix_r, n);
#endif
    (void)p, (void)live, (void)n, (void)nc;
}
static HOT2 __attribute__((noinline)) void dbus_run(uint32_t n)
{
    int32_t on = fx_on(TDRUM);
    uint32_t s0 = ins_slot[TRK_DRUM][0], s1 = ins_slot[TRK_DRUM][1], t, m, nc = DBUS_NC();
    ASTAGE0(0x98);
#if DINS
    for (t = 0; t < DINS_N; t++)                        /* (the drums have rendered: the voices' inserts that ran) */
        dins_ran[t] = dins_now[t], dins_now[t] = 0;
#endif
    if (!FX_INS_BYPASS) {
        ASTAGE0(0xC0 + (s0 & 0x1Fu));                   /* (the drum bus's insert type running: core.h) */
        dbus_ins(s0, on && INS_ON(TRK_DRUM, s0), n, nc);   /* S1, S2 (an empty slot, a type not built: nothing) */
        ASTAGE0(0xC0 + (s1 & 0x1Fu));
        dbus_ins(s1, on && INS_ON(TRK_DRUM, s1), n, nc);
        for (t = 0, m = INS_OUT(TRK_DRUM, s0, s1); m; t++, m >>= 1)   /* the inserts in no slot: at 0 (INS_OUT) */
            if (m & 1u) {
                ASTAGE0(0xE0 + (t & 0x1Fu));
                dbus_ins(t, 0, n, nc);
            }
    }
    ASTAGE0(0x99);
    /* (no send of its own since 2026-10-18, the user: "the main drum track sends actually send nothing": the drum track's
     * REV DLY CHO are the lanes' multipliers, drum_sends.c dsend_kit; each sound sends, from its voice) */
    ASTAGE0(0x9A);
#if FELUCCA_USB_AUDIO
    ua_dbus_tap(mix_l, mix_r, n);                       /* the drum bus for a USB channel that takes it (ua_tap.h) */
#endif
}

/* ---- a part's two insert slots (2026-10-12: "two slot, configurable per track (filter, disto, comp etc)"): after
 * the SLICER (D2), S1 then S2 (fx_slots.c ins_slot), each its type's amount (P_DIST, P_TFLT, P_TCOMP) while the part's
 * FX are on; the inserts in no slot run at 0 (DIST rests, the FILTER glides open then rests, COMP lets go). In main
 * RAM (HOT2): mix_part (HOT) calls it once a block */
AINL void ins_one(track_t *t, uint32_t k, uint32_t ty, int32_t live, int32_t *b, uint32_t n)
{
#if FELUCCA_FX_DIST
    if (ty == FXT_DIST)
        dist_run(&t->dist, live ? t->p[P_DIST] : 0, b, n);
#endif
#if TFLT_ON
    if (ty == FXT_FILT)
        tflt_part(t, live ? t->p[P_TFLT] : 0, b, n);
#endif
#if FELUCCA_MASTER_COMP
    if (ty == FXT_COMP)
        tcomp_run(&tcomp[k], live ? t->p[P_TCOMP] : 0, b, b, n, k);
#endif
#if INS_FX
    if (IFX_TYPE(ty) && FXT_AMT[ty] != 0xFFu)   /* (insfx.c; at 0 it fades out,
                                                        * then rests; JUNO CHORUS: fxi_kern.c) */
        ifx_part(ty, k, live ? t->p[FXT_AMT[ty]] : 0, b, n);
#endif
#if FELUCCA_FX_DUST
    if (ty == FXT_DUST)
        dust_run(&tdust[k], live ? t->p[P_TDUST] : 0, b, 0, n);
#endif
    (void)t, (void)k, (void)ty, (void)live, (void)b, (void)n;
}
static HOT2 __attribute__((noinline)) void ins_part(track_t *t, int32_t *b, uint32_t n)
{
    uint32_t k = (uint32_t)(t - trk) % NPART, s0 = ins_slot[k][0], s1 = ins_slot[k][1], ty, m;
    int32_t on = fx_on(t);
    ins_one(t, k, s0, on && INS_ON(k, s0), b, n);
    ins_one(t, k, s1, on && INS_ON(k, s1), b, n);
    for (ty = 0, m = INS_OUT(k, s0, s1); m; ty++, m >>= 1)   /* (in no slot: INS_OUT) */
        if (m & 1u)
            ins_one(t, k, ty, 0, b, n);
}

/* part t's glides one block on (XIP: once a block): g = the targets of t->gl in; out: where LEVEL and the pan gains
 * start this block (t->gl: where they end), the sends' gains for the whole block */
static __attribute__((noinline)) void gl_part(track_t *t, int32_t *g)
{
    uint32_t k;
    for (k = 0; k < 6u; k++) {
        int32_t c0 = t->gl_on ? t->gl[k] : g[k];        /* (the first block, or after silence: at the target) */
        t->gl[k] = glide_next(c0, g[k]);
        g[k] = k < 3u ? c0 : t->gl[k];
    }
    t->gl_on = 1;
}

#if FELUCCA_INS_XDLY || INS_REV || INS_DLY
#define IFX_RINGING(t) ifx_ringing((uint32_t)((t) - trk))   /* (XDLY's, DLY's repeats, REV's tail outlast the voices:
                                                         * fxi_kern.c) */
#else
#define IFX_RINGING(t) 0
#endif
/* one synth part into the dry mix and the sends; a part with no voice sounding costs
 * the LFO tick and a cleared buffer only (after the DIST tail has run out) */
static HOT void mix_part(track_t *t, uint32_t n MIXACC_PARAM)
{
    int32_t *b = MX(part_buf);
    uint32_t i;
    int32_t g0 = 32767 - t->att, g1 = gain_next(t);
    uint32_t nr = track_render(t, b, n);
    BENCH_SIG((uint32_t)(t - trk), b, n);
    if (nr)
        t->tail = 16;                                   /* blocks of DIST state to run out after the last voice */
    else if ((!t->tail || !t->p[P_DIST] || !fx_on(t) || !--t->tail) && !slicer_busy(t) && !IFX_RINGING(t))
        g0 = g1 = 0;                                    /* silent: nothing to mix, as a muted part */
    if (!g0 && !g1) {                                   /* silent, or MUTE / SOLO (the voices run, nothing is heard) */
        slicer_track(t, 0, n);                          /* (the SLICER's step clock runs on) */
#if FELUCCA_MASTER_COMP
        tcomp_quiet(t, b, n);                           /* (its COMP insert lets go: no freeze) */
#endif
#if INS_FX
        ifx_quiet_part(t);                              /* (a further insert switched off meanwhile: at rest) */
#endif
        t->gl_on = 0;                                   /* the gains settle at once */
        return;
    }
    {
        int32_t lvl = LEVEL_Q12[t->p[P_LEVEL] ? clamp(t->p[P_LEVEL] + t->p[P_ED_FX], 1, 127) : 0], pan = t->p[P_PAN];   /* (+ the sound's trim: 1/2 dB steps, as LEVEL's) */
        int32_t gl, gr;
        int32_t on = fx_on(t), pk = t->peak;          /* FX bypass: no sends (the buses' tails ring out) */
        pan_gains(pan, &gl, &gr);                     /* (dsp.c) */
        uint32_t ik = (uint32_t)(t - trk);              /* (a type the part holds as an insert: its amount is that insert's
                                                         * MIX, no send to its bus, 2026-10-29: core.h INS_REV; also while that insert is FULL (no
                                                         * memory, bypassed): the track plays dry and sends nothing, no
                                                         * fallback to the shared send, 2026-10-30 ruling) */
        int32_t c = on && FXS_IN(FXT_CHO) && !INS_ON(ik, FXT_CHO) ? t->p[P_CHOR] * 258 : 0;   /* (a send in no FX slot: */
        int32_t d = on && FXS_IN(FXT_DLY) && !INS_ON(ik, FXT_DLY) ? t->p[P_DLY] * 258 : 0;    /* none, fx_slots.c) */
        int32_t r = on && FXS_IN(FXT_REV) && !INS_ON(ik, FXT_REV) ? t->p[P_REV] * 258 : 0;
        int32_t ga = mulq15(g0, duck.g0), gb = mulq15(g1, duck.g1);   /* mute x duck, ramped over the block */
        slicer_track(t, b, n);                          /* slicer.c: first (D2), before the inserts, level, pan, sends */
        if ((FELUCCA_FX_DIST || TFLT_ON || FELUCCA_MASTER_COMP || INS_FX || FELUCCA_FX_DUST) && !FX_INS_BYPASS)
            ins_part(t, b, n);                          /* its two insert slots, S1 then S2 (above) */
        if (scope_src && t == &trk[scope_src - 1u])     /* the SCOPE on this part: its block, both sides */
            FAR(vis_tap_block)(b, b, n);
        int32_t g[6] = {lvl, gl, gr, c, d, r}, lvl0, dl, gl0, gr0, dgl, dgr, xmax;
        FAR(gl_part)(t, g);                             /* the sends step once a block (0.7 ms steps, each < 7 % of
                                                         * the move: into the buses, unheard) */
        lvl0 = g[0], gl0 = g[1], gr0 = g[2], c = g[3], d = g[4], r = g[5];
        dl = (t->gl[0] - lvl0) >> CTL_LOG2;
        dgl = t->gl[1] - gl0, dgr = t->gl[2] - gr0;
        xmax = c > d ? c : d;
        xmax = 0x7FFFFFFF / ((xmax > r ? xmax : r) | 1);   /* sends: loud chords at a high LEVEL */
#if FELUCCA_USB_AUDIO
        int32_t *cap = track_capture + (t - trk);       /* this part's USB stem */
#if FELUCCA_USB_AUDIO_8
        ua_trk_tap(ik, MX(mix_l), MX(mix_r), n, 0u);    /* .. and in stereo: the sums before it adds (ua_mx.h) */
#endif
#endif
        for (i = 0; i < n; i++) {
            /* pre-shift: 8 loud voices; the input saturates where LEVEL would overflow (FM6 keeps Dexed's
             * headroom, 16 unit sines a voice: as Melodee's mix_part; no other engine gets there) */
            int32_t g = ga + (((gb - ga) * (int32_t)i) >> CTL_LOG2);   /* (mute x duck: above) */
            int32_t x = mix_lg(b[i], lvl0 + dl * (int32_t)i, g), a, xs;   /* (LEVEL and the gain: above) */
            a = x < 0 ? -x : x;
            xs = clamp(x, -xmax, xmax);                 /* sends: mulq15 would overflow */
#if FELUCCA_USB_AUDIO
            cap[i * NTRK] = x;
#endif
            if (a > pk)
                pk = a;
            if (c)
                MX(send_c)[i] += mulq15(xs, c);
            if (d)
                MX(send_d)[i] += mulq15(xs, d);
            if (r)
                MX(send_r)[i] += mulq15(xs, r);
            MX(mix_l)[i] += MIX_PAN(x, gl0 + ((dgl * (int32_t)i) >> CTL_LOG2));   /* (x may pass 2^19: shifted first) */
            MX(mix_r)[i] += MIX_PAN(x, gr0 + ((dgr * (int32_t)i) >> CTL_LOG2));
        }
        t->peak = pk;
#if FELUCCA_INS_WIDTH
        if (ifx_sd[(uint32_t)(t - trk) % NPART])        /* WIDE's side (insfx.c): after the level, L+ R- */
            FAST_CALL(insx, ifx_side_mix)(ifx_side[(uint32_t)(t - trk) % NPART], lvl0, dl, ga, gb, MX(mix_l), MX(mix_r), n);
#endif
#if FELUCCA_INS_JCHORUS
        if (ifx_jsd[(uint32_t)(t - trk) % NPART])       /* JUNO CHORUS's side (fxi_kern.c): as WIDE's */
            FAST_CALL(insx, ifx_side_mix)(ifx_jside[(uint32_t)(t - trk) % NPART], lvl0, dl, ga, gb, MX(mix_l), MX(mix_r), n);
#endif
#if INS_REV
        if (ifx_rsd[(uint32_t)(t - trk) % NPART])       /* the REV insert's side (fxi_send.c): as WIDE's */
            FAST_CALL(insx, ifx_side_mix)(ifx_rside[(uint32_t)(t - trk) % NPART], lvl0, dl, ga, gb, MX(mix_l), MX(mix_r), n);
#endif
#if INS_CHO
        if (ifx_csd[(uint32_t)(t - trk) % NPART])       /* the CHO insert's side (fxi_send.c): as WIDE's */
            FAST_CALL(insx, ifx_side_mix)(ifx_cside[(uint32_t)(t - trk) % NPART], lvl0, dl, ga, gb, MX(mix_l), MX(mix_r), n);
#endif
#if FELUCCA_ENG_DRONE
        if (ENG_IS(ENGINES[t->engine % NENGINES], DRONE) && DRONE_MEM((uint32_t)(t - trk) % NPART)->sd)   /* DRONE's BEAT: */
            FAST_CALL(insx, ifx_side_mix)(DRONE_MEM((uint32_t)(t - trk) % NPART)->side, lvl0, dl, ga, gb, MX(mix_l), MX(mix_r), n);   /* the ears' side */
#endif
#if FELUCCA_A2W
        if (a2w_st[(uint32_t)(t - trk) % NPART].sd) {  /* ANALOG 2's WIDTH (eng_analog2.c): the copies' side, used once */
            a2w_st[(uint32_t)(t - trk) % NPART].sd = 0;
            FAST_CALL(insx, ifx_side_mix)(a2w_st[(uint32_t)(t - trk) % NPART].side, lvl0, dl, ga, gb, MX(mix_l), MX(mix_r), n);
        }
#endif
#if FELUCCA_USB_AUDIO && FELUCCA_USB_AUDIO_8
        ua_trk_tap(ik, MX(mix_l), MX(mix_r), n, 1u);    /* what it added: its pan, its sides */
#endif
    }
}
#include "punch/punch.c"            /* PUNCH-IN FX on the whole mix (FX held + a white key) */

/* ---- the master's two insert slots (fx_slots.c mst_slot; fx-rework 2026-10-14): after the returns and PUNCH, S1 then
 * S2, before the master volume. FILT is the DJ filter of before (the track FILTER's code on L / R: tflt_run with no
 * shift is djf_process's, sample for sample), DUST the master DUST, DYN the master COMP (its limiter stays at the
 * output, mix_finish); the other types on L / R as on the drum bus. A type in no slot at 0: it lets go, then rests */
#if FELUCCA_FX_DIST
static dist_t mst_dist[2];
#endif
static HOT2 __attribute__((noinline)) void mst_ins(uint32_t t, int32_t live, int32_t *l, int32_t *r, uint32_t n)
{
#if FELUCCA_FX_DIST
    if (t == FXT_DIST) {
        int32_t d = live ? mst_amt[FXT_DIST] : 0;
        dist_run(&mst_dist[0], d, l, n);
        dist_run(&mst_dist[1], d, r, n);
    }
#endif
#if TFLT_ON
    if (t == FXT_FILT) {
        tflt_t *f = &tflt[NTRK];
        tsvf_t c;
        if (tflt_block(f, live ? song.g[G_FILT] : 0, &c, TFLT_RESO0)) {
            tflt_run(f, &c, l, n, 0, 0);
            tflt_run(f, &c, r, n, 1, 0);
        }
    }
#endif
#if FELUCCA_MASTER_COMP
    if (t == FXT_DYN)
        mc_master(live, l, r, n);                       /* COMP, GAIN; LIMIT's switch (master_comp.c; off: nothing) */
#endif
    if (t == FXT_DUST)
        dust_run(&mst_dust, live && FELUCCA_FX_DUST ? song.g[G_DUST] : 0, l, r, n);
#if INS_FX
    if (IFX_TYPE(t) && FXT_AMT[t] != 0xFFu)
        ifx_mst(t, live ? mst_amt[t] : 0, l, r, n);
#endif
    (void)live, (void)l, (void)r, (void)n;
}
#if INS_FX
#define MST_IDLE() ifx_awake[IFX_AW_MST]
#else
#define MST_IDLE() 0u
#endif
static HOT2 __attribute__((noinline)) void mst_run(int32_t *l, int32_t *r, uint32_t n)
{
    uint32_t s0 = mst_slot[0], s1 = mst_slot[1], t, m;
    mst_ins(s0, MST_ON(s0), l, r, n);
    mst_ins(s1, MST_ON(s1), l, r, n);
    m = MST_OK & ((FXT_BIT(FXT_DIST) | FXT_BIT(FXT_FILT) | FXT_BIT(FXT_DYN) | FXT_BIT(FXT_DUST)) | MST_IDLE()) &
        ~(FXT_BIT(s0) | FXT_BIT(s1));
    for (t = 0; m; t++, m >>= 1)                        /* (in no slot: at 0) */
        if (m & 1u)
            mst_ins(t, 0, l, r, n);
}

/* ---- a stereo owner's insert of any type (fx-pool 2026-10-15; was the USB input's ut_ins): the USB input track and the
 * returns A B C (rt_run). Its own DIST (a side each), FILTER, DYN (a compressor with the default RATIO ATK REL and AUTO
 * make-up, no CEIL), DUST; the further types on L and R (insfx.c ifx_st: i0 the owner's index, the pool's instances for the
 * limited ones). a: the amount (0: it lets go) */
typedef struct {
#if FELUCCA_FX_DIST
    dist_t d[2];
#endif
#if TFLT_ON
    tflt_t f;
#endif
#if FELUCCA_MASTER_COMP
    mc_t c;
#endif
    dust_t u;
} sto_t;
#if FELUCCA_MASTER_COMP
#define STO_C .c = {0, 0, 8192, 0},
#else
#define STO_C
#endif
#define STO_INIT(seed) {STO_C .u = {0, 0, 0, 0, 0, (int32_t)(seed), 0, 0}}
static HOT2 __attribute__((noinline)) void sto_ins(sto_t *o, uint32_t i0, uint32_t t, int32_t a, int32_t *l, int32_t *r,
                                                   uint32_t n)
{
#if FELUCCA_FX_DIST
    if (t == FXT_DIST) {
        dist_run(&o->d[0], a, l, n);
        dist_run(&o->d[1], a, r, n);
    }
#endif
#if TFLT_ON
    if (t == FXT_FILT) {
        tsvf_t c;
        if (tflt_block(&o->f, a, &c, TFLT_RESO0)) {
            tflt_run(&o->f, &c, l, n, 0, 0);
            tflt_run(&o->f, &c, r, n, 1, 0);
        }
    }
#endif
#if FELUCCA_MASTER_COMP
    if (t == FXT_DYN && (a || !tcomp_rest(&o->c))) {
        mc_set_t c;
        int32_t thr = a > 0 ? -1 - (a - 1) * 29 / 126 : 0;
        mc_settings(&c, thr, GP[G_CRAT].def, GP[G_CATK].def, GP[G_CREL].def, (-thr * MC_SLOPE[GP[G_CRAT].def & 7]) >> 15);
        mc_run(&o->c, &c, l, r, l, r, n);
    }
#endif
    if (t == FXT_DUST)
        dust_run(&o->u, FELUCCA_FX_DUST ? a : 0, l, r, n);
#if INS_FX
    if (IFX_TYPE(t) && FXT_AMT[t] != 0xFFu && (FXT_BUILT >> t & 1u))   /* (what the owner may hold: its slots' lists; GATER:
                                                        * the USB input's only, insfx.c ifx_st_run) */
        ifx_st(t, i0, a, l, r, n);
#endif
    (void)o, (void)i0, (void)a, (void)l, (void)r, (void)n;
}
/* the types an owner still runs at 0 out of its slots (they let go), i0's ifx_awake entry with them */
#if INS_FX
#define STO_AWAKE(i0) ifx_awake[ifx_aw(i0)]
#else
#define STO_AWAKE(i0) 0u
#endif
#define STO_IDLE(i0) ((FXT_BIT(FXT_DIST) | FXT_BIT(FXT_FILT) | FXT_BIT(FXT_DYN) | FXT_BIT(FXT_DUST) | STO_AWAKE(i0)) & RT_OK)

/* ---- the returns A B C holding a type that is not a send (fx_slots.c fxs_rty, fx-pool): each on its line's send (mono,
 * into L and R), its slot's amount, out times the line's return level into the mix, 100 % wet. The line's own send bus then
 * hears silence (its send zeroed here). A type gone from a return: its states let go on silence for RT_TAIL blocks */
#define RT_TAIL 64u                                     /* blocks (46 ms): every insert here is at rest by then */
static sto_t rt_sto[3] = {STO_INIT(0x2B9F11C5), STO_INIT(0x6A09E667), STO_INIT(0x3C6EF372)};
static uint8_t rt_tail[3];                              /* blocks of tail left */
/* A return whose insert has no instance (FULL: no memory for its line; the main loop's pass has not handed it out yet, the same
 * for a block or two) is MUTED, 2026-10-30 ruling: it outputs nothing until the insert is placed (not a pass-through of
 * the send, not the shared reverb). Any limited type (CHO DLY REV ECHO JUNO FLNG XDLY), whatever it is. The user's mute
 * (fx_rmute) is left alone: it is saved with the project, this is the memory's state. rt_nomem: the audio's test (the
 * instance, fxi_at); fx_rfull: the UI's (the main loop: FULL, not the passing WAIT) */
#if INS_LIM
#define rt_nomem(j, t) (FXT_IS_LIM(t) && !ifx_has(t, IFX_RT(j)))
static uint32_t fx_rfull(uint32_t j) { return fxi_ostate(FXI_RT0 + j % 3u, fxs_rty[j % 3u]) == FXI_FULL; }
#else
#define rt_nomem(j, t) ((void)(j), (void)(t), 0)
#define fx_rfull(j) ((void)(j), 0u)
#endif
static HOT2 __attribute__((noinline)) void rt_line(uint32_t j, uint32_t n)   /* line j's return (fx_buses: in a chain's place) */
{
    int32_t *const snd[3] = {send_c, send_d, send_r};
    uint32_t i, t, m;
    int32_t l[CTL], r[CTL], g = FX_RETQ(RET_LV(j % 3u));
    j %= 3u;
    t = fxs_rty[j];
    if (t == FXT_NONE && !rt_tail[j])
        return;
    if (t != FXT_NONE)
        for (i = 0; i < n; i++)
            l[i] = r[i] = snd[j][i], snd[j][i] = 0;   /* (its bus: silence) */
    else
        for (i = 0; i < n; i++)
            l[i] = r[i] = 0;
    if (t != FXT_NONE) {                               /* PRE, the effect, POST (fx_slots.c rp_ty) */
        if (RP_HAS(j, RP_PRE))
            sto_ins(&rt_sto[j], IFX_RT(j), rp_ty[j][RP_PRE], rp_amt[j][RP_PRE], l, r, n);
        sto_ins(&rt_sto[j], IFX_RT(j), t, rt_amt(j), l, r, n);
        if (RP_HAS(j, RP_POST))
            sto_ins(&rt_sto[j], IFX_RT(j), rp_ty[j][RP_POST], rp_amt[j][RP_POST], l, r, n);
    }
    for (i = 0, m = STO_IDLE(IFX_RT(j)) & ~FXT_BIT(t) & ~RP_BITS(j); m; i++, m >>= 1)   /* (in no return: at 0, they let go) */
        if (m & 1u)
            sto_ins(&rt_sto[j], IFX_RT(j), i, 0, l, r, n);
    rt_tail[j] = t != FXT_NONE ? (uint8_t)RT_TAIL : (uint8_t)(rt_tail[j] - 1u);
    if (!g || (t != FXT_NONE && rt_nomem(j, t)))      /* (muted: the user's, or no memory for its insert) */
        return;
    int32_t pk = 0;
    UA_RET_SUB(j, mix_l, mix_r, n);                     /* (what the return adds to the mix: USB RET, ua_tap.h) */
    SC_RET(j, mix_l, mix_r, n, -1);
    for (i = 0; i < n; i++) {
        int32_t a = g >= 32768 ? l[i] : (l[i] >> 4) * (g >> 3) >> 8, b = g >= 32768 ? r[i] : (r[i] >> 4) * (g >> 3) >> 8;
        mix_l[i] += a, mix_r[i] += b;
        pk = (b < 0 ? -b : b) > pk ? (b < 0 ? -b : b) : pk;
    }
    UA_RET_ADD(j, mix_l, mix_r, n);
    SC_RET(j, mix_l, mix_r, n, 1);
    if (pk > fx_ret_pk[j])
        fx_ret_pk[j] = pk;                              /* (the mixer's return meter: this line's block peak, after its return level) */
}
static HOT2 __attribute__((noinline)) void rt_run(uint32_t n)
{
    uint32_t j;
    for (j = 0; j < 3u; j++)
        rt_line(j, n);
}
/* ---- a bus line's inserts (the chorus', the delay's, the reverb's return: fx_slots.c rp_ty). From XIP (FAR: a call a block
 * only while a return has an insert; no RAM code). rp_block: the lines whose wrapper runs (an insert, or one letting go for
 * RT_TAIL blocks after the last went); rp_pre_bus: the PRE on the line's mono send (into L and R, back as (L + R) / 2);
 * rp_line_in / rp_line_out: the wet so far kept apart (the pool) so the line's output is alone in the wet; rp_post_bus: POST,
 * the types letting go at 0, then the line's level and mute (the bus ran at unity: RET_LVB) -> the block's peak (the
 * mixer's RET row meter) */
static uint8_t rp_tail[3];
static int32_t rp_sl[CTL] __attribute__((section(".pool"))), rp_sr[CTL] __attribute__((section(".pool")));
static void rp_pre_bus(uint32_t j, int32_t *x, uint32_t n);
static __attribute__((noinline)) void rp_block(uint32_t n)   /* (rets_mix: a block's plan; no chain: the PREs before the buses) */
{
    int32_t *const snd[3] = {send_c, send_d, send_r};
    uint32_t j, m = 0, bus;
    for (j = 0; j < 3u; j++) {
        bus = (fxs_lnl >> j & 1u) && fxs_rty[j] == FXT_NONE;
        if (bus && (RP_HAS(j, RP_PRE) || RP_HAS(j, RP_POST)))
            rp_tail[j] = (uint8_t)RT_TAIL;
        else if (rp_tail[j])
            rp_tail[j]--;
        if (bus && rp_tail[j])
            m |= 1u << j;
    }
    rp_lvm = (uint8_t)m;
    for (j = 0; !rs_on && j < 3u; j++)
        if ((m >> j & 1u) && RP_HAS(j, RP_PRE))
            rp_pre_bus(j, snd[j], n);
}
static __attribute__((noinline)) void rp_pre_bus(uint32_t j, int32_t *x, uint32_t n)
{
    int32_t l[CTL], r[CTL];
    uint32_t i;
    j %= 3u;
    for (i = 0; i < n; i++)
        l[i] = r[i] = x[i];
    FAR(sto_ins)(&rt_sto[j], IFX_RT(j), rp_ty[j][RP_PRE], rp_amt[j][RP_PRE], l, r, n);
    for (i = 0; i < n; i++)
        x[i] = (l[i] + r[i]) >> 1;
}
/* before line j's bus (how: bit 0 the block's first line, the wet not written yet; bit 1 a chain's bus line: its PRE here) */
static __attribute__((noinline)) void rp_line_in(uint32_t j, int32_t *wl, int32_t *wr, uint32_t n, uint32_t how)
{
    uint32_t i;
    int32_t *const snd[3] = {send_c, send_d, send_r};
    for (i = 0; i < n; i++) {
        rp_sl[i] = how & 1u ? 0 : wl[i], rp_sr[i] = how & 1u ? 0 : wr[i];
        wl[i] = wr[i] = 0;
    }
    if ((how & 2u) && RP_HAS(j % 3u, RP_PRE))
        rp_pre_bus(j, snd[j % 3u], n);
}
static __attribute__((noinline)) int32_t rp_post_bus(uint32_t j, int32_t *wl, int32_t *wr, uint32_t n)
{
    uint32_t i, m;
    int32_t g, pk = 0;
    j %= 3u;
    g = FX_RETQ(RET_LV(j));
    if (RP_HAS(j, RP_POST))
        FAR(sto_ins)(&rt_sto[j], IFX_RT(j), rp_ty[j][RP_POST], rp_amt[j][RP_POST], wl, wr, n);
    for (i = 0, m = STO_IDLE(IFX_RT(j)) & ~RP_BITS(j); m; i++, m >>= 1)   /* (in no stage: at 0, they let go) */
        if (m & 1u)
            FAR(sto_ins)(&rt_sto[j], IFX_RT(j), i, 0, wl, wr, n);
    for (i = 0; i < n; i++) {
        int32_t a = g >= 32768 ? wl[i] : (wl[i] >> 4) * (g >> 3) >> 8, b = g >= 32768 ? wr[i] : (wr[i] >> 4) * (g >> 3) >> 8;
        wl[i] = a, wr[i] = b;
        b = b < 0 ? -b : b;
        pk = b > pk ? b : pk;
    }
    return pk;
}
/* after line j's bus: POST, the level, the mute; the wet kept apart back; -> the line's peak */
static __attribute__((noinline)) int32_t rp_line_out(uint32_t j, int32_t *wl, int32_t *wr, uint32_t n)
{
    uint32_t i;
    int32_t pk = rp_post_bus(j, wl, wr, n);
    if (scope_src == SCOPE_RET0 + j)
        FAR(scope_ret_acc)(wl, wr, n, 0);               /* (the SCOPE on this return: its output alone here; XIP to RAM: FAR) */
    for (i = 0; i < n; i++)
        wl[i] += rp_sl[i], wr[i] += rp_sr[i];
    return pk;
}

#if FELUCCA_USB_AUDIO
/* ---- the USB input as a track (fx-rework stage 3; fx_slots.c ut): the computer's audio from the playback ring
 * (usb_audio_stream.c ua_take, a block, with the USB service held off for the copy only), its two insert slots on L and R
 * (sto_ins: any insert type, states of its own, the pool's instances for CHRS ECHO JUNO FLNG; DYN: a compressor with the
 * default RATIO ATK REL and AUTO make-up, no CEIL; a mono insert type runs on each side; GATER one gain on both), its LEVEL, MUTE (a block's fade), PAN (the balance: the pan law on each
 * side), FX on, its sends from its mid; then into the mix bus with the tracks, before the returns and the master. At its
 * defaults (unity, centre, no slot) the samples go in as they are: the mix as before but that the master's inserts now
 * take them too (they were added after the master's limiter) */
static uint32_t ua_take(int32_t *l, int32_t *r, uint32_t n);   /* usb_audio_stream.c (XIP: FAR) */
static int32_t ut_l[CTL], ut_r[CTL];
static sto_t ut_sto = STO_INIT(0x4F1BBCDD);
static int32_t ut_g = 32767, ut_lv = 4096, ut_snd[3];   /* the mute gain, the level and the sends at the end of the last block */
static volatile int32_t ut_pk;                          /* its peak since the mixer took it (op_mixdraw.c), after its level */
static volatile uint8_t ut_live;                        /* frames came in the last block (the mixer: "no stream") */
#define ut_ins(t, a, l, r, n) sto_ins(&ut_sto, IFX_UT, t, a, l, r, n)
/* silent: MUTE, or something else is soloed and not the USB input (core.h trk_silent: one solo set) */
AINL int ut_silent(void)
{
    uint32_t s = song.solo;
    return ut.v[UTV_MUTE] || (s && !(s & SOLO_USB));
}
/* the USB input into the mix (mix_block, dual.c mix_block_dual: after the parts, before mix_finish) */
static HOT2 __attribute__((noinline)) void ut_mix(uint32_t n)
{
    uint32_t i, s, t, m, got = FAR(ua_take)(ut_l, ut_r, n), on = ut.v[UTV_FXON] != 0;
    int32_t g1 = ut_silent() ? 0 : 32767, lv1 = LEVEL_Q12[clamp(ut.v[UTV_LVL], 0, 127)], gl, gr, to[3], mx = 0, xmax, pk = ut_pk;
    ut_live = (uint8_t)got;
    if (!got) {
        if (ut.slot[0] == FXT_NONE && ut.slot[1] == FXT_NONE)
            return;                                     /* (no stream, no insert: nothing to do) */
        for (i = 0; i < n; i++)
            ut_l[i] = ut_r[i] = 0;                      /* (the inserts' tails on silence) */
    }
    for (s = 0; s < INS_N; s++)
        ut_ins(ut.slot[s], on && (UT_OK >> ut.slot[s] & 1u) ? ut.amt[s] : 0, ut_l, ut_r, n);
    m = (FXT_BIT(FXT_DIST) | FXT_BIT(FXT_FILT) | FXT_BIT(FXT_DYN) | FXT_BIT(FXT_DUST)
#if INS_FX
         | ifx_awake[IFX_AW_UT]
#endif
        ) & UT_OK & ~(FXT_BIT(ut.slot[0]) | FXT_BIT(ut.slot[1]));
    for (t = 0; m; t++, m >>= 1)                        /* (in no slot: at 0, they let go) */
        if (m & 1u)
            ut_ins(t, 0, ut_l, ut_r, n);
    pan_gains(ut.v[UTV_PAN], &gl, &gr);
    to[0] = on && FXS_IN(FXT_CHO) ? ut.v[UTV_CHO] * 258 : 0;
    to[1] = on && FXS_IN(FXT_DLY) ? ut.v[UTV_DLY] * 258 : 0;
    to[2] = on && FXS_IN(FXT_REV) ? ut.v[UTV_REV] * 258 : 0;
    for (i = 0; i < 3u; i++)
        mx = to[i] > mx ? to[i] : mx, mx = ut_snd[i] > mx ? ut_snd[i] : mx;
    xmax = 0x7FFFFFFF / (mx | 1);
    for (i = 0; i < n; i++) {
        int32_t lv = ut_lv + (((lv1 - ut_lv) * (int32_t)i) >> CTL_LOG2), g = ut_g + (((g1 - ut_g) * (int32_t)i) >> CTL_LOG2);
        int32_t xl = clamp(ut_l[i], -200000, 200000), xr = clamp(ut_r[i], -200000, 200000), md;
        if (lv != 4096)
            xl = (xl * lv) >> 12, xr = (xr * lv) >> 12;
        if (g < 32767)
            xl = (xl * (g >> 3)) >> 12, xr = (xr * (g >> 3)) >> 12;
        md = clamp((xl >> 1) + (xr >> 1), -xmax, xmax);
        if (ut_snd[0] | to[0])
            send_c[i] += mulq15(md, ut_snd[0] + (((to[0] - ut_snd[0]) * (int32_t)(i + 1u)) >> CTL_LOG2));
        if (ut_snd[1] | to[1])
            send_d[i] += mulq15(md, ut_snd[1] + (((to[1] - ut_snd[1]) * (int32_t)(i + 1u)) >> CTL_LOG2));
        if (ut_snd[2] | to[2])
            send_r[i] += mulq15(md, ut_snd[2] + (((to[2] - ut_snd[2]) * (int32_t)(i + 1u)) >> CTL_LOG2));
        mix_l[i] += gl == 4096 ? xl : (xl * gl) >> 12;
        mix_r[i] += gr == 4096 ? xr : (xr * gr) >> 12;
        xl = xl < 0 ? -xl : xl, xr = xr < 0 ? -xr : xr;
        pk = xl > pk ? xl : xr > pk ? xr : pk;
    }
    ut_pk = pk;
    ut_g = g1, ut_lv = lv1;
    for (i = 0; i < 3u; i++)
        ut_snd[i] = to[i];
}
#endif
#include "../storage/sd/sd_preview.h"                  /* the SAMPLES list's preview voice, into the mix as the USB input */
static int32_t master_cur = -1;                        /* the volume knob, ramped per sample (no zipper) */
/* The visualiser's tap (ui_vis.c; the Optimist UI's SCOPE and the mixer's master column, op_scope.c): each block's
 * mix, copied whole once a block (a word loop, both sides), as MASTER all the way up: after the buses and the master compressor, before the volume, the limiter and the knee (the
 * UI applies the knee). 1024 frames of each side: 23 ms at 44.1 kHz. In flash: called through FAR from the RAM code.
 * (A reader may see a block half written: a picture, not a measurement.) */
static volatile uint32_t vis_wr;
static __attribute__((noinline)) void vis_tap_block(const int32_t *l, const int32_t *r, uint32_t n)
{
    int32_t (*const v)[VIS_RING] = vis_pcm;
    uint32_t i, w = vis_wr & (VIS_RING - 1u);
#if VIS_LEND
    if (!v) {                                           /* (no ring: the block's peak for the mixer's MASTER meter) */
        int32_t pk = 0;
        for (i = 0; i < n; i++) {
            int32_t a = l[i] < 0 ? -l[i] : l[i];
            pk = a > pk ? a : pk;
        }
        vis_bpk[(w / CTL) % (VIS_RING / CTL)] = pk;
        vis_wr += n;
        return;
    }
#endif
    for (i = 0; i < n; i++) {                           /* (words: libc.c's memcpy goes a byte at a time, 4x the cost) */
        v[0][w + i] = l[i];
        v[1][w + i] = r[i];
    }
    vis_wr += n;
}
/* the SCOPE on the drum track (scope_src SCOPE_DR): the drums add into the mix, so the ring's next block is the mix
 * after them less the mix before them; mark before the drums, take after (mix_block; nothing when not chosen) */
static __attribute__((noinline)) void scope_drums_mark(uint32_t n)
{
    int32_t (*const v)[VIS_RING] = vis_pcm;
    uint32_t i, w = vis_wr & (VIS_RING - 1u);
    if (!v)
        return;
    for (i = 0; i < n; i++) {
        v[0][w + i] = -mix_l[i];
        v[1][w + i] = -mix_r[i];
    }
}
static __attribute__((noinline)) void scope_drums_take(uint32_t n)
{
    int32_t (*const v)[VIS_RING] = vis_pcm;
    uint32_t i, w = vis_wr & (VIS_RING - 1u);
    if (v)
        for (i = 0; i < n; i++) {
            v[0][w + i] += mix_l[i];
            v[1][w + i] += mix_r[i];
        }
    vis_wr += n;
}
#define SCOPE_DRUMS(f) do { if (scope_src == SCOPE_DR) FAR(f)(n); } while (0)
static HOT2 __attribute__((noinline)) void scope_ret_acc(const int32_t *l, const int32_t *r, uint32_t n, int32_t sg)
{
    int32_t (*const v)[VIS_RING] = vis_pcm;
    uint32_t i, w = vis_wr & (VIS_RING - 1u);
    if (!v)
        ;                                               /* (no ring lent: the position alone) */
    else if (sg < 0)                                    /* (the mark: the block before the stage, taken off after it) */
        for (i = 0; i < n; i++)
            v[0][w + i] = -l[i], v[1][w + i] = -r[i];
    else if (sg > 0)
        for (i = 0; i < n; i++)
            v[0][w + i] += l[i], v[1][w + i] += r[i];
    else
        for (i = 0; i < n; i++)
            v[0][w + i] = l[i], v[1][w + i] = r[i];
    if (sg >= 0)
        vis_wr += n;
}
/* the buses, the master chain and the output (mix_block, and dual.c's mix_block_dual) */
/* the returns into the mix (mix_finish; the tests): the sends between them (rs_block: a chain, fx_buses runs every return
 * in their order), else those holding another type (rt_run) first, then the buses */
static inline __attribute__((always_inline)) void rets_mix(uint32_t n)
{
    uint32_t i;
    if (rs_any() | (int32_t)rs_on)
        FAR(rs_block)();                                /* (a send between the returns: a chain, fx_buses runs them all) */
    if (rp_m | rp_lvm)
        FAR(rp_block)(n);                               /* (a return's inserts: the bus lines that take them, their PREs) */
    if (!rs_on && (fxs_rty[0] != FXT_NONE || fxs_rty[1] != FXT_NONE || fxs_rty[2] != FXT_NONE || rt_tail[0] | rt_tail[1] | rt_tail[2]))
        rt_run(n);                                      /* the returns holding another type (above): first, their sends */
    if (fx_buses(send_c, send_d, send_r, wet_l, wet_r, n)) {  /* (0: every bus idle, nothing to add) */
        BENCH_SIG(6, wet_l, n);
        for (i = 0; i < n; i++) {
            mix_l[i] += wet_l[i];
            mix_r[i] += wet_r[i];
        }
    }
}
/* the metronome click, its own fixed voice whatever kit is loaded (the user, 2026-10-31: "when i use the kit kawa, the click
 * sound changes to something strange"; it used the kit's wood blocks 76 / 77): a triangle
 * blip at 1.5 kHz, the bar's first beat (77) at 2 kHz, falling about 25 dB in 10 ms, into the mix before the master */
static struct { uint32_t ph, inc; int32_t a; } clk_v;
static void click_note(uint32_t note, uint32_t vel)
{
    clk_v.ph = 0;
    clk_v.inc = (uint32_t)(4294967296.0 * (note == 77u ? 2000.0 : 1500.0) / FS);
    clk_v.a = (int32_t)(vel > 127u ? 127u : vel) * 22;   /* (velocities 30 / 18: peak 660 / 396, 12 dB under the old wood block at 120 / 72) */
}
static HOT void click_mix(uint32_t n)
{
    uint32_t i;
    for (i = 0; i < n && clk_v.a > 16; i++) {
        int32_t t = (int32_t)(clk_v.ph >> 16) - 32768, s;   /* (a ramp -32768..32767 -> a triangle) */
        s = ((t < 0 ? -t : t) * 2 - 32768) * clk_v.a >> 15;
        mix_l[i] += s, mix_r[i] += s;
        clk_v.ph += clk_v.inc;
        clk_v.a -= (clk_v.a >> 7) | 1;                   /* (at least 1: under 128 a >> 7 is 0 and the blip rang on for good, a
                                                         * 1.5 / 2 kHz tone at -47 dB after the first click: the soak's tail, 2026-11-03) */
    }
}
static inline __attribute__((always_inline)) void mix_finish(int32_t *out, uint32_t n)
{
    int32_t m0, m1;
    BENCH_SIG(4, mix_l, n);
    BENCH_SIG(5, send_r, n);
    rets_mix(n);
    BPT(BPT_RETS);
    click_mix(n);                                       /* (the click: before the master, as the rest of the mix) */
    if (FELUCCA_FX_PUNCH)
        punch_process(mix_l, mix_r, n);
    mst_run(mix_l, mix_r, n);                           /* the master's insert slots (above) */
    BPT(BPT_MST);
    if (!scope_src)                                     /* the SCOPE on the master, the mixer's master column */
        FAR(vis_tap_block)(mix_l, mix_r, n);
#if FELUCCA_USB_AUDIO
    if (ua_mst_live)                                    /* USB's MASTER: the output stage at full volume, never the */
        ua_mst_out(mix_l, mix_r, n);                    /* knob's level (above) */
    else
        ua_mo_on = 0;
#endif
    m0 = master_cur < 0 ? (int32_t)song.master_q12 : master_cur;   /* MASTER glides (~10 ms; X0X 0.10.1) */
    m1 = glide_next(m0, (int32_t)song.master_q12);
    master_cur = m1;
#if OC_REC
    if (oc_rec)                                         /* the card records while the codec's output is corrected: its */
        FAR(sd_mst_out)(mix_l, mix_r, n, m0, m1);       /* own plain stage (above, outcorr.c) */
    else
        sd_mo_on = 0;
#endif
#if FELUCCA_MASTER_COMP
    if (mlim.on) {                                      /* LIMIT > CEIL: the volume, master_pre, the lookahead brickwall */
        mlim_block(&mlim, &mo, mix_l, mix_r, out, n, m0, m1, 1u);   /* instead of the limiter and the knee (master_comp.c) */
        BPT(BPT_OUT);
        return;
    }
#endif
    mout_block(&mo, mix_l, mix_r, out, n, m0, m1, 1u);  /* the volume, the limiter and the knee (above) */
    BPT(BPT_OUT);
}

#if FELUCCA_BENCH
static void bench_block(void);                          /* bench.c */
#define BENCH_BLOCK() FAR(bench_block)()               /* (bench.c: XIP) */
#else
#define BENCH_BLOCK() ((void)0)
#endif
#if FELUCCA_USB_AUDIO
/* the USB stems, cleared for the block's parts to write (and the drums to add into). Nobody takes them
 * (FELUCCA_SKIP, track_capture_on 0): cleared one block in 64 only, so the drum stem's sum stays bounded */
AINL void capture_clear(uint32_t n)
{
    static uint8_t tick;
    uint32_t i;
    if (!FELUCCA_SKIP || track_capture_on || !(++tick & 63u))
        for (i = 0; i < n * NTRK; i++)
            track_capture[i] = 0;
    dlt_block(track_capture_on, n);                     /* the lane / drum bus taps a channel takes (ua_tap.h) */
    ua_ret_block(track_capture_on, fxs_line + 1, fxs_lnl, n);   /* the returns' (RET A B C: their lines) */
}
#endif
#if !DUAL_RENDER                                       /* (dual.c: mix_block_dual) */
static HOT void mix_block(int32_t *out, uint32_t n)
{
    uint32_t i;
#if FELUCCA_USB_AUDIO
    capture_clear(n);
#endif
    for (i = 0; i < n; i++)
        send_c[i] = send_d[i] = send_r[i] = mix_l[i] = mix_r[i] = 0;
    {
        uint32_t sq = lfo_seq_any() ? FAR(lfo_seq_in)() : 0u;   /* (the modulators on what the sequencer reads) */
        FAR(events_block)(n);                           /* (the sequencer stays in XIP) */
        if (sq)
            FAR(lfo_seq_out)();
    }
    BENCH_BLOCK();
#if FELUCCA_MACROS
    FAR(mac_pre)();                                     /* the macros' values in (macro.c, XIP) */
#endif
    if (FELUCCA_FX_DUCK)
        duck_block(n * (uint32_t)song.g[G_BPM]);
#if FELUCCA_DRUMS
    drums.a0 = TDRUM->att;                              /* the drums first, alone on the bus (the sums come out the */
    drums.a1 = 32767 - gain_next(TDRUM);                /* same in either order): the drum track's mute / solo fade, */
    SCOPE_DRUMS(scope_drums_mark);                      /* (the SCOPE on the drums: their part of the mix) */
    slicer_drums(mix_l, mix_r, send_r, n);              /* drums_render through the SLICER when on, */
    dbus_run(n);                                        /* its two insert slots and its own sends (above) */
    SCOPE_DRUMS(scope_drums_take);
#endif
    {
        uint32_t sw = pold_any() ? FAR(pold_in)() : 0u; /* (SLOOP 2.6) the parts fading out after a sound load: this */
        for (i = 0; i < NPART; i++)                     /* block with their old sound (voice.c sound_change) */
            mix_part(&trk[i], n);
        if (sw)
            FAR(pold_out)(sw);                          /* (and the new one back) */
    }
#if FELUCCA_USB_AUDIO
    ut_mix(n);                                          /* the USB input, a track (above) */
#endif
#if FELUCCA_SD_STREAM && FELUCCA_SD_UI
    sst_pv_mix(n);
#endif
    mix_finish(out, n);
#if FELUCCA_MACROS
    FAR(mac_post)();                                    /* the authored values back */
#endif
}
#endif
