# phoc VT switch patches: keep the compositor alive while a player owns the display

![Cover: compositor on VT7 and player on VT8 sharing one display](docs/cover.png)

Three patches for phoc (the Phosh compositor) and its embedded wlroots 0.19, so that it keeps its screen and does not crash when a fullscreen player takes the display on another virtual console and gives it back.
For any Phosh setup where video bypasses the compositor and goes straight to DRM.
English | [Russian](README.ru.md)

## Warning: read before you start

- **A broken compositor means a black screen.** Set up SSH access before you install, and check that it works.
- Keep the package (or build) you run now, so that you can put it back.
- Rollback on Alpine / postmarketOS, from SSH:

  ```sh
  sudo apk add --allow-untrusted ./phoc-OLD.apk ./phoc-schemas-OLD.apk
  sudo systemctl restart greetd   # or your display manager
  ```

## Tested on exactly one device

Samsung Galaxy Tab 2 10.1 (GT-P5110), OMAP4430, omapdrm, one 1280x800 panel, postmarketOS, armv7, libseat with the logind backend.
phoc package 0.53.0 from the postmarketOS PowerVR packaging (pvrports), built from the 0.52.rc1 release tarball, embedded wlroots 0.19.2. That build also carries PowerVR rendering patches, see [omap4-sgx540-wayland](https://github.com/Minison434/omap4-sgx540-wayland).

**Not tested on ordinary PCs or phones.**

Is the code tied to OMAP? No: the patches contain nothing specific to OMAP or PowerVR. They change generic phoc code and the generic DRM backend of wlroots. Two parts do depend on the KMS interface:

- foreign planes and rotation are reset only in the atomic code path;
- the retry needs the error code, which is recorded only by the atomic interface. With the legacy or libliftoff interface a failed restore recreates the output at once.

The retry was written for the order of events seen with logind. seatd was not tried.

## Symptoms, causes, patches

Log lines are quoted as they appeared, with the time and host name cut off.

| Symptom | Log text | Cause | Patch |
|---|---|---|---|
| phoc dies after switching back, the session drops to the login screen | `Process 1319 (phoc) of user 10000 terminated abnormally with signal 11/SEGV` (top frame: `handle_get_alpha_layer_surface`, `src/layer-shell-effects.c:822`) | an effect was requested for a layer surface that was already closed; NULL dereference | [0001](patches/0001-layer-shell-effects-ignore-closed-layer-surface.patch) |
| the output is removed on every VT switch; slow return, unstable shell | `Selected output LVDS-1 went away` (printed by wayvnc, a client) | wlroots destroys all outputs when the session is paused | [0002](patches/0002-keep-output-on-vt-switch.patch) |
| with 0002, the output is sometimes still recreated on return | `connector LVDS-1: Atomic commit failed: Permission denied` then `Failed to restore output after session resume, recreating it` | EACCES: the first commit comes before DRM master is granted; 28 ms later a commit went through | [0003](patches/0003-retry-output-restore-and-fix-shield-finalize.patch) |
| phoc aborts a few seconds after that | `phoc-bling:ERROR:../src/bling.c:83:phoc_bling_unmap: assertion failed: (PHOC_IS_BLING (self))` | the output shield frees its rectangle before stopping the animation that still uses it (found by reading the code) | [0003](patches/0003-retry-output-restore-and-fix-shield-finalize.patch) |

## Results

| Build | What happened |
|---|---|
| no patches | phoc SIGSEGV on the 2nd of 5 quick cycles, 2 attempts out of 2 (3 s pause). With pauses of 30 s or more, 5 returns in a row without a crash |
| 0001 only | return took about 8 s; the Phosh shell crashed if video was started again about 4 s after returning, we waited 15 s as a workaround |
| 0001 + 0002 | return 0.7 s; the 3rd quick entry failed with EACCES, then phoc aborted |
| 0001 + 0002 + 0003 | 10 `chvt` switches and 12 video launches in a row, no failures, output restored within 218 ms, phoc and phosh kept their PIDs |

Conditions of the last row:

- `chvt` 8 and back: 5 cycles with a 3 s pause and 5 with a 1 s pause; at most 2 restore attempts, 153 ms.
- Video through the player on VT8: 2 launches with a 15 s pause, 5 with 3 s, 5 with 1 s; at most 2 attempts, 218 ms. The screen stayed black for 0.6-0.9 s after the player exited.
- Screen blanking and waking still worked.

This is a short series on one device, not a long soak test.

## What was not checked

- Other hardware, other KMS drivers, more than one monitor, hotplug while the VT is away, DRM leases.
- The output shield fix on the device: after 0003 the output was no longer destroyed, so that path did not run.
- Whether the inert object of 0001 was actually reached after all three patches were in.
- `stack_above` / `stack_below` in 0001: changed from reading the code, the failure was never observed.
- A plain meson build and a build for any architecture other than armv7.

Observed and not explained: the lock screen appeared after some of the test switches (also with 0001 only). A later separate experiment showed that a VT switch by itself does not lock the session.

## Requirements

- phoc 0.52.rc1 sources with the embedded wlroots 0.19 (`-Dembed-wlroots=enabled`). A system wlroots will not get the fix.
- A KMS driver with atomic modesetting.
- The usual phoc build dependencies.

## Apply and build

Apply in numeric order, all three.

```sh
wget https://sources.phosh.mobi/releases/phoc/phoc-0.52.rc1.tar.xz
tar -xf phoc-0.52.rc1.tar.xz
cd phoc-0.52.rc1 || exit 1
for p in /path/to/phoc-vt-patches/patches/000*.patch; do patch -p1 -F0 < "$p" || break; done
```

**Alpine / postmarketOS** (the way we built it):

1. Copy the three patches next to the phoc `APKBUILD`.
2. Add them to `source=` after the existing patches, in numeric order.
3. Raise `pkgrel`, run `abuild checksum`, then `abuild -r`.
4. Run `apk add --simulate` first and check that only phoc packages change. Then install and restart the display manager.

A later `apk upgrade` can replace your package with the unpatched one.

**Plain meson** (not run by us in this form):

```sh
meson setup _build -Dembed-wlroots=enabled --default-library=static
meson compile -C _build
```

Install into a separate prefix so that the distribution package stays intact.

## Running a player on another VT

On the test device the compositor runs on VT7. The player runs on VT8 and draws through DRM/KMS itself:

```sh
# as root
openvt -c 8 -f -s -w -- mpv --vo=drm FILE   # takes VT8, waits for the player
chvt 7                                      # back to the desktop
```

We used an mpv build with its own video output for OMAP ([omap4-ivahd-mainline](https://github.com/Minison434/omap4-ivahd-mainline)); the line with `--vo=drm` is the generic equivalent and was not run by us. Our wrapper script is tied to that player and is not included.

## Test

The retry logic can be tested without hardware. The script cuts the retry block out of the patched `drm.c` and compiles it against stubs with a real libwayland event loop (8 scenarios). It needs a C compiler, `pkg-config` and the libwayland server headers.

```sh
tests/restore_retry_test.sh /path/to/patched/phoc-0.52.rc1
```

It does not test DRM, logind or the other two fixes.

## Rollback

Reinstall the old package (see the warning at the top) and restart the display manager. For a source tree: `patch -p1 -R` with the patches in reverse order, or unpack the tarball again.

## Common problems

- **Patch does not apply.** You have another phoc or wlroots version, see the next section.
- **Nothing changed after install.** Check that phoc was built with the embedded wlroots and restarted.
- **The log shows `Atomic commit failed: Permission denied` and then `Restored output after session resume: attempt 2`.** This is expected: the retry worked.

## Upstream

**Not submitted.**

Checked on 2026-12-23 by reading the sources (not the issue trackers or merge requests):

- phoc `main` at `822c0fb` (version 0.59.0) has none of these changes. The `src/` hunks of all three patches still pass `git apply --check` there; nothing was built. That version uses wlroots 0.20.2.
- wlroots 0.19.3, 0.20.2 and `master` at `3fc117bf` still destroy the outputs when the session is paused. The wlroots hunks apply to 0.19.3, not to 0.20.2 or `master`.

## Related projects

- [omap4-sgx540-wayland](https://github.com/Minison434/omap4-sgx540-wayland)
- [omap4-ivahd-mainline](https://github.com/Minison434/omap4-ivahd-mainline)

## License

Changes to phoc `src/`: GPL-3.0-or-later. Changes to wlroots: MIT. Test and documentation: Apache-2.0. See [LICENSE](LICENSE), [NOTICE](NOTICE), [THIRD-PARTY.md](THIRD-PARTY.md) and [LICENSES/](LICENSES).

Copyright 2026 Minison434. Made with Claude, an AI model by Anthropic. Not affiliated with or endorsed by Anthropic.

<!-- SPDX-License-Identifier: Apache-2.0 -->
