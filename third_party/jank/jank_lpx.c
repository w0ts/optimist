/* SPDX-License-Identifier: GPL-3.0-only */
/* Novation RGB Launchpads in Programmer mode (jank_lpx.h). */
#include "jank_lpx.h"
#include "jank_lpstr.h"

#define CIN_NOTE_ON 0x9u
#define CIN_CC 0xBu
#define CIN_SYSEX_CONT 0x4u            /* a SysEx packet carrying three bytes, more to come; 5 / 6 / 7 end with 1 / 2 / 3 */
#define CIN_SYSEX_END3 0x7u
#define UNKNOWN 0xFFu                  /* a light the Launchpad may show anything on */

/* X and Mini MK3: Programmer mode (0Eh 1); then what Launchpad 95 sends (Launchpad.py handle_sysex), without which the X takes the mode and every
 * light message and shows nothing (measured 2026-11-24): LED feedback internal off, external on (0Ah 0 1), sleep off (09h 1) */
static const uint8_t PROG[] = {2, 0x0E, 0x01, 0}, PROG_SETUP[] = {3, 0x0A, 0x00, 0x01, 2, 0x09, 0x01, 0}, PROG_QUERY[] = {1, 0x0E, 0};

#define X_MODEL {"Launchpad X", NULL, 0x0C, 1, 1, 91, 0, 1, 0, 1, 0x0E, 1, PROG, PROG_SETUP, PROG_QUERY}
#if JLX_ONLY_X
const struct jlx_model jlx_models[JLX_MODELS] = {X_MODEL};
static const struct jlx_model *const ONLY_X = &jlx_models[0];
#define LPX_MODEL(m) ((void)(m), ONLY_X)                       /* the X alone (jank_lpunit.h): every model field a constant, the other models' paths compiled away */
#else
/* MK2: Session layout (22h 0), the numbers above; it answers nothing */
static const uint8_t MK2_START[] = {2, 0x22, 0x00, 0};
/* Pro: Standalone mode (21h 1), Programmer layout (2Ch 3), then which layout is it in (2Fh: it answers 2Fh <layout>) */
static const uint8_t PRO_START[] = {2, 0x21, 0x01, 2, 0x2C, 0x03, 1, 0x2F, 0}, PRO_QUERY[] = {1, 0x2F, 0};
/* The old Launchpads (the first one, S, Mini): no SysEx at all (dev 0: the lists hold plain 3-byte messages). CC 0 0 resets, CC 0 28h turns flashing on. Each light is red 0..3 and
 * green 0..3 (no blue); the palette index is turned into those by LEG_PAL, 4 bits an index (green << 2 | red), two to a byte. Their numbers: a pad 16 x row (0 = top) + column,
 * a scene button the same with column 8, the top buttons CC 104..111. A light is 16 x green + red + 12 (static; 8 flashes: the colour and off, 0 off), always channel 1. */
static const uint8_t LEG_START[] = {3, 0xB0, 0x00, 0x00, 3, 0xB0, 0x00, 0x28, 0};
static const uint8_t LEG_PAL[64] = {
    0x50, 0xFA, 0x33, 0x12, 0x77, 0x16, 0xFF, 0x5A, 0xEE, 0x59, 0xCC, 0x48, 0xCC, 0x48, 0xCC, 0x48,
    0xCC, 0x48, 0xEE, 0x59, 0xEE, 0x59, 0xEE, 0x59, 0xBB, 0x56, 0xBB, 0x56, 0x77, 0x16, 0x63, 0x56,
    0x84, 0xE9, 0xE5, 0x5A, 0xE3, 0xEE, 0xC8, 0xEE, 0xBE, 0x16, 0xE3, 0xCE, 0xCC, 0xEC, 0xE9, 0x7B,
    0xA7, 0x6E, 0x41, 0x54, 0x15, 0x32, 0xF7, 0xEE, 0xE5, 0xEC, 0x5B, 0xFA, 0x12, 0x4C, 0x5A, 0x16,
};
const struct jlx_model jlx_models[JLX_MODELS] = {
    X_MODEL,
    {"Launchpad Mini MK3", NULL, 0x0D, 1, 0, 91, 0, 1, 0, 0, 0x0E, 1, PROG, PROG_SETUP, PROG_QUERY},
    {"Launchpad MK2", NULL, 0x18, 0, 0, 104, 1, 0, 0, 0, 0, 0, MK2_START, NULL, NULL},
    {"Launchpad Pro", "MK3", 0x10, 1, 1, 91, 0, 1, 1, 1, 0x2F, 3, PRO_START, NULL, PRO_QUERY},
    {"Launchpad", NULL, 0, 0, 0, 104, 1, 0, 0, 0, 0, 0, LEG_START, NULL, NULL},   /* "Launchpad", "Launchpad S", "Launchpad Mini": jlx_model_find */
};
#define LPX_MODEL(m) (m)
#endif
#define LEGACY(m) (!JLX_ONLY_X && !LPX_MODEL(m)->dev)

