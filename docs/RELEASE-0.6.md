# Optimist 0.6

## New

- **More Launchpads**: the Mini MK3 works like the X (its pads play at the track's VEL). The Pro (first one) and the old red / green ones (first, S, Mini) should work, not tried yet. Not the MK2.
- **Launchpad and Digitone II together** (builder item LAUNCHPAD_DN2): both on one hub; the Launchpad plays the FM-1, the Digitone gets its MIDI out, clock and start / stop. The Digitone runs [dn2-wishes](https://w0ts.github.io/dn2-wishes/controller.html).
- **SYSTEM > WI-FI, JANK and USB ETH**: three settings, each with its own switch; USB ETH runs whatever the Wi-Fi does. In the web editor too.
- **Wi-Fi remote** (builder item WIFI_REMOTE, for tests): the editor's SysEx over the network while the USB port is a host.
- **Builder**: a Download button for a finished cloud build.
- **Installer**: saves the package when it has to go through M-Flasher.

## Fixed

- Wi-Fi no longer stays on "getting an ip...": it asks again every 10 s.
- The Wi-Fi modes are OFF, MAN, AUTO, AP MAN, AP AUTO again.
- A jank next to a router no longer leaks to the computer as multicast.
- The builder starts from the newest release, not the last published one.

## Before installing

Same as 0.5: a package with a different memory layout than the one installed **erases** the projects in flash, autosave A and the FM6 voices. **Back up in the web editor first.**
