# Installer: first install from the original firmware (2026-12-30)

## What happened

People with the original M-VAVE firmware couldn't install LOOP.Y Flow from the web installer. In the Loopy Pro
group (December 30), a user on a MacBook with Chrome got to the Install step and stopped at 0% with:

> Cannot verify existing sample-slot information. Nothing was installed. Reconnect, check your backup and retry
> before flashing.

Unplugging, update mode and trying again didn't help. M-Flasher worked.

## Why

Before it writes anything, the installer asks the keyboard for its sample slots (slot command 15, SMP_INFO), so it
can save samples that the new firmware wouldn't keep (`installKeepingSlots` in `web/x0x_breaks.js`). M-VAVE's
original firmware has no sample slots and never answers. The October 24 guard
(`installer-slot-prewrite-20261024.md`) let only one original firmware through without an answer: the Pro's
`SMK-37 Pro_016`. Every other original firmware, the Elite's included, stopped at that check.

## The change

When the keyboard's firmware version is below 900 and it simply doesn't answer slot command 15 (the exact timeout
"The keyboard did not answer (slot command 15)."), the install goes ahead. This covers the original firmware of
both models. DnBOX, X0X and LOOP.Y Flow report 900 and up (`SMK-37 Elite_900`, `SMK-37 Pro_9001050`), and they
still have to answer.

The install still stops in all of these cases:

- a corrupt or incomplete reply;
- a lost USB connection;
- a 900+ firmware that doesn't answer;
- an identity without a version.

A firmware that doesn't answer slot command 15 has no samples that this installer could read or save. M-Flasher
installs over it the same way, without a backup.

## Checks

- `web/test_install_nightly_slot_prewrite.mjs`: the case that used to stop ("unclassified 017 no reply") now goes
  ahead. New cases:
  - goes ahead: an original Elite (`SMK-37 Elite_015`) that doesn't answer;
  - stops: an original Elite with a damaged reply, or with a bad extension;
  - stops: an original Elite with a lost USB connection;
  - stops: LOOP.Y Flow (`SMK-37 Elite_900`) and X0X (`SMK-37 Elite_9000702`) that don't answer;
  - stops: an identity without a version.

  57/57 and 119/119 pass.
- Every `web/test_install*.mjs` and `web/test_breaks.mjs` passes, except `test_install_local_file.mjs`. That test
  fails the same way without this change: `t is not defined` in its own sandbox.
- The site rebuilt from source gives the same `install/index.html` as the published one. The only difference is
  the spacing of the catalog JSON, as before.
- No keyboard with the original firmware was available to test on. The real check is the next user who installs
  from the original firmware.
