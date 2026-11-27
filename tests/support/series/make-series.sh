#!/bin/sh
# Copyright 2026, Druware.
# Distributed under the terms of the MIT License.
#
# Builds the hand-made mirror of a repeating feed event as the sync server
# writes it in phase 10 (standalone-calendar.md 5.6): <out>/Subscriptions/
# Series with the directory attributes of a subscription, the master
# (master.ics: RRULE, PIM:readonly, no CAL:recurrence_id, so the apps hide
# it) and its three occurrences on 10, 11 and 12 November 2026 at 09:00
# UTC (RECURRENCE-ID, CAL:recurrence_id, PIM:readonly), every file with
# CAL:readonly. The attributes are set with addattr, not by the library
# under test. Run on Haiku by tests/support/series/series.mk.
#
# Usage: make-series.sh <source dir> <out dir>

SRC=$1
OUT=$2
if [ -z "$SRC" ] || [ -z "$OUT" ]; then
	echo "usage: $0 <source dir> <out dir>" >&2
	exit 2
fi
DIR="$OUT/Subscriptions/Series"
UID_VALUE=series-standup@example.com
rm -rf "$OUT" || exit 1
mkdir -p "$DIR" || exit 1

# <file> <start> <end> [<rrule>]: the attributes of a mirrored file.
attributes()
{
	addattr -t mime BEOS:TYPE text/calendar "$1" || exit 1
	addattr CAL:uid "$UID_VALUE" "$1" || exit 1
	addattr CAL:summary Standup "$1" || exit 1
	addattr -t int64 CAL:start "$2" "$1" || exit 1
	addattr -t int64 CAL:end "$3" "$1" || exit 1
	addattr -t bool CAL:allday false "$1" || exit 1
	addattr CAL:calendar Series "$1" || exit 1
	addattr CAL:type event "$1" || exit 1
	addattr -t int32 CAL:readonly 1 "$1" || exit 1
	addattr -t int32 PIM:readonly 1 "$1" || exit 1
	if [ -n "$4" ]; then
		addattr CAL:rrule "$4" "$1" || exit 1
	else
		addattr -t int64 CAL:recurrence_id "$2" "$1" || exit 1
	fi
}

# <file name> <yyyymmdd> <start>: one occurrence, an hour long.
occurrence()
{
	file="$DIR/$1"
	printf '%s\r\n' BEGIN:VCALENDAR VERSION:2.0 \
		'PRODID:-//HaikuCalendar//Series fixture//EN' BEGIN:VEVENT \
		"UID:$UID_VALUE" DTSTAMP:20261101T000000Z \
		"DTSTART:${2}T090000Z" "DTEND:${2}T100000Z" SUMMARY:Standup \
		"RECURRENCE-ID:${2}T090000Z" END:VEVENT END:VCALENDAR > "$file" \
		|| exit 1
	attributes "$file" "$3" $(($3 + 3600))
}

addattr -t int32 CAL:readonly 1 "$DIR" || exit 1
addattr CAL:subscription 2b8e4f10-7c3a-4d56-8e91-5a6b7c8d9e0f "$DIR" \
	|| exit 1
addattr -t int64 PIM:last_sync 1794312000 "$DIR" || exit 1

cp "$SRC/master.ics" "$DIR/2026-11-10 Standup.ics" || exit 1
attributes "$DIR/2026-11-10 Standup.ics" 1794301200 1794304800 \
	"FREQ=DAILY;COUNT=3"
occurrence "2026-11-10 Standup (2).ics" 20261110 1794301200
occurrence "2026-11-11 Standup.ics" 20261111 1794387600
occurrence "2026-11-12 Standup.ics" 20261112 1794474000
exit 0
