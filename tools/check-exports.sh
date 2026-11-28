#!/bin/sh
# Copyright 2026, Druware.
# Distributed under the terms of the MIT License.
#
# The replicants' Instantiate functions are in the dynamic symbol table of
# the Calendar (docs/design/replicants.md 3.1): instantiate_object finds
# them there with get_image_symbol when Tracker loads the executable as an
# add-on. Haiku executables export every global; an inline Instantiate is
# never emitted, so each must stay out of line.
# Usage: tools/check-exports.sh <Calendar executable>
# Exit status 0 when every symbol is there, 1 otherwise.

APP=$1
if [ ! -f "$APP" ]; then
	echo "check-exports: no such file: $APP" >&2
	exit 2
fi

SYMBOLS="_ZN9MonthView11InstantiateEP8BMessage
_ZN8YearView11InstantiateEP8BMessage
_ZN12TimeGridView11InstantiateEP8BMessage"

exported=$(nm -D --defined-only "$APP") || exit 2
status=0
for symbol in $SYMBOLS; do
	if ! printf '%s\n' "$exported" | grep -q " $symbol\$"; then
		echo "check-exports: $APP does not export $symbol"
		status=1
	fi
done
[ $status -eq 0 ] && echo "check-exports: the replicant symbols are exported"
exit $status
