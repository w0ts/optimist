# To do

Open work, most pressing first in each part. Done: delete the line (git keeps it).

## Wi-Fi and JANK

- [ ] **Wi-Fi went deaf after a frame longer than 1,024 B** (JANK did not sync with the Wi-Fi list open). Fixed on `main`:
      on the FM-1 that failed 8 of 8, 1 of 6 before. After the test below, a PR: fm1-base `topic/wifi-large-frames`
      (upstream `main` has the same fault).
- [ ] **A scan left the wrong receive filter in** for JANK. Fixed on `main`; fm1-base `topic/wifi-scan-filter`.
- [ ] **Test the Wi-Fi and JANK fixes in detail**, on both FM-1s with the same build (so far: short tries, no router
      joined): Wi-Fi list open, then JANK on, many tries; beside a joined router; a tempo change on the jank and on the
      other FM-1; while playing, with the SD card and USB audio in use; an hour or more; a busy place (work); joining a
      network and the Wi-Fi remote still work; the 3 KB of RAM.
- [ ] **A jank joined to a router does not join the FM-1s' Link.** Two causes, both fixed: fm1-base `topic/jank-router-unicast`
      (upstream PR #153 open) and `integ/optimist-1227` 2c9fb9cc, 0.7's version; costs-all before Optimist's push:
      1. it cannot acknowledge the group's unicast then, so the FM-1 resent each frame to the limit: now sent group-addressed
         (`jn_mark`). On pink and black since 2026-12-30: 0 failed sends (12 to 18 a second before).
      2. Link's measurement gave up after 6 answers missed in all, not in a row: with 15 % lost it hardly ever joins (`link.c`,
         `link_loss_test.c`). On both FM-1s and Jank_0004 since
         2026-12-30 22:20; the jank's copy is committed (51dc36a, not pushed).
- [ ] **High traffic: drop other networks' frames.** On a busy channel the neighbours' broadcasts fill the radio's queue.
      Fixed on `main`; fm1-base `topic/wifi-busy-network`. It still needs a 1-minute A/B test at work, then a PR.
- [ ] **No address for minutes at a Freebox** (its DHCP answer comes just after the 2 s we wait). Fixed on `main`
      (9 of 9 joins against 3 of 10). More testing, then a PR: fm1-base `topic/dhcp-late-ack`.
- [ ] **A note from USB MIDI hangs, rarely** (2027-01-01, pink): after chords sent during a USB recording while the tempo was
      turned, 1 of 7 runs of 30 chords; a note-off ends it. 0 of 9 without a recording. Cause not known.
- [ ] **Dense USB MIDI can lose notes:** `opt_core_tick` moves every message into Optimist's queue of 64 (`midi_rings.c`) and
      ignores a full one; over 64 within one audio block are dropped. Read in the code, not seen. A fix holds them back in
      fm1-base's queue (the computer then waits), with a time limit so that SysEx never blocks.
- [ ] **USB MIDI goes silent on one FM-1** while USB audio goes on; off and on clears it. Seen on several builds, cause not
      known. Next: install the build with the USB trace on that unit and wait for it.
- [ ] **Turning the tempo cuts card hits short** (SD STREAM's DRY; 2027-01-01, pink, one card drum): two turns 3, 16 s of plain
      playing 1, 16 s of playing and recording 0. Not compared with 0.6.2.
- [ ] **The USB trace (`USB_TRACE`) does not build without BLE:** its `log_dec()` sits inside fm1-base's `FM1B_BLE`.
- [ ] **A click when switching the Launchpad** between the FM-1 and the Digitone II on the USB host: the source is not
      known. Read 2026-12-31: the switch does not touch the audio stream (bsp #57). A guess, not measured: all the
      Launchpad's lights redrawn at once. Next, when both are on an FM-1: listen with everything silent, once switching,
      once only changing the Launchpad's page.
- [ ] **bsp #57 and fm1-base #161 (USB host audio) are still drafts:** later. #57 first, marked ready for review; then
      #161 gets the new bsp and the current main (its red check is openssl in the build image, not our code).
- [ ] **A drive and a MIDI device on the same hub:** waits for the answer on felucca-bsp#56.

## Release 0.7

- [ ] The full tests on `release/0.7`, green GitHub build, tag, check the draft, publish (the User's yes); then tell Fades.
- [ ] After it: the test in a busy place (`docs/0.7-testing.md`, 4).
- [ ] `sd-card-mots`: 8-channel USB audio fails the classic build's checks. Decide before that profile is committed with it.