int jlx_has(const char *s, const char *part)
{
    for (;; s++) {
        size_t i = 0;
        while (part[i] && s[i] == part[i])
            i++;
        if (!part[i])
            return 1;
        if (!*s)
            return 0;
    }
}

/* the old Launchpads' names, whole: "Launchpad", "Launchpad S", "Launchpad Mini", each maybe followed by " MIDI ..." (not "Launchpad Mini MK3", "Launchpad Pro MK3") */
static int legacy_name(const char *p)
{
    static const char NAME[] = "Launchpad", S[] = " S", MINI[] = " Mini", MIDI[] = " MIDI";
    size_t n = 0;
    while (NAME[n] && p[n] == NAME[n])
        n++;
    if (NAME[n])
        return 0;
    p += n;
    n = 0;
    while (S[n] && p[n] == S[n])
        n++;
    if (S[n]) {
        for (n = 0; MINI[n] && p[n] == MINI[n];)
            n++;
        n = MINI[n] ? 0u : n;
    }
    p += n;
    for (n = 0; MIDI[n] && p[n] == MIDI[n];)
        n++;
    return !*p || !MIDI[n];
}

const struct jlx_model *jlx_model_find(const char *product)
{
    for (size_t i = 0; product && i < JLX_MODELS; i++) {
        const struct jlx_model *m = &jlx_models[i];
        if (m->dev ? jlx_has(product, m->name) && !(m->not_name && jlx_has(product, m->not_name)) : legacy_name(product))
            return m;
    }
    return NULL;
}

/* one SysEx, F0 00 20 29 02 <dev> body F7, as packets: 3 bytes each, the last one's code says how many it carries */
static size_t sysex(const struct jlx_model *m, const uint8_t *body, size_t len, uint8_t *out)
{
    uint8_t sx[16] = {0xF0, 0x00, 0x20, 0x29, 0x02, LPX_MODEL(m)->dev};
    size_t n = 6u + len + 1u, w = 0;
    if (LEGACY(m)) {                   /* a plain message (CC 0 ...), whole in one packet */
        if (out) {
            out[0] = (uint8_t)((LPX_MODEL(m)->sx_cable << 4) | (body[0] >> 4));
            memcpy(out + 1, body, 3);
        }
        return 4u;
    }
    memcpy(sx + 6, body, len);
    sx[n - 1u] = 0xF7;
    for (size_t k = 0; k < n; k += 3u, w += 4u) {
        size_t left = n - k < 3u ? n - k : 3u;
        if (!out)
            continue;
        out[w] = (uint8_t)((LPX_MODEL(m)->sx_cable << 4) | (n - k > 3u ? CIN_SYSEX_CONT : 4u + left));
        for (size_t b = 0; b < 3u; b++)
            out[w + 1u + b] = b < left ? sx[k + b] : 0u;
    }
    return w;
}

size_t jlx_sysex(const struct jlx_model *m, const uint8_t *list, uint8_t *out)
{
    size_t w = 0;
    for (; list && *list; list += 1u + *list)
        w += sysex(m, list + 1, *list, out ? out + w : NULL);
    return w;
}

int jlx_programmer_ack(const struct jlx_model *m, const uint8_t pkt[4], int *mode)
{
    if (!LPX_MODEL(m)->ack || (pkt[0] & 0x0Fu) != CIN_SYSEX_END3 || pkt[1] != LPX_MODEL(m)->ack || pkt[3] != 0xF7)
        return 0;
    if (mode)
        *mode = pkt[2] == LPX_MODEL(m)->ack_on;
    return 1;
}

uint8_t jlx_number(const struct jlx_model *m, uint32_t i)
{
    if (LEGACY(m)) {
        if (i < JLX_TOP0)
            return (uint8_t)(16u * (7u - i / 8u) + i % 8u);
        return (uint8_t)(i < JLX_SIDE0 ? 104u + (i - JLX_TOP0) : i < JLX_LOGO ? 8u + 16u * (i - JLX_SIDE0) : 127u);   /* (no logo: a number nothing uses) */
    }
    if (i < JLX_TOP0)
        return (uint8_t)(10u * (i / 8u + 1u) + i % 8u + 1u);
    if (i < JLX_SIDE0)
        return (uint8_t)(LPX_MODEL(m)->top + (i - JLX_TOP0));
    if (i < JLX_LOGO)
        return (uint8_t)(89u - 10u * (i - JLX_SIDE0));
    return 99u;
}

