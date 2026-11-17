#!/bin/sh
# Copyright 2026, Druware.
# Distributed under the terms of the MIT License.
#
# Provenance and hygiene checks (docs/design/phase2.md sections 2.1, 2.2,
# 2.3, 5.2.1 and 11). Usage: tools/check-provenance.sh [<tree root>]
#
#  1. A source file containing the line "Derived from Haiku" must be listed
#     as "## <path>" in a docs/third-party/*.md fragment, and every
#     "- Copyright: <line>" recorded for it there must occur verbatim in the
#     file. Every listed file must exist.
#  2. No source includes <crypt.h>, <ProtocolConfigView.h> or
#     <FileConfigView.h>.
#  3. The libmail protocol and filter classes (BMailProtocol,
#     BInboundMailProtocol, BOutboundMailProtocol, BMailFilter,
#     BMailAccountSettings, BMailNotifier) appear nowhere under src/ except
#     src/addons/filters/legacy/.
#  4. No diagnostics through printf, fprintf, vprintf, vfprintf, puts or
#     fputs under src/ (src/tools/ excluded) except src/daemon/main.cpp.
#     Formatting into buffers (snprintf and friends) is allowed.
#
# Exit status 0 when every check passes, 1 otherwise. Every violation is
# printed as "<rule>: <file>[:<line>]: <detail>".

ROOT=${1:-$(cd "$(dirname "$0")/.." && pwd)}
if [ ! -d "$ROOT" ]; then
	echo "check-provenance: no such directory: $ROOT" >&2
	exit 2
fi
cd "$ROOT" || exit 2

# Files allowed to print besides src/daemon/main.cpp (none at present).
PRINT_ALLOWED="src/daemon/main.cpp"

status=0
fail()
{
	echo "$1"
	status=1
}

source_files()
{
	# $1..: directories to scan
	for dir in "$@"; do
		[ -d "$dir" ] || continue
		find "$dir" -type d -name build -prune -o -type f \
			\( -name '*.cpp' -o -name '*.cc' -o -name '*.c' -o -name '*.h' \) \
			-print
	done | sed 's|^\./||' | sort
}

ALL_SOURCES=$(source_files src tests tools)
SRC_SOURCES=$(source_files src)

FRAGMENTS=""
if [ -d docs/third-party ]; then
	FRAGMENTS=$(find docs/third-party -type f -name '*.md' ! -name README.md \
		| sort)
fi

# Rule 1a: derived files must be listed.
for file in $ALL_SOURCES; do
	grep -q 'Derived from Haiku' "$file" || continue
	listed=no
	for fragment in $FRAGMENTS; do
		if grep -Fxq "## $file" "$fragment"; then
			listed=yes
			break
		fi
	done
	[ $listed = yes ] \
		|| fail "derived-unlisted: $file: contains 'Derived from Haiku' but no docs/third-party/*.md lists it"
done

# Rule 1b: listed files exist and keep their recorded copyright lines.
for fragment in $FRAGMENTS; do
	current=""
	while IFS= read -r line || [ -n "$line" ]; do
		case "$line" in
			"## "*)
				current=${line#"## "}
				[ -f "$current" ] \
					|| fail "listed-missing: $fragment: lists $current, which does not exist"
				;;
			"- Copyright: "*)
				copyright=${line#"- Copyright: "}
				if [ -z "$current" ]; then
					fail "fragment-format: $fragment: copyright line before any '## <path>' heading"
				elif [ -f "$current" ] \
						&& ! grep -Fq -- "$copyright" "$current"; then
					fail "copyright-missing: $current: lacks '$copyright' (recorded in $fragment)"
				fi
				;;
		esac
	done < "$fragment"
done

# Rule 2: forbidden private headers.
for file in $ALL_SOURCES; do
	grep -nE '^[[:space:]]*#[[:space:]]*include[[:space:]]*[<"](crypt|ProtocolConfigView|FileConfigView)\.h[>"]' \
		"$file" | while IFS= read -r hit; do
		echo "forbidden-include: $file:${hit%%:*}: ${hit#*:}"
	done | grep . && status=1
done

# Rule 3: libmail protocol and filter classes only in the legacy host.
for file in $SRC_SOURCES; do
	case "$file" in
		src/addons/filters/legacy/*) continue ;;
	esac
	grep -nE '(^|[^A-Za-z0-9_])(BMailProtocol|BInboundMailProtocol|BOutboundMailProtocol|BMailFilter|BMailAccountSettings|BMailNotifier)([^A-Za-z0-9_]|$)' \
		"$file" | while IFS= read -r hit; do
		echo "libmail-class: $file:${hit%%:*}: ${hit#*:}"
	done | grep . && status=1
done

# Rule 4: no printing for diagnostics.
for file in $SRC_SOURCES; do
	case "$file" in
		src/tools/*) continue ;;
	esac
	allowed=no
	for entry in $PRINT_ALLOWED; do
		[ "$file" = "$entry" ] && allowed=yes
	done
	[ $allowed = yes ] && continue
	grep -nE '(^|[^A-Za-z0-9_])(v?f?printf|f?puts)[[:space:]]*\(' "$file" \
		| while IFS= read -r hit; do
		echo "print-call: $file:${hit%%:*}: ${hit#*:}"
	done | grep . && status=1
done

if [ $status -eq 0 ]; then
	echo "check-provenance: ok"
else
	echo "check-provenance: FAILED"
fi
exit $status
