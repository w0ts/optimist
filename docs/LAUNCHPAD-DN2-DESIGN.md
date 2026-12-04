# One Launchpad for the FM-1 and the Digitone II (design, 2026-12-04)

Design, with probe 1 built (below). The User, 2026-12-04: the FM-1 hosts a Launchpad X and a Digitone II on one powered hub; the Launchpad
plays either; the DN2 side works as jank's does (live control, the transport rule, a start that waits for the Link bar). USB audio
from the FM-1 into the DN2 is stage 2. The User's go, 2026-12-04: "all of it" (both stages).

Marks: **[D]** read in a file this session, **[I]** inferred, **[O]** open.

## The switch (the User's ruling)

- **Hold Session, press scene 1: the FM-1. Hold Session, press scene 2: the Digitone.** While Session is held, scene 1 is lit
  **49** and scene 2 **36**: the User's "7.2" and "5.5", read as row 7 column 2 and row 5 column 5 of the Session colour chart
  (index = (row - 1) x 8 + column - 1, as "volume 25 (row 4 col 2)" in jank's docs/launchpad.md; the User confirmed 49 and 36).
  A scene whose unit is not attached stays dark and does nothing.
- A scene press during the hold cancels Session's own two meanings: the release does not open the Session page, and the
  colour chart (held 1 s) does not open [I: jank_lpapp.c's `sess_down` path takes a flag].
- On a switch: every note the Launchpad holds ends on the unit it started on; the message says FM-1 / DIGITONE (FM-1 screen);
  the lights are drawn again from the new unit.
- Only one unit attached: no switch needed; the Launchpad drives that one (today's behaviour on both sides).

## Stage 1: control (no audio)

1. **fm1-base `bsp/chip/usb_host.c`, topic branch `topic/host-two-devices`.** Today one MIDI device at a time [D: docs/USB_HOST.md
   "While one device is active, another hub port is not scanned"; one `uh.dev`, one `in_ep`, one raw ring]. Change: up to 2 devices
   behind the hub, each with its address, endpoints and raw ring; TIMER5 polls them in turn, writing FADDR before each
   transaction (USB0 has one FADDR for all endpoints [D: usb_host.c header]). The MIDI output queue goes to the DN2 (clock, Start /
   Stop); the Launchpad keeps its own packet ring (lp_out). Risk [O]: per-device poll rate halves; measure that pads and clock
   stay on time.
2. **jank's core (in jank first, then `tools/sync_jank.sh`).** The Session + scene gesture in `jank_lpapp.c`, behind a "two
   units" flag, so jank alone is unchanged. Optimist then builds jank's DN2 unit (`jank_dn2live.c`, `jank_lptrans.c`, the DN2
   adapter of jank's `usb_lp.c`) next to its own `lp_unit.c`.
3. **Optimist `firmware/src/io/launchpad/`.** Two units; the active one gets the Launchpad's input and draws its lights. Per-unit
   state (mode, page, track) kept across a switch if two `struct jlapp` fit in RAM, else reset on a switch [O: measure
   `sizeof(struct jlapp)`; the platform has ~350 B spare, Optimist's arena is the place].
4. **Transport + Link (jank's rule).** A press of PLAY on either unit, or scene 5, starts both at the next Link bar when there
   are peers; without peers **the FM-1 leads** (the User, 2026-12-04): its tempo, MIDI clock + Start / Stop to the DN2 over the
   host; the DN2's PLAY (live control) starts both from the FM-1.
5. **Builder item `LAUNCHPAD_DN2`** (needs USB_HOST + LAUNCHPAD). Cost measured with measure_costs.py, never guessed; the
   User's profiles are not refitted by Claude.

Needs on the DN2: dn2-wishes' live control with REMOTE CONTROL ON (as for jank).

## Seen the DN2: clock at once (the User, 2026-12-04)

When the DN2 enumerates, the FM-1 sends it MIDI clock (and Start / Stop) with no setting, as jank does; with Link peers the clock
follows Link.

## Stage 2: USB audio both ways (the User, 2026-12-04: "all of it", and the cue test)

Facts from the dn2-wishes session (2026-12-04, their main 0b08c8bb): the DN2 switches itself to its full-speed config under a
full-speed host; **IN 0x83 measured on hardware** with jank (48 kHz, 2 ch, 32 bit, async, 384/392 B a packet); **OUT 0x03 +
feedback 0x82 only in their emulator**: the FM-1 would be its first host (their counters: `usbfs_rec` +0x7C..+0x94). Where OUT
lands: the DN2's SETTINGS > AUDIO ROUTING > USB IN (not traced). **Cue**: live control CUE SET (76: u8 mode 0 off / 1 DIM /
2 BRIGHT, u16 mask, [u8 A, u8 B]); the IN pair then carries the headphone mix (main x (127 - B) / 127 + cued track x B / 127);
A (volume) is only reported, the FM-1 applies it as a gain. LIVE STATUS protocol 16, bytes 125..130. LIVE ON role (cmd 44):
bit 0 note push (Launchpad), bit 1 DAC; with bit 0 the DN2's own cue keys are refused, CUE SET is the way. Parser trap: two
audio-control interfaces (IF0 UAC2, IF3 MIDI): keep the UAC2 one.

**The FM-1's limit [D: fm1_usb.h, usb_host.c]: USB0 has one FADDR for every endpoint** (the per-endpoint TXFUNCADDR exists on
the AC79's high-speed HUSB0 only, JieLi's wl82 cpu.h). Two devices = FADDR switched between transactions, with nothing pending
on the other device. Endpoints: EP1 the Launchpad, EP2 the DN2's MIDI, EP4 the DN2's iso IN + OUT, EP3 its feedback. Iso needs
FADDR = DN2 at every frame start; the Launchpad's bulk then fits in the rest of the frame only if a pending IN can be ended
(bulk NAK limit) [O: measured on the unit only].

**Probe first (cheap, decides the shape):** one test package: (1) Launchpad + DN2 MIDI time-shared; (2) DN2 IN 0x83 into the
FM-1, CUE SET 76 from the FM-1, heard on the FM-1's output; (3) OUT 0x03 from the FM-1 with the Launchpad attached. If (3)
fails, jank's rule: the Launchpad wins, audio only without it.

## Probe 1 (built 2026-12-04, not run on an FM-1 yet)

`worktrees/lpdn2-scratch/optimist-lpdn2-probe1.fwsc`: the dev profile + USB_HOST, LAUNCHPAD, LAUNCHPAD_DN2 (bit 458), FONT_CACHE
small (full went 1.5 KB under the SRAM spare). What it does:

- felucca-bsp `topic/host-two-devices`: two devices behind the hub, turns on one FADDR (UH_TURN_MS 8, bulk NAK limit 2 frames);
  model-tested (`tests/run_usb_host_tests.sh` mode host-two). The configuration buffer went 320 -> 512 B: the DN2's full-speed
  audio config is 328 B (0x148) with its MIDI interface last, and 320 cut its IN endpoint [D: the model reproduced it].
- The DN2 found by its product string ("Digitone"): the screen says DIGITONE ON USB / GONE; it gets the sequencer's MIDI out
  and the clock whatever CLOCK OUT says. The Launchpad plays the FM-1 as before.
- Every 10 s while both are on the hub, a line `LS<stuck> N<naks> DS<stuck> N<naks>`: S counts turns cut because a pending IN
  was not ended by the NAK limit (the AC79 full-speed SIE may not keep it [O]); N the NAK limits that ended an IN.

To read: S stays 0 -> the NAK limit works and the turns are clean; S grows -> the time share leans on cutting requests (lost
input possible), and stage 2's iso cannot share the bus with the Launchpad that way.

## LIVE ON roles (dn2-wishes, 2026-12-04)

The FM-1 sends role 0x02 (DAC) without a Launchpad attached and 0x01 (note push, + 0x04 lppush if wanted) with one; bits 0
and 1 together are refused; LIVE ON 0 turns live control off. CUE SET (76) works under either role.

## Stage 2: the audio routing (the User, 2026-12-04)

"in this mode, fm1 audio should go to usb to dn2. and cue from dn2 should go to fm1 and play on fm1 headphone out. only cue
plays on fm1 headphone out. and no feedback loop !!"

- While the DN2 is on the host: the FM-1's own mix (its engines, the master before the output stage) goes to the DN2's USB
  OUT 0x03; the FM-1's headphone output plays **only** the cue stream that comes back on IN 0x83 (the FM-1's own sound is
  muted there; it is heard only as part of the DN2's mix, if the DN2 routes its USB IN to its main).
- **No loop:** what the FM-1 sends is taken before anything of the cue is added; the cue is never mixed into the send, nor
  into the USB audio of a computer. The DN2's side of the loop (USB IN -> its main -> its USB OUT -> the FM-1's headphones)
  ends at the FM-1's output and goes nowhere else.
- The DN2 in "Overbridge" mode switches itself to USB audio + MIDI under the FM-1 (a full-speed host: dn2-wishes' auto
  switch, seen on the unit 2026-12-04): the 328 B configuration.

## Stage 2 notes

- FM-1 side missing: a host iso IN path (EP4) for 0x83 into the output ring (32-bit -> 16-bit, read at 48/44.1), an iso
  OUT path plus the feedback IN 0x82, and a 44.1 -> 48 kHz resampler that follows the feedback (the existing 160/147 FIR,
  uac_fir.h). The device-mode player (`uac_play`) is gated on the device's own stream (uo.alt, usb.config): the host needs
  its own gate.
