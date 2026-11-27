#!/bin/sh
# Copyright 2026, Druware.
# Distributed under the terms of the MIT License.
#
# Post-install script of the haiku_calendar package, staged as
# boot/post-install/haiku_calendar.sh. The package daemon runs it after the
# package has been activated in the user installation location
# (~/config/packages); it may run more than once, so it is idempotent.
#
# What it does: registers Calendar, Event and calendar_sync with
# "mimeset --apps -f" (user MIME database): the app hints of their
# signatures (the Calendar finds the sync server by its signature) and, in
# release builds, text/calendar as a supported type. It starts nothing (the
# server starts at the next login or when the Calendar needs it), never
# makes a program the preferred application of text/calendar and never
# touches calendar.settings or ~/calendar. Warnings never make it fail.
#
# Environment, for tests (tests/packaging/scripts-check.sh):
#   EM_PKG_ROOT=<dir>  every path is taken under <dir> (an absolute path, not
#                      / and not under /boot/system or /boot/home/config);
#                      mimeset writes the MIME database under <dir>
#   EM_PKG_DRY_RUN=1   print every action and change nothing (not even the
#                      log file)
# Exit status: 0 done (possibly with warnings), 2 refused: bad EM_PKG_ROOT.

set -u

HOME=/boot/home
export HOME

PROGRAMS="Calendar Event calendar_sync"

ROOT=${EM_PKG_ROOT:-}
DRY_RUN=0
[ "${EM_PKG_DRY_RUN:-}" = 1 ] && DRY_RUN=1

refuse()
{
	printf 'haiku_calendar post-install: refused: %s\n' "$*" >&2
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
CONFIG=$ROOT/boot/home/config
MIMEDB=$CONFIG/settings/mime_db
LOGFILE=$CONFIG/var/log/HaikuCalendar-package.log
MIMESET_DB=
[ $PREFIXED -eq 1 ] && MIMESET_DB="-m $MIMEDB"

WARNINGS=0

# log <text>: one line to the output and, unless dry run, to the log file.
log()
{
	line="$(date '+%Y-%m-%d %H:%M:%S') post-install: $*"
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

# run <command> [args...]: logs the command; runs it unless dry run. The
# status is the command's (0 in a dry run).
run()
{
	if [ $DRY_RUN -eq 1 ]; then
		log "would run: $*"
		return 0
	fi
	log "run: $*"
	"$@"
}

log "haiku_calendar post-install starts${ROOT:+ (EM_PKG_ROOT $ROOT)}" \
	"$([ $DRY_RUN -eq 1 ] && echo '(dry run: nothing is changed)')"

[ $PREFIXED -eq 1 ] && [ $DRY_RUN -eq 0 ] && mkdir -p "$MIMEDB"
for p in $PROGRAMS; do
	if [ ! -f "$APPDIR/$p" ]; then
		warn "$APPDIR/$p is missing; not registered"
		continue
	fi
	# shellcheck disable=SC2086 # MIMESET_DB is empty or two words
	run mimeset --apps -f $MIMESET_DB "$APPDIR/$p" \
		|| warn "mimeset --apps -f $APPDIR/$p failed"
done

log "haiku_calendar post-install done, $WARNINGS warning(s)"
exit 0
