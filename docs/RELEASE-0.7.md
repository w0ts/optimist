# Optimist 0.7

## New

- **Four stereo tracks into the computer**, made for the Fades DJ app: 8 USB audio channels. The computer picks what each pair carries, the FM-1 follows its clock, and the open project can be kept and put back. Builder items, off by default, experimental: USB_AUDIO_8, USB_AUDIO_PC and PROJECT_PC (with BACKUP).
- **Wi-Fi remote** (builder item WIFI_REMOTE): works with USB plugged in too. SAVE on SYSTEM > WI-FI lets a device in.
- **Launchpad with a Digitone II**: scene 7 held + a track pad cues the Digitone's tracks, several at once. In Note mode, pads 1-8 trigger and 9-16 select. New track pad colours.

## Changed

- The compiler is pi32v2-llvm 23.1.8-4: smaller code, miscompile fixes.
- fm1-base's latest.

## Fixed

- USB audio no longer drops out for about 50 ms when the FM-1 saves while playing (LIVE_SAVE).
- Wi-Fi gets its address from slow routers (a Freebox) at once, not after minutes.
- Wi-Fi joins faster, also among many networks. AUTO moves on when the network used last is gone.
- JANK and Link: a jank on a router joins the FM-1s, and a tempo turned on one FM-1 no longer jumps back.
- A USB recording stayed silent when the project left no memory for it (builds with USB audio and the shared memory). The FM-1 now asks DELAY OFF?, REVERB OFF? or CHORUS OFF? until answered; the effect comes back after the recording.
- The mirrored screen is no longer empty while such a question is up.

## Known

- Wi-Fi and JANK were tested on two FM-1s at home, not in a place with many networks. If yours fails there, tell us.
- With 8 channels, USB MIDI went silent once on one FM-1 while the audio went on (cause not found). Turning the FM-1 off and on brings it back.
- Two FM-1s on one small USB hub: record one at a time. The hub itself can hang, both FM-1s then go silent: replug it.
- A click when the Launchpad switches between the FM-1 and the Digitone.

## Before installing

Same as 0.6: a package with a different memory layout than the one installed **erases** the projects in flash, autosave A and the FM6 voices. **Back up in the web editor first.**
