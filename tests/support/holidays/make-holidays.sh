#!/bin/sh
# Copyright 2026, Druware.
# Distributed under the terms of the MIT License.
#
# Builds the hand-made subscription mirror of the tests
# (standalone-calendar.md 5.1, 5.5): <out>/Subscriptions/Holidays with the
# directory attributes the server writes, two mirrored event files
# (CAL:readonly) and one file of the user's own without the marker. The
# attributes are set with addattr, as the server would set them, not by the
# library under test. Run on Haiku by tests/support/holidays/holidays.mk.
#
# Usage: make-holidays.sh <source dir> <out dir>

SRC=$1
OUT=$2
if [ -z "$SRC" ] || [ -z "$OUT" ]; then
	echo "usage: $0 <source dir> <out dir>" >&2
	exit 2
fi
DIR="$OUT/Subscriptions/Holidays"
rm -rf "$OUT" || exit 1
mkdir -p "$DIR" || exit 1

# <source> <file name> <uid> <summary> <start> <end> <allday> <marked>
event()
{
	file="$DIR/$2"
	cp "$SRC/$1" "$file" || exit 1
	addattr -t mime BEOS:TYPE text/calendar "$file" || exit 1
	addattr CAL:uid "$3" "$file" || exit 1
	addattr CAL:summary "$4" "$file" || exit 1
	addattr -t int64 CAL:start "$5" "$file" || exit 1
	addattr -t int64 CAL:end "$6" "$file" || exit 1
	addattr -t bool CAL:allday "$7" "$file" || exit 1
	addattr CAL:calendar Holidays "$file" || exit 1
	addattr CAL:type event "$file" || exit 1
	if [ "$8" = marked ]; then
		addattr -t int32 CAL:readonly 1 "$file" || exit 1
	fi
}

addattr -t int32 CAL:readonly 1 "$DIR" || exit 1
addattr CAL:subscription 6f1c2a9e-3b7d-4e21-9a55-0c8d1e2f3a4b "$DIR" \
	|| exit 1
addattr -t int64 PIM:last_sync 1794312000 "$DIR" || exit 1

# 2026-12-25 all day; 2026-11-10 12:00 to 13:00 UTC; 2026-11-11 the same.
event christmas.ics "2026-12-25 Christmas Day.ics" \
	holiday-christmas-2026@example.com "Christmas Day" \
	1798156800 1798243200 true marked
event market.ics "2026-11-10 Market Day.ics" \
	holiday-market-2026@example.com "Market Day" \
	1794312000 1794315600 false marked
event note.ics "2026-11-11 My own note.ics" \
	holiday-note-2026@example.com "My own note" \
	1794398400 1794402000 false unmarked
exit 0
