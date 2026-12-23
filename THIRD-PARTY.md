# Third-party code

This repository ships no copies of phoc or wlroots, only patches. The patches
contain lines of the original files as context.

| Part | Authors | Source and version | License | What we changed |
|---|---|---|---|---|
| phoc: `src/layer-shell-effects.c`, `src/output-shield.c` | Purism SPC, The Phosh Developers, Guido Günther | https://gitlab.gnome.org/World/Phosh/phoc , release tarball https://sources.phosh.mobi/releases/phoc/phoc-0.52.rc1.tar.xz | GPL-3.0-or-later | patches 0001 and 0003 |
| phoc: `src/output.c` | Drew DeVault, Jari Vetoniemi, Purism SPC, The Phosh Developers | same tarball | listed in phoc `debian/copyright` as GPL-3+ or MIT; our change is offered under GPL-3.0-or-later | patch 0002 |
| wlroots 0.19.2, DRM backend | Drew DeVault, Jari Vetoniemi, the wlroots contributors | https://gitlab.freedesktop.org/wlroots/wlroots , the copy in `subprojects/wlroots-0.19.x` of the phoc tarball | MIT | patches 0002 and 0003 |

Used by the test, not included: libwayland server (MIT), https://gitlab.freedesktop.org/wayland/wayland

<!-- SPDX-License-Identifier: Apache-2.0 -->
