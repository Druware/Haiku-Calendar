#!/bin/sh
# Copyright 2026, Druware.
# Distributed under the terms of the MIT License.
#
# Builds the haiku_calendar test package (hpkg) from a release build. Run it
# on the Haiku machine through "make package", which builds the release
# first and passes the version, the kit version line and the kit's BuildConfig.h
# from config.mk.
#
# Usage: tools/build-package.sh --version <version> --kit-min <version>
#                               --build-config <file> [--build-dir <dir>]
#                               [--out <dir>] [--force] [--allow-missing]
#                               [-h | --help]
#
# What it does:
# - refuses to run when not on Haiku or not on x86_64 or arm64, when the package
#   tool is missing, or when the build is not a complete release build
#   against a release kit;
# - stages the package tree fresh in <out>/stage (paths relative to
#   ~/config) with "cp -a", so the BEOS:* attributes of the programs are
#   kept, and sets the modes;
# - renders <out>/PackageInfo from packaging/PackageInfo.in;
# - checks the build and the staged tree for dev-only strings (the markers
#   of tools/check-release-clean.sh);
# - runs "package create" into <out>/haiku_calendar-<version>-<arch>.hpkg
#   and prints "package info" and "package list -a" of it and its path.
# It never installs or activates the package. The kit is linked into the
# programs statically, so the package does not require enhanced_mail.
#
# Exit status:
#   0  the package was built
#   1  a step failed (the message names it)
#   2  usage error
#   3  refused: not Haiku, x86_64 or arm64, no package tool, not a release build,
#      incomplete build or sources, output exists without --force, or an
#      output directory inside an installation location

PROGRAMS="Calendar Event"
PKG_NAME=haiku_calendar
APP_REL=apps/HaikuCalendar
# Deskbar menu entries: "<entry name>:<program>". Not the "EnhancedMail
# Calendar" and "EnhancedMail Event" of enhanced_mail test4, so the two
# packages never claim the same file.
DESKBAR_ENTRIES="Haiku Calendar:Calendar
Haiku Calendar Event:Event"
POST_INSTALL_REL=boot/post-install/haiku_calendar.sh
PRE_UNINSTALL_REL=boot/pre-uninstall/haiku_calendar.sh
DOC_REL=documentation/packages/$PKG_NAME

usage()
{
	cat <<'EOF'
usage: tools/build-package.sh --version <version> --kit-min <version>
                              --build-config <file> [--build-dir <dir>]
                              [--out <dir>] [--force] [--allow-missing]
                              [-h | --help]

Builds the haiku_calendar test package from a release build. Use
"make package", which builds the release and passes the options. The
package is never installed.

  --version <v>         package version, e.g. 0.1.0~test1-1
  --kit-min <v>         oldest kit the build accepts, e.g. 0.1.0~test5-1;
                        must start with the kEmVersionString of the kit
                        (a build check only: the kit is linked in)
  --build-config <file> the kit's BuildConfig.h the build used (release)
  --build-dir <dir>     package <dir> instead of build/release of this
                        checkout
  --out <dir>           output directory (default: build/package of this
                        checkout); holds stage/, PackageInfo and the hpkg
  --force               replace an existing hpkg of the same version
  --allow-missing       build without packaging/scripts/post-install.sh,
                        packaging/scripts/pre-uninstall.sh (their entries
                        are dropped from .PackageInfo) and
                        packaging/TESTING.txt; each omission is printed as a
                        warning
  -h, --help            this text

Exit status: 0 built, 1 a step failed, 2 usage error, 3 refused.
EOF
}

say()
{
	printf 'package: %s\n' "$*"
}

warn()
{
	printf 'package: WARNING: %s\n' "$*" >&2
}

usage_error()
{
	printf 'package: %s\n' "$*" >&2
	usage >&2
	exit 2
}

refuse()
{
	printf 'package: refused: %s\n' "$*" >&2
	exit 3
}

fail()
{
	printf 'package: FAILED: %s\n' "$*" >&2
	exit 1
}

# run <command> [args...]: prints and runs the command; fails on error.
run()
{
	printf '  %s\n' "$*"
	"$@" || fail "$*"
}

# ---- options

SRC=$(cd "$(dirname "$0")/.." && pwd) || exit 2
BUILD=$SRC/build/release
OUT=$SRC/build/package
VERSION=
KIT_MIN=
CONFIG_H=
FORCE=0
ALLOW_MISSING=0
while [ $# -gt 0 ]; do
	case $1 in
		--version|--kit-min|--build-config|--build-dir|--out)
			[ $# -ge 2 ] && [ -n "$2" ] \
				|| usage_error "$1 needs a value"
			case $1 in
				--version) VERSION=$2 ;;
				--kit-min) KIT_MIN=$2 ;;
				--build-config) CONFIG_H=$2 ;;
				--build-dir) BUILD=$2 ;;
				--out) OUT=$2 ;;
			esac
			shift
			;;
		--force) FORCE=1 ;;
		--allow-missing) ALLOW_MISSING=1 ;;
		-h|--help) usage; exit 0 ;;
		*) usage_error "unknown option '$1'" ;;
	esac
	shift
