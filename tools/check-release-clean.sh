#!/bin/sh
# Copyright 2026, Druware.
# Distributed under the terms of the MIT License.
#
# Fails if any built binary under <build dir>/bin, lib or addons contains a
# dev-only string (docs/design/phase2.md section 2.3; DEV-ONLY-secret-store,
# the marker of the dev file secret store, from docs/design/phase3.md
# section 4 item 12). Used by
# "make RELEASE=1 check-release-clean"; run against a dev build it must find
# the markers, which the harness tests assert.
#
# Usage: tools/check-release-clean.sh <build dir>
# Exit status: 0 clean, 1 dev-only strings found, 2 usage error.

MARKERS="DEV-ONLY-test-credentials EmDevTestCaPolicy CAL_DEV_BUILD_MARKER DEV-ONLY-secret-store"

BUILD=$1
if [ -z "$BUILD" ] || [ ! -d "$BUILD" ]; then
	echo "usage: $0 <build dir>" >&2
	exit 2
fi

scanned=0
found=0
for dir in "$BUILD/bin" "$BUILD/lib" "$BUILD/addons"; do
	[ -d "$dir" ] || continue
	for file in $(find "$dir" -type f | sort); do
		scanned=$((scanned + 1))
		for marker in $MARKERS; do
			if grep -aFq -- "$marker" "$file"; then
				echo "dev-only string '$marker' in $file"
				found=1
			fi
		done
	done
done

if [ $scanned -eq 0 ]; then
	echo "check-release-clean: no built files under $BUILD/{bin,lib,addons}" >&2
	exit 2
fi
if [ $found -ne 0 ]; then
	echo "check-release-clean: FAILED ($scanned files scanned)"
	exit 1
fi
echo "check-release-clean: ok ($scanned files scanned)"
exit 0
