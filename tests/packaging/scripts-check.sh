#!/bin/sh
# Copyright 2026, Druware.
# Distributed under the terms of the MIT License.
#
# Checks the package scripts packaging/scripts/post-install.sh and
# pre-uninstall.sh on the Haiku box. Every run of a script has EM_PKG_ROOT
# under the scratch directory, or is a dry run (the quit of the running
# programs, which only the real root does), so the real ~/config and the
# real MIME database are never written, and a scratch PATH puts recording
# stubs in front of quit and roster; the fixture programs record every
# execution too. No call may be recorded. The real app hints of the three
# signatures,
# the real preferred application of text/calendar and the real package log
# are compared before and after.
#
# Usage: scripts-check.sh <scratch dir>
# Exit status: 0 all cases passed, 1 a case failed, 2 usage error.

SCRATCH=${1:-}
if [ -z "$SCRATCH" ]; then
	echo "usage: $0 <scratch dir>" >&2
	exit 2
fi
case $SCRATCH in
	/*) ;;
	*) echo "$0: the scratch dir must be an absolute path" >&2; exit 2 ;;
esac
SCRATCH=$(printf '%s' "$SCRATCH" | sed 's|/*$||')
case $SCRATCH in
	""|/boot|/boot/system|/boot/system/*|/boot/home|/boot/home/config|/boot/home/config/*|"$HOME"|"$HOME/config"|"$HOME/config/"*)
		echo "refusing scratch dir $SCRATCH" >&2
		exit 2
		;;
esac
if [ "$(uname -s)" != Haiku ]; then
	echo "$0: runs on Haiku only" >&2
	exit 2
fi

TOP=$(cd "$(dirname "$0")/../.." && pwd) || exit 2
POST=$TOP/packaging/scripts/post-install.sh
PRE=$TOP/packaging/scripts/pre-uninstall.sh

rm -rf "$SCRATCH"
mkdir -p "$SCRATCH" || exit 1
SCRATCH=$(cd "$SCRATCH" && pwd -P) || exit 1
ROOT=$SCRATCH/root
STUBS=$SCRATCH/stubs
CALLS=$SCRATCH/calls.log
OUT=$SCRATCH/last.out
CONFIG=$ROOT/boot/home/config
APPDIR=$CONFIG/apps/HaikuCalendar
DB=$CONFIG/settings/mime_db
LOGFILE=$CONFIG/var/log/HaikuCalendar-package.log
CALENDAR_ENTRY=$DB/application/x-vnd.druware-calendar
EVENT_ENTRY=$DB/application/x-vnd.druware-calendarevent
SYNC_ENTRY=$DB/application/x-vnd.druware-calendarsync

FAILURES=0
CASES=0
CASE=
CASE_FAILED=0
begin()
{
	CASE=$1
	CASE_FAILED=0
	CASES=$((CASES + 1))
}
fail()
{
	echo "FAIL $CASE: $*"
	CASE_FAILED=1
}
end()
{
	if [ $CASE_FAILED -eq 0 ]; then
		echo "ok   $CASE"
	else
		FAILURES=$((FAILURES + 1))
		echo "---- output of the last script run:"
		sed 's/^/    /' "$OUT"
	fi
}

# script <file> [VAR=value...]: the script with the scratch root and the
# stub PATH, output in $OUT, exit status in STATUS.
script()
{
	s=$1
	shift
	env PATH="$STUBS:$PATH" EM_PKG_ROOT="$ROOT" "$@" sh "$s" > "$OUT" 2>&1
	STATUS=$?
}

expect_status()
{
	[ "$STATUS" = "$1" ] || fail "exit status $STATUS, expected $1"
}

expect_output()
{
	grep -q -F -- "$1" "$OUT" || fail "output lacks '$1'"
}

expect_no_output()
{
	grep -q -F -- "$1" "$OUT" && fail "output has '$1'"
}

expect_no_calls()
{
	if [ -s "$CALLS" ]; then
		fail "recorded calls: $(tr '\n' ';' < "$CALLS")"
		: > "$CALLS"
	fi
}

attr_value()
{
	catattr "$2" "$1" 2>/dev/null \
		| sed -n -e "s/^.* : '[^']*' : //p" -e t -e "s/^.* : string : //p"
}

expect_attr()
{
	v=$(attr_value "$1" "$2")
	[ "$v" = "$3" ] || fail "$2 of $1 is '$v', expected '$3'"
}

# snapshot [exclude]: path, mode, checksum and attributes of everything
# under the scratch root, without the file <exclude> (a path under ROOT).
snapshot()
{
	(cd "$ROOT" && find . | sort | while read -r f; do
		[ "$ROOT/${f#./}" = "${1:-}" ] && continue
		sum=-
		[ -f "$f" ] && [ ! -L "$f" ] && sum=$(cksum < "$f")
		printf '%s %s %s\n' "$(ls -ld "$f" | cut -c1-10)" "$sum" "$f"
		listattr "$f" 2>/dev/null | sed -n 's/^\(.*"[^"]*"\)[[:space:]]*$/  \1/p'
		for a in META:PPATH META:PREF_APP BEOS:APP_SIG; do
			v=$(attr_value "$f" "$a")
			[ -n "$v" ] && printf '  %s=%s\n' "$a" "$v"
		done
	done)
}

expect_same()
{
	if [ "$1" != "$2" ]; then
		fail "$3"
		printf '%s\n' "$1" > "$SCRATCH/snap.before"
		printf '%s\n' "$2" > "$SCRATCH/snap.after"
		diff "$SCRATCH/snap.before" "$SCRATCH/snap.after" | sed 's/^/    /'
	fi
}

# The real state that no run may change.
real_state()
{
	for e in application/x-vnd.druware-calendar \
			application/x-vnd.druware-calendarevent \
			application/x-vnd.druware-calendarsync; do
		printf '%s=%s\n' "$e" "$(attr_value \
			"/boot/home/config/settings/mime_db/$e" META:PPATH)"
	done
	printf 'calendar=%s\n' "$(attr_value \
		/boot/home/config/settings/mime_db/text/calendar META:PREF_APP)"
	f=/boot/home/config/var/log/HaikuCalendar-package.log
	if [ -f "$f" ]; then
		printf '%s %s\n' "$f" "$(cksum < "$f")"
	else
		printf '%s absent\n' "$f"
	fi
}
REAL_BEFORE=$(real_state)

# ---- fixtures

mkdir -p "$STUBS" "$APPDIR" "$DB/text" "$DB/application" || exit 1
: > "$CALLS"
for c in quit roster hey; do
	printf '#!/bin/sh\necho "%s $*" >> "%s"\n' "$c" "$CALLS" > "$STUBS/$c"
	chmod 755 "$STUBS/$c"
done

# make_program <file> <signature>: a fixture program that records any
# execution, with the signature as BEOS:APP_SIG.
make_program()
{
	printf '#!/bin/sh\necho "executed $0 $*" >> "%s"\n' "$CALLS" > "$1"
	chmod 755 "$1"
	addattr -t mime BEOS:APP_SIG "$2" "$1"
}
make_program "$APPDIR/Calendar" \
	application/x-vnd.Druware-Calendar
make_program "$APPDIR/Event" \
	application/x-vnd.Druware-CalendarEvent
make_program "$APPDIR/calendar_sync" \
	application/x-vnd.Druware-CalendarSync
APPDIR_P=$(cd "$APPDIR" && pwd -P)

# The user chose the Calendar for calendar files (its menu item): no script
# may change that.
: > "$DB/text/calendar"
addattr -t mime META:TYPE text/calendar "$DB/text/calendar"
addattr -c MSIG META:PREF_APP application/x-vnd.Druware-Calendar \
	"$DB/text/calendar"

# ---- cases

begin "scripts refuse a root that is not a scratch directory"
for r in relative/root / /boot/home/config/hc-t2-refused \
		/boot/system/hc-t2-refused; do
	for s in "$POST" "$PRE"; do
		env PATH="$STUBS:$PATH" EM_PKG_ROOT="$r" EM_PKG_DRY_RUN=1 \
			sh "$s" > "$OUT" 2>&1
		STATUS=$?
		expect_status 2
		expect_output "refused"
	done
done
[ -e /boot/home/config/hc-t2-refused ] \
	&& fail "/boot/home/config/hc-t2-refused was created"
expect_no_calls
end

begin "post-install dry run changes nothing"
before=$(snapshot)
script "$POST" EM_PKG_DRY_RUN=1
expect_status 0
expect_output "would run: mimeset --apps -f -m $DB $APPDIR/Calendar"
expect_output "would run: mimeset --apps -f -m $DB $APPDIR/Event"
expect_output "would run: mimeset --apps -f -m $DB $APPDIR/calendar_sync"
expect_same "$before" "$(snapshot)" "the dry run changed the scratch root"
expect_no_calls
end

begin "post-install sets the hints to the packaged programs"
script "$POST"
expect_status 0
expect_attr "$CALENDAR_ENTRY" META:PPATH "$APPDIR_P/Calendar"
expect_attr "$EVENT_ENTRY" META:PPATH "$APPDIR_P/Event"
expect_attr "$SYNC_ENTRY" META:PPATH "$APPDIR_P/calendar_sync"
expect_attr "$DB/text/calendar" META:PREF_APP \
	application/x-vnd.Druware-Calendar
grep -q 'post-install: haiku_calendar post-install done' "$LOGFILE" \
	|| fail "the log $LOGFILE lacks the done line"
expect_no_output "WARNING"
expect_no_calls
end

begin "post-install a second time changes nothing"
before=$(snapshot "$LOGFILE")
script "$POST"
expect_status 0
expect_no_output "WARNING"
expect_same "$before" "$(snapshot "$LOGFILE")" "the second run changed files"
expect_no_calls
end

begin "post-install warns about a missing program and goes on"
mv "$APPDIR/Event" "$SCRATCH/Event.away"
script "$POST"
expect_status 0
expect_output "WARNING: $APPDIR/Event is missing; not registered"
mv "$SCRATCH/Event.away" "$APPDIR/Event"
expect_no_calls
end

# A hint of another copy of Event (another package next to this one): not
# ours, so it stays.
OTHER_EVENT=/boot/home/config/apps/OtherCalendar/Event

begin "pre-uninstall dry run changes nothing"
before=$(snapshot)
script "$PRE" EM_PKG_DRY_RUN=1
expect_status 0
expect_output "would run: rmattr META:PPATH $CALENDAR_ENTRY"
expect_output "would run: rmattr META:PPATH $EVENT_ENTRY"
expect_output "would run: rmattr META:PPATH $SYNC_ENTRY"
expect_same "$before" "$(snapshot)" "the dry run changed the scratch root"
expect_no_calls
end

begin "pre-uninstall removes the package's hints only"
addattr -c MPTH META:PPATH "$OTHER_EVENT" "$EVENT_ENTRY"
script "$PRE"
expect_status 0
expect_attr "$CALENDAR_ENTRY" META:PPATH ""
expect_attr "$SYNC_ENTRY" META:PPATH ""
expect_attr "$EVENT_ENTRY" META:PPATH "$OTHER_EVENT"
expect_output "the app hint of application/x-vnd.Druware-CalendarEvent is $OTHER_EVENT, not the package's; left"
expect_attr "$DB/text/calendar" META:PREF_APP \
	application/x-vnd.Druware-Calendar
expect_output "not quitting the programs (EM_PKG_ROOT is set)"
grep -q 'pre-uninstall: haiku_calendar pre-uninstall done' "$LOGFILE" \
	|| fail "the log $LOGFILE lacks the done line"
expect_no_output "WARNING"
expect_no_calls
end

begin "pre-uninstall a second time changes nothing"
before=$(snapshot "$LOGFILE")
script "$PRE"
expect_status 0
expect_no_output "WARNING"
expect_same "$before" "$(snapshot "$LOGFILE")" "the second run changed files"
expect_no_calls
end

# Without EM_PKG_ROOT the script quits the running programs; in a dry run
# it only says so. The roster stub reports the server and the Calendar as
# running; the real MIME database is only read (the final case compares it).
begin "pre-uninstall dry run on the real system would quit the server"
cat > "$STUBS/roster" <<'EOF2'
#!/bin/sh
echo "  team         path                       port    flags   signature"
echo "   901 /boot/home/config/apps/HaikuCalendar/calendar_sync  1  1 (application/x-vnd.Druware-CalendarSync)"
echo "   902 /boot/home/config/apps/HaikuCalendar/Calendar  1  1 (application/x-vnd.Druware-Calendar)"
EOF2
chmod 755 "$STUBS/roster"
env PATH="$STUBS:$PATH" EM_PKG_DRY_RUN=1 sh "$PRE" > "$OUT" 2>&1
STATUS=$?
expect_status 0
expect_output "would run: quit application/x-vnd.Druware-CalendarSync"
grep -q 'would run: quit application/x-vnd.Druware-Calendar$' "$OUT" \
	|| fail "output lacks the quit of the Calendar"
expect_no_output "would run: quit application/x-vnd.Druware-CalendarEvent"
expect_no_output "not quitting the programs"
expect_no_calls
end

begin "the real system is unchanged"
expect_same "$REAL_BEFORE" "$(real_state)" "the real state changed"
end

echo "scripts-check: $CASES cases, $FAILURES failed"
[ $FAILURES -eq 0 ]