done
[ -n "$VERSION" ] || usage_error "--version is required (make package" \
	"passes it)"
[ -n "$KIT_MIN" ] || usage_error "--kit-min is required (make package" \
	"passes it)"
[ -n "$CONFIG_H" ] || usage_error "--build-config is required (make" \
	"package passes it)"
for v in "$VERSION" "$KIT_MIN"; do
	case $v in
		*[!A-Za-z0-9._~-]*) usage_error "invalid version '$v'" ;;
	esac
done

# ---- refusals: machine and tools

OS=$(uname -s)
[ "$OS" = Haiku ] || refuse "this builds on Haiku only (uname -s: $OS)"
MACHINE=$(uname -m)
# The Haiku architecture name of the machine; only these are tested.
case $MACHINE in
	x86_64) ARCH=x86_64 ;;
	arm64|aarch64) ARCH=arm64 ;;
	*) refuse "only x86_64 and arm64 are tested (uname -m: $MACHINE)" ;;
esac
command -v package >/dev/null 2>&1 \
	|| refuse "the package tool is missing (it comes with Haiku)"

# ---- refusals: the release build and its kit

[ -d "$BUILD" ] || refuse "no build in $BUILD; build the release first" \
	"(make RELEASE=1), or run make package"
BUILD=$(cd "$BUILD" && pwd) || refuse "cannot enter $BUILD"
[ -f "$CONFIG_H" ] || refuse "$CONFIG_H is missing: the kit is not built;" \
	"run make RELEASE=1"
if grep -q 'EM_DEV_BUILD' "$CONFIG_H" \
		|| ! grep -q '^#define EM_RELEASE_BUILD 1' "$CONFIG_H"; then
	refuse "$CONFIG_H is not of a release build (dev builds carry -dev" \
		"signatures and names); build it with make RELEASE=1"
fi
KIT_VERSION=$(sed -n 's/.*kEmVersionString = "\([^"]*\)".*/\1/p' "$CONFIG_H")
[ -n "$KIT_VERSION" ] || refuse "$CONFIG_H has no kEmVersionString"
# shortcut: the floor must name the kit's own version line; raise
# HC_KIT_MIN (or teach this a version compare) when the kit moves past it.
case $KIT_MIN in
	"$KIT_VERSION"|"$KIT_VERSION"-*|"$KIT_VERSION"~*) ;;
	*) refuse "--kit-min $KIT_MIN is not of the kit's version" \
		"$KIT_VERSION ($CONFIG_H)" ;;
esac

for p in $PROGRAMS; do
	[ -f "$BUILD/bin/$p" ] || refuse "$BUILD/bin/$p is missing; run" \
		"make RELEASE=1"
done

# app_sig <file>: the BEOS:APP_SIG attribute, empty when there is none.
app_sig()
{
	catattr BEOS:APP_SIG "$1" 2>/dev/null | sed -n "s/^.* : 'MIMS' : //p"
}

for p in $PROGRAMS; do
	sig=$(app_sig "$BUILD/bin/$p")
	case $sig in
		"") refuse "$BUILD/bin/$p has no signature" ;;
		*-dev) refuse "$BUILD/bin/$p has the dev signature $sig" ;;
	esac
done

if ! clean_output=$("$SRC/tools/check-release-clean.sh" "$BUILD" 2>&1); then
	printf '%s\n' "$clean_output" >&2
	refuse "the build contains dev-only code (check-release-clean failed)"
fi

# ---- refusals: the package sources

TEMPLATE=$SRC/packaging/PackageInfo.in
POST_INSTALL_SRC=$SRC/packaging/scripts/post-install.sh
PRE_UNINSTALL_SRC=$SRC/packaging/scripts/pre-uninstall.sh
TESTING_SRC=$SRC/packaging/TESTING.txt
for f in "$TEMPLATE" "$SRC/LICENSE" "$SRC/THIRD_PARTY.md"; do
	[ -f "$f" ] || refuse "$f is missing"
done
HAVE_POST_INSTALL=1
HAVE_PRE_UNINSTALL=1
HAVE_TESTING=1
[ -f "$POST_INSTALL_SRC" ] || HAVE_POST_INSTALL=0
[ -f "$PRE_UNINSTALL_SRC" ] || HAVE_PRE_UNINSTALL=0
[ -f "$TESTING_SRC" ] || HAVE_TESTING=0
for f in "$POST_INSTALL_SRC:$HAVE_POST_INSTALL" \
		"$PRE_UNINSTALL_SRC:$HAVE_PRE_UNINSTALL" \
		"$TESTING_SRC:$HAVE_TESTING"; do
	[ "${f##*:}" = 1 ] && continue
	if [ $ALLOW_MISSING -eq 1 ]; then
		warn "${f%:*} is missing; the package is built without it"
	else
		refuse "${f%:*} is missing (--allow-missing builds without it)"
	fi
done

MARKERS=$(sed -n 's/^MARKERS="\(.*\)"$/\1/p' \
	"$SRC/tools/check-release-clean.sh")
