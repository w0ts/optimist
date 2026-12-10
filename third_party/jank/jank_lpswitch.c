/* SPDX-License-Identifier: GPL-3.0-only */
/* One Launchpad, two units (jank_lpswitch.h). */
#include "jank_lpswitch.h"
#include "jank_lpapp_int.h"                /* (jlapp_say) */

#define SCENE_UNIT0 0u                 /* the scene buttons, top (scene 1) = 0 */
#define SCENE_UNIT1 1u

void jlsw_init(struct jlsw *s, struct jlapp *u0, const char *name0, struct jlapp *u1, const char *name1)
{
    *s = (struct jlsw){{u0, u1}, {name0, name1}, {1, 0}, 0, 0, 0, 0, 0, 0, 0, 0};
}

struct jlapp *jlsw_active(const struct jlsw *s) { return s->unit[s->active]; }

static int both(const struct jlsw *s) { return s->attached[0] && s->attached[1]; }

int jlsw_take_repaint(struct jlsw *s)
{
    int r = s->repaint;
    s->repaint = 0;
    return r;
}

/* the unit in use becomes `to`: the old one lets go of everything (its acts in out), the new one says its name */
static size_t switch_to(struct jlsw *s, uint8_t to, struct jlapp_act *out, size_t max, uint8_t *unit_out)
{
    struct jlapp *old = jlsw_active(s);
    size_t n;
    jlapp_session_cancel(old);
    n = jlapp_release_acts(old, out, max);
    jlmx_stop_slides(&old->mix);
    *unit_out = s->active;
    s->active = to;
    s->repaint = 1;
    jlapp_say(s->unit[to], "%s", s->name[to]);
    return n;
}

size_t jlsw_set_attached(struct jlsw *s, unsigned unit, int present, struct jlapp_act *out, size_t max, uint8_t *unit_out)
{
    *unit_out = s->active;
    if (unit >= JLSW_UNITS)
        return 0;
    s->attached[unit] = present != 0;
    if (present || unit != s->active || !s->attached[1u - unit])
        return 0;
    return switch_to(s, (uint8_t)(1u - unit), out, max, unit_out);
}

/* a button's press goes to the unit in use and is remembered; its release goes where its press went */
static uint8_t button_unit(struct jlsw *s, uint8_t *down, uint8_t *owner, uint8_t idx, int pressed)
{
    uint8_t bit = (uint8_t)(1u << idx);
    if (pressed) {
        *down |= bit;
        *owner = (uint8_t)(s->active ? *owner | bit : *owner & ~bit);
        return s->active;
    }
    if (!(*down & bit))
        return s->active;
    *down &= (uint8_t)~bit;
    return (*owner & bit) ? 1u : 0u;
}

/* Session held + scene 1 or 2: the gesture (eaten). The unit that has Session's press opens nothing at its release */
static size_t gesture(struct jlsw *s, uint8_t to, struct jlapp_act *out, size_t max, uint8_t *unit_out)
{
    if (!s->attached[to])
        return 0;                      /* (dark: does nothing) */
    jlapp_session_cancel(s->unit[(s->top_owner >> BUTTON_SESSION_IDX) & 1u]);
    if (to == s->active) {
        jlapp_say(s->unit[to], "%s", s->name[to]);
        return 0;
    }
    return switch_to(s, to, out, max, unit_out);
}

size_t jlsw_on_lpx(struct jlsw *s, const struct jlx_ev *ev, struct jlapp_act *out, size_t max, uint8_t *unit_out)
{
    uint8_t u = s->active;
    *unit_out = u;
    if (ev->kind == JLX_TOP && ev->idx < 8u) {
        if (ev->idx == BUTTON_SESSION_IDX)
            s->sess_held = ev->value != 0;
        u = button_unit(s, &s->top_down, &s->top_owner, ev->idx, ev->value != 0);
    } else if (ev->kind == JLX_SIDE && ev->idx < 8u) {
        uint8_t bit = (uint8_t)(1u << ev->idx);
        if (!ev->value && (s->side_eaten & bit)) {
            s->side_eaten &= (uint8_t)~bit;
            return 0;
        }
        if (ev->value && s->sess_held && both(s) && (ev->idx == SCENE_UNIT0 || ev->idx == SCENE_UNIT1)) {
            s->side_eaten |= bit;
            return gesture(s, ev->idx, out, max, unit_out);
        }
        u = button_unit(s, &s->side_down, &s->side_owner, ev->idx, ev->value != 0);
    }
    *unit_out = u;
    return jlapp_on_lpx_acts(s->unit[u], ev, out, max);
}

void jlsw_frame(const struct jlsw *s, struct jlx_frame *f)
{
    jlapp_frame(jlsw_active(s), f);
    if (!s->sess_held || !both(s))
        return;
    for (unsigned i = 0; i < 8u; i++)          /* (only the two scenes that do something lit: 3-8 dark, the User 2026-12-05) */
        f->led[JLX_SIDE0 + i] = (struct jlx_led){0, 0, JLX_STATIC};
    f->led[JLX_SIDE0 + SCENE_UNIT0] = (struct jlx_led){JLSW_COLOR_UNIT0, 0, JLX_STATIC};
    f->led[JLX_SIDE0 + SCENE_UNIT1] = (struct jlx_led){JLSW_COLOR_UNIT1, 0, JLX_STATIC};
}
