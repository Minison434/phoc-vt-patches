#!/bin/sh
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Minison434
# Tests the output-restore retry block (restore-begin/restore-end) of
# wlroots drm.c. The block is cut out of drm.c and compiled against stubs
# in restore_retry_stub.c; the event loop is real libwayland.
#
# usage: restore_retry_test.sh PHOC_SOURCE_DIR | path/to/drm.c
# The source tree must already have patches 0001..0003 applied.
# Needs a C compiler, pkg-config and the libwayland server headers.
set -eu

here=$(cd "$(dirname "$0")" && pwd)
if [ $# -ne 1 ]; then
	echo "usage: $0 PHOC_SOURCE_DIR | path/to/drm.c" >&2
	exit 2
fi
drm_c=$1
if [ -d "$drm_c" ]; then
	drm_c=$drm_c/subprojects/wlroots-0.19.x/backend/drm/drm.c
fi

work=$(mktemp -d "${TMPDIR:-/tmp}/restore-retry.XXXXXX")
trap 'rm -rf "$work"' EXIT

sed -n '/\/\* restore-begin \*\//,/\/\* restore-end \*\//p' "$drm_c" > "$work/restore-block.c"
if [ ! -s "$work/restore-block.c" ]; then
	echo "restore-begin/restore-end markers not found in $drm_c" >&2
	exit 1
fi

cc -std=gnu11 -Wall -D_GNU_SOURCE \
	-DRESTORE_BLOCK="\"$work/restore-block.c\"" \
	-o "$work/restore_retry" "$here/restore_retry_stub.c" \
	$(pkg-config --cflags --libs wayland-server)

fail=0
for sc in success_first retry_eacces_5 retry_eperm_2 always_eacces einval \
		pause_cancel inactive_callback disabled_output; do
	if "$work/restore_retry" "$sc"; then
		:
	else
		fail=$((fail + 1))
	fi
done

if [ "$fail" -ne 0 ]; then
	echo "restore_retry: $fail scenario(s) failed"
	exit 1
fi
echo "restore_retry: all scenarios passed"