[ -n "$MARKERS" ] || fail "no MARKERS in tools/check-release-clean.sh"

# ---- output location

case $OUT in
	/*) ;;
	*) OUT=$(pwd)/$OUT ;;
esac
OUT=$(printf '%s' "$OUT" | sed 's|/*$||')
[ -n "$OUT" ] || usage_error "--out / is not an output directory"
case $OUT/ in
	/boot/system/*|/system/*|"$HOME"/config/*|/boot/home/config/*)
		refuse "$OUT is inside an installation location; the package" \
			"is built elsewhere and never installed by this script" ;;
esac
HPKG_NAME=$PKG_NAME-$VERSION-$ARCH.hpkg
HPKG=$OUT/$HPKG_NAME
STAGE=$OUT/stage
INFO=$OUT/PackageInfo
if [ -e "$HPKG" ] && [ $FORCE -ne 1 ]; then
	refuse "$HPKG exists; use --force to replace it"
fi

# ---- stage

say "staging $STAGE"
run mkdir -p "$OUT"
run rm -rf "$STAGE"
run mkdir -p "$STAGE/$APP_REL" "$STAGE/data/deskbar/menu/Applications" \
	"$STAGE/$DOC_REL"

for p in $PROGRAMS; do
	run cp -a "$BUILD/bin/$p" "$STAGE/$APP_REL/$p"
	run chmod 755 "$STAGE/$APP_REL/$p"
done
printf '%s\n' "$DESKBAR_ENTRIES" | while IFS=: read -r entry program; do
	run ln -s "../../../../$APP_REL/$program" \
		"$STAGE/data/deskbar/menu/Applications/$entry"
done || exit 1
for f in LICENSE THIRD_PARTY.md; do
	run cp -a "$SRC/$f" "$STAGE/$DOC_REL/$f"
	run chmod 644 "$STAGE/$DOC_REL/$f"
done
if [ $HAVE_TESTING -eq 1 ]; then
	run cp -a "$TESTING_SRC" "$STAGE/$DOC_REL/TESTING.txt"
	run chmod 644 "$STAGE/$DOC_REL/TESTING.txt"
fi
if [ $HAVE_POST_INSTALL -eq 1 ]; then
	run mkdir -p "$STAGE/$(dirname "$POST_INSTALL_REL")"
	run cp -a "$POST_INSTALL_SRC" "$STAGE/$POST_INSTALL_REL"
	run chmod 755 "$STAGE/$POST_INSTALL_REL"
fi
if [ $HAVE_PRE_UNINSTALL -eq 1 ]; then
	run mkdir -p "$STAGE/$(dirname "$PRE_UNINSTALL_REL")"
	run cp -a "$PRE_UNINSTALL_SRC" "$STAGE/$PRE_UNINSTALL_REL"
	run chmod 755 "$STAGE/$PRE_UNINSTALL_REL"
fi
run find "$STAGE" -type d -exec chmod 755 {} +
run chmod -R go-w "$STAGE"

# cp -a must have kept the attributes: the package stores them.
for p in $PROGRAMS; do
	[ "$(app_sig "$STAGE/$APP_REL/$p")" = "$(app_sig "$BUILD/bin/$p")" ] \
		|| fail "the staged $p lost its BEOS:APP_SIG attribute"
done

# ---- .PackageInfo

say "rendering $INFO"
# A script that is not shipped loses its entry (--allow-missing).
sed -e "s|@PACKAGE_VERSION@|$VERSION|g" \
	-e "s|@ARCH@|$ARCH|g" "$TEMPLATE" \
	| awk -v post=$HAVE_POST_INSTALL -v pre=$HAVE_PRE_UNINSTALL '
		/^post-install-scripts \{/ && post == 0 { skip = 1 }
		/^pre-uninstall-scripts \{/ && pre == 0 { skip = 1 }
		skip { if ($0 ~ /^\}/) skip = 0; next }
		{ print }' > "$INFO.tmp" \
	|| fail "cannot write $INFO"
mv -f "$INFO.tmp" "$INFO" || fail "cannot write $INFO"
if grep -q '@[A-Z_]*@' "$INFO"; then
	fail "$INFO has unreplaced placeholders"
fi

# ---- dev-only strings in the staged tree

found=0
scanned=0
for file in $(find "$STAGE" -type f | sort); do
	scanned=$((scanned + 1))
	for marker in $MARKERS; do
		if grep -aFq -- "$marker" "$file"; then
			printf "dev-only string '%s' in %s\n" "$marker" "$file" >&2
			found=1
		fi
	done
done
[ $found -eq 0 ] || fail "the staged tree contains dev-only strings"
say "staged tree clean ($scanned files scanned)"

# ---- package create

[ -e "$HPKG" ] && run rm -f "$HPKG"
say "creating $HPKG"
run package create -C "$STAGE" -i "$INFO" "$HPKG"

say "package info"
package info "$HPKG" || fail "package info $HPKG"
say "package list -a"
package list -a "$HPKG" || fail "package list -a $HPKG"
say "built $HPKG"
exit 0
