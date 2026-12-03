/* SPDX-License-Identifier: GPL-3.0-only */
/* tests/ui_optimist_test.c -DUNET_TEST, SYSTEM > USB ETH (fm1-base's ui/opt_unet.h over the stand-ins in ui_optimist_unet_stubs.h):
 * a page of its own after WI-FI's and JANK's place, two lines: USB ETH (OFF / ON; a knob step or SAVE tapped flips it, SHIFT + the
 * knob sets OFF) and STATE (OFF, WAITING FOR PC, the FM-1's address on the cable; never a Wi-Fi word: the cable runs whatever the Wi-Fi does). The switch
 * is kept (plat_usb_net_set) and the adapter presented or withdrawn with it; the old NETWORK (the settings word's bit 31) reads once
 * as ON, and unet_boot presents what is kept. */
static void unet_tests(void)
{
#ifdef UNET_TEST
    uint32_t sw, st, n;
    cell_t c;
    char nm[16];
    reset_ui();
    ue_sw = ue_presented = ue_ready = ue_wifi_mode = ue_sets = ue_pres_calls = 0;
    ue_addr = 0xA9FE0102u;                               /* 169.254.1.2 */
    sw = line_named(SCR_SYSTEM, "USB ETH");
    st = line_named(SCR_SYSTEM, "STATE");
    check(sw < SCR->rows(), "SYSTEM: a USB ETH line");
    SCR->name(sw, nm);
    check(!strcmp(nm, "USB ETH"), "SYSTEM: the page is USB ETH");
    n = line_named(SCR_SYSTEM, "NETWORK");
    check(n >= SCR->rows(), "SYSTEM: no NETWORK line any more (it is the USB ETH switch)");
    st = sw + 1u;
    SCR->name(st, nm);
    check(!strcmp(nm, "USB ETH") && gl_first(1, st) == sw, "SYSTEM USB ETH: STATE on the same page, after the switch");
    SCR->cell(sw, gl_kn(SCR_SYSTEM, sw), &c);
    check(!strcmp(c.val, "OFF") && c.kind != CK_RO, "SYSTEM USB ETH: OFF by default, a setting");
    SCR->cell(st, gl_kn(SCR_SYSTEM, st), &c);
    check(!strcmp(c.val, "OFF") && c.kind == CK_RO, "SYSTEM USB ETH: STATE OFF, read-only");
    line_named(SCR_SYSTEM, "USB ETH");
    turn(LINE_KNOB(sw), 1);
    SCR->cell(sw, gl_kn(SCR_SYSTEM, sw), &c);
    check(ue_sw == 1 && ue_presented == 1 && !strcmp(c.val, "ON"), "SYSTEM USB ETH: the knob right: ON, kept and the adapter presented");
    SCR->cell(st, gl_kn(SCR_SYSTEM, st), &c);
    check(!strcmp(c.val, "WAITING FOR PC") && c.col != C_OK && c.col != C_WARN, "SYSTEM USB ETH: STATE WAITING FOR PC until the computer's adapter is up");
    ue_ready = 1;
    SCR->cell(st, gl_kn(SCR_SYSTEM, st), &c);
    check(!strcmp(c.val, "169.254.1.2") && c.col == C_OK, "SYSTEM USB ETH: STATE the FM-1's address on the cable, green");
    ue_wifi_mode = WIFI_MODE_AUTO;                      /* (WI-FI ON as a station, joined: the cable is a leg beside the router's: no exclusion) */
    ue_wifi_addr = 0xC0A80132u;
    SCR->cell(st, gl_kn(SCR_SYSTEM, st), &c);
    check(!strcmp(c.val, "169.254.1.2") && c.col == C_OK, "SYSTEM USB ETH: WI-FI ON and joined: the cable's address, green (the three legs)");
    ue_wifi_addr = 0;
    SCR->cell(st, gl_kn(SCR_SYSTEM, st), &c);
    check(!strcmp(c.val, "169.254.1.2") && c.col == C_OK, "SYSTEM USB ETH: WI-FI ON, not joined: the cable's address all the same, green (no Wi-Fi word)");
    ue_wifi_mode = WIFI_MODE_AP;
    SCR->cell(st, gl_kn(SCR_SYSTEM, st), &c);
    check(!strcmp(c.val, "169.254.1.2") && c.col == C_OK, "SYSTEM USB ETH: MODE AP: the cable's address all the same, green");
    ue_wifi_mode = WIFI_MODE_JANK_AUTO;
    SCR->cell(st, gl_kn(SCR_SYSTEM, st), &c);
    check(!strcmp(c.val, "169.254.1.2"), "SYSTEM USB ETH: JANK alone does not stop the cable");
    ue_wifi_mode = WIFI_MODE_OFF;
    turn(LINE_KNOB(sw), 1);
    check(ue_sw == 1, "SYSTEM USB ETH: the knob stops at ON");
    n = (uint32_t)ue_sets;
    tap(B_SAVE);
    SCR->cell(sw, gl_kn(SCR_SYSTEM, sw), &c);
    check(ue_sw == 0 && ue_presented == 0 && (uint32_t)ue_sets == n + 1u && !strcmp(c.val, "OFF") && !strcmp(ui.msg, "USB ETH OFF"),
          "SYSTEM USB ETH: SAVE tapped (on either line) flips it: OFF, the adapter withdrawn, said");
    SCR->cell(st, gl_kn(SCR_SYSTEM, st), &c);
    check(!strcmp(c.val, "OFF"), "SYSTEM USB ETH: STATE OFF again");
    line_named(SCR_SYSTEM, "STATE");
    tap(B_SAVE);
    check(ue_sw == 1 && !strcmp(ui.msg, "USB ETH ON"), "SYSTEM USB ETH: SAVE on the STATE line flips it too");
    turn(LINE_KNOB(sw), OP_RESET);                      /* (OCT- held + the knob: the factory value) */
    check(ue_sw == 0 && ue_presented == 0, "SYSTEM USB ETH: SHIFT + the knob: OFF (factory)");
    /* the three switches are independent: WI-FI ON does not move it, it does not move WI-FI */
    ue_wifi_mode = WIFI_MODE_MAN;
    turn(LINE_KNOB(sw), 1);
    check(ue_sw == 1 && ue_wifi_mode == WIFI_MODE_MAN, "SYSTEM USB ETH: ON beside WI-FI ON: both stay");
    /* the old NETWORK setting (bit 31 of the settings word) reads once as ON and is not written again */
    ue_sw = 0;
    ue_presented = 0;
    unet_keep = 1;
    unet_boot();
    check(ue_sw == 1 && ue_presented == 1 && !unet_keep, "boot: the old NETWORK ON (bit 31) becomes the switch ON, presented");
    ue_sw = 0;
    ue_pres_calls = 0;
    unet_boot();
    check(ue_sw == 0 && ue_presented == 0 && ue_pres_calls == 1, "boot: the switch as kept (OFF): no adapter presented");
    ue_sw = 1;
    unet_boot();
    check(ue_presented == 1, "boot: the switch ON: the adapter presented before USB starts");
    ue_sw = ue_presented = ue_wifi_mode = 0;
#endif
}
