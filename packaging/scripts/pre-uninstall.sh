#!/bin/sh
# Copyright 2026, Druware.
# Distributed under the terms of the MIT License.
#
# Pre-uninstall script of the haiku_calendar package, staged as
# boot/pre-uninstall/haiku_calendar.sh. The package daemon runs it before
# the package is deactivated, while its files are still visible. Every step
# is idempotent.
#
# What it does:
# 1. quits the Calendar, Event and the sync server calendar_sync, which hold
#    the packaged files (the server also the ical add-on); waits up to 30
#    seconds and goes on anyway;
# 2. removes the app hints (META:PPATH) of their signatures from the user
#    MIME database when they point into the package.
# It never touches the preferred application of text/calendar (the user may
# have chosen the Calendar for it), calendar.settings or ~/calendar.
# Warnings never make it fail.
#
# Environment, for tests (tests/packaging/scripts-check.sh):
#   EM_PKG_ROOT=<dir>  every path is taken under <dir> (an absolute path, not
#                      / and not under /boot/system or /boot/home/config);
#                      nothing is quit
#   EM_PKG_DRY_RUN=1   print every action and change nothing (not even the
#                      log file)
# Exit status: 0 done (possibly with warnings), 2 refused: bad EM_PKG_ROOT.

set -u

HOME=/boot/home
export HOME

CALENDAR_SIG=application/x-vnd.Druware-Calendar
EVENT_SIG=application/x-vnd.Druware-CalendarEvent
SYNC_SIG=application/x-vnd.Druware-CalendarSync
SIGS="$CALENDAR_SIG $EVENT_SIG $SYNC_SIG"
STOP_WAIT=30

ROOT=${EM_PKG_ROOT:-}
DRY_RUN=0
[ "${EM_PKG_DRY_RUN:-}" = 1 ] && DRY_RUN=1

refuse()
{
	printf 'haiku_calendar pre-uninstall: refused: %s\n' "$*" >&2
	exit 2
}

PREFIXED=0
if [ -n "$ROOT" ]; then
	case $ROOT in
		/*) ;;
		*) refuse "EM_PKG_ROOT must be an absolute path, not '$ROOT'" ;;
	esac
	ROOT=$(printf '%s' "$ROOT" | sed 's|/*$||')
	case $ROOT in
		""|/boot|/boot/home|/boot/system|/boot/system/*|/boot/home/config|/boot/home/config/*)
			refuse "EM_PKG_ROOT '${EM_PKG_ROOT}' is the real system or" \
				"inside it; use a scratch directory"
			;;
	esac
	PREFIXED=1
fi

REAL_APPDIR=/boot/home/config/apps/HaikuCalendar
APPDIR=$ROOT$REAL_APPDIR
# The hints mimeset wrote name the resolved directory.
APPDIR_P=$APPDIR
[ -d "$APPDIR" ] && APPDIR_P=$(cd "$APPDIR" && pwd -P)
CONFIG=$ROOT/boot/home/config
MIMEDB=$CONFIG/settings/mime_db
LOGFILE=$CONFIG/var/log/HaikuCalendar-package.log

WARNINGS=0

log()
{
	line="$(date '+%Y-%m-%d %H:%M:%S') pre-uninstall: $*"
	printf '%s\n' "$line"
	[ $DRY_RUN -eq 1 ] && return 0
	mkdir -p "$(dirname "$LOGFILE")" 2>/dev/null
	printf '%s\n' "$line" >> "$LOGFILE" 2>/dev/null
}

warn()
{
	WARNINGS=$((WARNINGS + 1))
	log "WARNING: $*"
}

# run <command> [args...]: logs the command; runs it unless dry run.
run()
{
	if [ $DRY_RUN -eq 1 ]; then
		log "would run: $*"
		return 0
	fi
	log "run: $*"
	"$@"
}

# attr_value <file> <attribute>: the value as catattr prints it, empty when
# the file or the attribute is missing. catattr names a type code in quotes
# ('MPTH', 'MSIG', 'MIMS') and the plain string type as "string".
attr_value()
{
	catattr "$2" "$1" 2>/dev/null \
		| sed -n -e "s/^.* : '[^']*' : //p" -e t -e "s/^.* : string : //p"
}

lower()
{
	printf '%s' "$1" | tr '[:upper:]' '[:lower:]'
}

# ours <path>: true when the path is inside the packaged program directory.
ours()
{
	case $1 in
		"$APPDIR"/*|"$APPDIR_P"/*) return 0 ;;
	esac
	return 1
}

log "haiku_calendar pre-uninstall starts${ROOT:+ (EM_PKG_ROOT $ROOT)}" \
	"$([ $DRY_RUN -eq 1 ] && echo '(dry run: nothing is changed)')"

# ---- 1. quit what holds the packaged files

team_of()
{
	roster 2>/dev/null | awk -v sig="($1)" '$NF == sig { print $1; exit }'
}

still_running()
{
	left=
	for s in $SIGS; do
		[ -n "$(team_of "$s")" ] && left="$left $s"
	done
	printf '%s' "$left"
}

if [ $PREFIXED -eq 1 ]; then
	log "not quitting the programs (EM_PKG_ROOT is set)"
else
	for s in $SIGS; do
		[ -n "$(team_of "$s")" ] || continue
		run quit "$s" || warn "quit $s failed"
	done
	if [ $DRY_RUN -eq 0 ]; then
		waited=0
		left=$(still_running)
		while [ -n "$left" ] && [ $waited -lt $STOP_WAIT ]; do
			sleep 1
			waited=$((waited + 1))
			left=$(still_running)
		done
		if [ -n "$left" ]; then
			warn "still running after $STOP_WAIT s:$left (an open" \
				"dialog?); quit them yourself, the package is removed anyway"
		else
			log "the Calendar, Event and calendar_sync are not running"
		fi
	fi
fi

# ---- 2. the app hints in the user MIME database

for s in $SIGS; do
	entry=$MIMEDB/$(lower "$s")
	hint=$(attr_value "$entry" META:PPATH)
	if ours "$hint"; then
		run rmattr META:PPATH "$entry" \
			|| warn "could not remove META:PPATH of $entry"
	elif [ -n "$hint" ]; then
		log "the app hint of $s is $hint, not the package's; left"
	fi
done

log "haiku_calendar pre-uninstall done, $WARNINGS warning(s)"
exit 0