int jlx_decode(const struct jlx_model *m, const uint8_t msg[3], struct jlx_ev *ev)
{
    uint8_t kind = (uint8_t)(msg[0] & 0xF0u), n = msg[1], row = (uint8_t)(n / 10u - 1u), col = (uint8_t)(n % 10u - 1u);   /* 0-based; 255 for a 0 */
    int note = kind == 0x80u || kind == 0x90u;
    memset(ev, 0, sizeof *ev);
    if (!note && kind != 0xB0u)
        return 0;
    ev->value = kind == 0x80u ? 0u : msg[2];
    if (LEGACY(m)) {                   /* the old ones: note 16 x row (0 = top) + column, column 8 the scene buttons, CC 104..111 the top */
        row = n >> 4;
        col = n & 15u;
        if (note && row < 8u && col < 8u)
            ev->kind = JLX_PAD, ev->row = (uint8_t)(7u - row), ev->col = col;
        else if (note && row < 8u && col == 8u)
            ev->kind = JLX_SIDE, ev->idx = row;
        else if (!note && (uint8_t)(n - 104u) < 8u)
            ev->kind = JLX_TOP, ev->idx = (uint8_t)(n - 104u);
        else
            return 0;
        return 1;
    }
    if (row < 8u && col < 8u && note) {
        ev->kind = JLX_PAD;
        ev->row = row;
        ev->col = col;
    } else if (row < 8u && col == 8u) {   /* a CC, or the MK2's Note */
        ev->kind = JLX_SIDE;
        ev->idx = (uint8_t)(7u - row);
    } else if (!note && (uint8_t)(n - 91u) < 8u) {
        ev->kind = JLX_TOP;
        ev->idx = (uint8_t)(n - 91u);
    } else if (!JLX_ONLY_X && !note && (uint8_t)(n - 104u) < 8u) {   /* the MK2's */
        ev->kind = JLX_TOP;
        ev->idx = (uint8_t)(n - 104u);
    } else {
        return 0;
    }
    return 1;
}

void jlx_forget(struct jlx_frame *shown)
{
    memset(shown, UNKNOWN, sizeof *shown);
}

static int same(const struct jlx_led *a, const struct jlx_led *b)
{
    return a->mode == b->mode && a->color == b->color && (a->mode != JLX_FLASH || a->alt == b->alt);
}

/* one colour message: channel 1 static, 2 flashing, 3 pulsing; a Note On for a pad (and the MK2's side buttons), else a Control Change */
static uint8_t *put(const struct jlx_model *m, uint8_t *out, uint32_t i, uint8_t channel, uint8_t color)
{
    int note = i < JLX_TOP0 || (LPX_MODEL(m)->side_note && i >= JLX_SIDE0 && i < JLX_LOGO);
    *out++ = (uint8_t)((LPX_MODEL(m)->cable << 4) | (note ? CIN_NOTE_ON : CIN_CC));
    *out++ = (uint8_t)((note ? 0x90u : 0xB0u) | channel);
    *out++ = jlx_number(m, i);
    *out++ = color;
    return out;
}

/* the packets of light w at i: by SysEx (the Pro), A static then 23h (flash to B) or off then 28h (pulse, from dark as the others do) */
static size_t light(const struct jlx_model *m, uint32_t i, const struct jlx_led *w, uint8_t *out)
{
    uint8_t *p = out;
#if !JLX_ONLY_X                        /* (LEG_PAL exists only with the other models) */
    if (LEGACY(m)) {                   /* red and green only; a flash is the colour and off, a pulse is a static light */
        uint8_t c = w->mode == JLX_FLASH && !w->color ? w->alt : w->color, g = (uint8_t)(LEG_PAL[(c & 127u) >> 1] >> (c & 1u ? 4 : 0));
        return (size_t)(put(m, p, i, 0, (uint8_t)(c ? 16u * (g >> 2 & 3u) + (g & 3u) + (w->mode == JLX_FLASH ? 8u : 12u) : 12u)) - out);
    }
#endif
    if (w->mode == JLX_STATIC) {
        p = put(m, p, i, 0, w->color);
    } else if (LPX_MODEL(m)->sysex_flash) {
        const uint8_t body[3] = {(uint8_t)(w->mode == JLX_FLASH ? 0x23u : 0x28u), jlx_number(m, i), w->color};
        p = put(m, p, i, 0, w->mode == JLX_FLASH ? w->alt : 0u);
        p += sysex(m, body, sizeof body, p);
    } else if (w->mode == JLX_FLASH) {
        p = put(m, put(m, p, i, 0, w->alt), i, 1, w->color);
    } else {
        p = put(m, p, i, 2, w->color);
    }
    return (size_t)(p - out);
}

size_t jlx_diff(const struct jlx_model *m, struct jlx_frame *shown, const struct jlx_frame *want, uint8_t *out, size_t max_packets)
{
    uint8_t one[4 * JLX_LIGHT_MAX];
    size_t n = 0;
    for (uint32_t i = 0; i < JLX_LEDS; i++) {
        const struct jlx_led *w = &want->led[i];
        size_t need;
        if (same(&shown->led[i], w) || (i == JLX_LOGO && !LPX_MODEL(m)->logo))
            continue;
        need = light(m, i, w, one) / 4u;
        if (n + need > max_packets)    /* in order: a later light does not jump over one that waits for room */
            break;
        memcpy(out + 4u * n, one, 4u * need);
        n += need;
        shown->led[i] = *w;
    }
    return n;
}
