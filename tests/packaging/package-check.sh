#!/bin/sh
# Copyright 2026, Druware.
# Distributed under the terms of the MIT License.
#
# Checks tools/build-package.sh on the Haiku box. It builds nothing itself
# and never installs or activates a package: every package goes to --out
# under the scratch directory and is only inspected (package info, package
# list, package extract into the scratch directory). The release build is a
# fixture made here: small files with the release signatures as BEOS:APP_SIG
# attributes, and a release BuildConfig.h of the kit. The dev build of the
# tree, with the dev kit's BuildConfig.h, is the one that must be refused.
#
# A second source tree without the package scripts checks the
# --allow-missing path.
#
# Usage: package-check.sh <scratch dir> <dev build dir> <dev BuildConfig.h>
#                         <package version> <kit floor>
# Exit status: 0 all cases passed, 1 a case failed, 2 usage error.

SCRATCH=${1:-}
DEV_BUILD=${2:-}
DEV_CONFIG_H=${3:-}
VERSION=${4:-}
KIT_MIN=${5:-}
if [ -z "$SCRATCH" ] || [ -z "$DEV_BUILD" ] || [ -z "$DEV_CONFIG_H" ] \
		|| [ -z "$VERSION" ] || [ -z "$KIT_MIN" ]; then
	echo "usage: $0 <scratch dir> <dev build dir> <dev BuildConfig.h>" \
		"<package version> <kit floor>" >&2
	exit 2
fi
case $SCRATCH in
	/*) ;;
	*) echo "$0: the scratch dir must be an absolute path" >&2; exit 2 ;;
esac
SCRATCH=$(printf '%s' "$SCRATCH" | sed 's|/*$||')
case $SCRATCH in
	""|/boot|/boot/system|/boot/system/*|/system|/system/*|/boot/home|/boot/home/config|/boot/home/config/*|"$HOME"|"$HOME/config"|"$HOME/config/"*)
		echo "refusing scratch dir $SCRATCH" >&2
		exit 2
		;;
esac
if [ "$(uname -s)" != Haiku ]; then
	echo "$0: runs on Haiku only" >&2
	exit 2
fi

TOP=$(cd "$(dirname "$0")/../.." && pwd) || exit 2
PKG_NAME=haiku_calendar
# The Haiku architecture name, as tools/build-package.sh maps uname -m.
case $(uname -m) in
	arm64|aarch64) ARCH=arm64 ;;
	*) ARCH=$(uname -m) ;;
esac
HPKG_NAME=$PKG_NAME-$VERSION-$ARCH.hpkg
APP_REL=apps/HaikuCalendar
# The kEmVersionString of the fixture kit (0.1.0 of 0.1.0~test5-1).
KIT_VERSION=${KIT_MIN%%[~-]*}
PROGRAMS="Calendar Event"
DEV_SUFFIX=-dev
MARKERS=$(sed -n 's/^MARKERS="\(.*\)"$/\1/p' \
	"$TOP/tools/check-release-clean.sh")
if [ -z "$MARKERS" ]; then
	echo "$0: no MARKERS in tools/check-release-clean.sh" >&2
	exit 2
fi
export LC_ALL=C

sig_of()
{
	echo "application/x-vnd.Druware-$1"
}

rm -rf "$SCRATCH"
mkdir -p "$SCRATCH" || exit 1
SCRATCH=$(cd "$SCRATCH" && pwd -P) || exit 1
OUT=$SCRATCH/last.out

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
		echo "---- output of the last build-package.sh run:"
		sed 's/^/    /' "$OUT"
	fi
}

# build_package <source tree> [args...]: that tree's build-package.sh,
# output in $OUT, exit status in STATUS.
build_package()
{
	src=$1
	shift
	"$src/tools/build-package.sh" "$@" > "$OUT" 2>&1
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

# make_build <dir>: a fixture release build with a test runner next to the
# programs (never packaged), and a release kit BuildConfig.h in <dir>/kit.
make_build()
{
	d=$1
	mkdir -p "$d/bin" "$d/kit/EnhancedMail" || return 1
	for p in $PROGRAMS; do
		printf 'fixture %s\n' "$p" > "$d/bin/$p"
		# Group-writable on purpose: the package must not keep that.
		chmod 775 "$d/bin/$p"
		addattr -t mime BEOS:APP_SIG "$(sig_of "$p")" "$d/bin/$p" \
			|| return 1
	done
	printf 'fixture runner\n' > "$d/bin/UnitTests-calendar_shell"
	cat > "$d/kit/EnhancedMail/BuildConfig.h" <<EOF
/* Fixture for tests/packaging/package-check.sh. */
#ifndef ENHANCED_MAIL_BUILD_CONFIG_H
#define ENHANCED_MAIL_BUILD_CONFIG_H

#define EM_RELEASE_BUILD 1

static const char* const kEmVersionString = "$KIT_VERSION";

#endif
EOF
}

expected_paths()
{
	{
		echo .PackageInfo
		for d in apps $APP_REL data data/deskbar data/deskbar/menu \
				data/deskbar/menu/Applications documentation \
				documentation/packages documentation/packages/$PKG_NAME; do
			echo "$d"
		done
		for p in $PROGRAMS; do
			echo "$APP_REL/$p"
		done
		echo "data/deskbar/menu/Applications/Haiku Calendar"
		echo "data/deskbar/menu/Applications/Haiku Calendar Event"
		echo documentation/packages/$PKG_NAME/LICENSE
		echo documentation/packages/$PKG_NAME/THIRD_PARTY.md
		[ "$2" = 1 ] && echo documentation/packages/$PKG_NAME/TESTING.txt
		if [ "$1" = 1 ]; then
			echo boot
			echo boot/post-install
			echo boot/post-install/$PKG_NAME.sh
			echo boot/pre-uninstall
			echo boot/pre-uninstall/$PKG_NAME.sh
		fi
	} | sort
}

# block <PackageInfo file> <block name>: the lines inside "<name> { ... }",
# trimmed.
block()
{
	awk -v name="$2" '
		$0 ~ "^" name " \\{" { inside = 1; next }
		inside && /^\}/ { inside = 0 }
		inside { sub(/^[ \t]+/, ""); print }' "$1"
}

# check_package <source tree> <out dir> <have scripts> <have TESTING.txt>
check_package()
{
	src=$1
	out=$2
	scripts=$3
	testing=$4
	hpkg=$out/$HPKG_NAME
	stage=$out/stage
	x=$out/extract

	[ -f "$hpkg" ] || { fail "$hpkg was not built"; return; }
	expect_output "package: built $hpkg"

	expected_paths "$scripts" "$testing" > "$out/paths.expected"
	package list -p "$hpkg" | sort > "$out/paths.actual" \
		|| fail "package list -p $hpkg"
	if ! cmp -s "$out/paths.expected" "$out/paths.actual"; then
		fail "package list -p differs (- expected, + in the package):"
		diff "$out/paths.expected" "$out/paths.actual" | sed 's/^/    /'
	fi

	package list -a "$hpkg" > "$out/list-a" || fail "package list -a $hpkg"
	awk '/^[ \t]*</ { if ($1 == "<BEOS:APP_SIG") print cur; next }
		{ cur = $1 }' "$out/list-a" | sort -u > "$out/with-sig"
	for p in $PROGRAMS; do
		grep -qx -- "$p" "$out/with-sig" \
			|| fail "package list -a shows no BEOS:APP_SIG on $p"
	done

	mkdir -p "$x" || { fail "cannot create $x"; return; }
	package extract -C "$x" "$hpkg" || fail "package extract $hpkg"
	(cd "$stage" && find . | sort) > "$out/stage.list"
	(cd "$x" && find . ! -name .PackageInfo | sort) > "$out/extract.list"
	cmp -s "$out/stage.list" "$out/extract.list" \
		|| fail "the extracted tree lists other entries than the stage"
	while read -r f; do
		if [ -L "$stage/$f" ]; then
			[ -L "$x/$f" ] \
				&& [ "$(readlink "$x/$f")" = "$(readlink "$stage/$f")" ] \
				|| fail "the extracted link $f differs"
		elif [ -f "$stage/$f" ]; then
			cmp -s "$stage/$f" "$x/$f" \
				|| fail "the extracted $f is not byte-identical"
		fi
	done < "$out/stage.list"
	for p in $PROGRAMS; do
		f=$x/$APP_REL/$p
		sig=$(catattr BEOS:APP_SIG "$f" 2>/dev/null \
			| sed -n "s/^.* : 'MIMS' : //p")
		[ "$sig" = "$(sig_of "$p")" ] \
			|| fail "$p has the signature '$sig', expected $(sig_of "$p")"
		case $sig in
			*"$DEV_SUFFIX") fail "$p has the dev signature $sig" ;;
		esac
		mode=$(ls -l "$f" 2>/dev/null | cut -c1-10)
		[ "$mode" = -rwxr-xr-x ] || fail "$f has mode '$mode', expected 755"
	done
	# The Deskbar entries resolve to the programs inside the package.
	for e in "Haiku Calendar:Calendar" \
			"Haiku Calendar Event:Event"; do
		link=$x/data/deskbar/menu/Applications/${e%%:*}
		[ "$(readlink "$link")" = "../../../../$APP_REL/${e#*:}" ] \
				&& [ -f "$link" ] \
			|| fail "the Deskbar entry ${e%%:*} does not point to ${e#*:}"
	done
	if [ "$scripts" = 1 ]; then
		for f in "$x/boot/post-install/$PKG_NAME.sh" \
				"$x/boot/pre-uninstall/$PKG_NAME.sh"; do
			mode=$(ls -l "$f" 2>/dev/null | cut -c1-10)
			[ "$mode" = -rwxr-xr-x ] \
				|| fail "$f has mode '$mode', expected 755"
		done
		cmp -s "$src/packaging/scripts/post-install.sh" \
				"$x/boot/post-install/$PKG_NAME.sh" \
			|| fail "the packaged post-install script is not the source"
		cmp -s "$src/packaging/scripts/pre-uninstall.sh" \
				"$x/boot/pre-uninstall/$PKG_NAME.sh" \
			|| fail "the packaged pre-uninstall script is not the source"
	fi

	for f in $(cd "$stage" && find . -type f | sort); do
		for marker in $MARKERS; do
			grep -aFq -- "$marker" "$stage/$f" \
				&& fail "dev-only string '$marker' in the staged $f"
		done
	done

	pi=$x/.PackageInfo
	[ -f "$pi" ] || { fail "the package has no .PackageInfo"; return; }
	grep -q "^name[ 	]*$PKG_NAME\$" "$pi" || fail ".PackageInfo name"
	grep -q "^version[ 	]*$VERSION\$" "$pi" || fail ".PackageInfo version"
	grep -q '@[A-Z_]*@' "$pi" && fail ".PackageInfo has placeholders"
	block "$pi" requires > "$out/requires"
	grep -q '^haiku *>=' "$out/requires" || fail "requires lacks haiku"
	# The kit is linked in: the package must not need the daemon's package.
	grep -q 'enhanced_mail\|libenhancedmail' "$out/requires" \
		&& fail "requires names the enhanced_mail kit"
	grep -q "^architecture[ 	]*$ARCH\$" "$pi" \
		|| fail ".PackageInfo architecture is not $ARCH"
	for lib in lib:libstdc++ lib:libgcc_s; do
		grep -qx -- "$lib" "$out/requires" || fail "requires lacks $lib"
	done
	if [ "$scripts" = 1 ]; then
		[ "$(block "$pi" post-install-scripts)" = \
				"\"boot/post-install/$PKG_NAME.sh\"" ] \
			|| fail "post-install-scripts is not boot/post-install/$PKG_NAME.sh"
		[ "$(block "$pi" pre-uninstall-scripts)" = \
				"\"boot/pre-uninstall/$PKG_NAME.sh\"" ] \
			|| fail "pre-uninstall-scripts is not" \
				"boot/pre-uninstall/$PKG_NAME.sh"
	else
		grep -q '^post-install-scripts' "$pi" \
			&& fail ".PackageInfo names a post-install script not shipped"
		grep -q '^pre-uninstall-scripts' "$pi" \
			&& fail ".PackageInfo names a pre-uninstall script not shipped"
	fi
}

FIXTURE=$SCRATCH/build-release
make_build "$FIXTURE" || { echo "cannot make $FIXTURE" >&2; exit 1; }
FIXTURE_CONFIG_H=$FIXTURE/kit/EnhancedMail/BuildConfig.h

# ---- refusals

begin "the dev build of this tree is refused"
[ -f "$DEV_CONFIG_H" ] || fail "$DEV_CONFIG_H is missing (run make all first)"
build_package "$TOP" --build-dir "$DEV_BUILD" --build-config "$DEV_CONFIG_H" \
	--out "$SCRATCH/out-dev" --version "$VERSION" --kit-min "$KIT_MIN" \
	--allow-missing
expect_status 3
expect_output "is not of a release build"
[ -e "$SCRATCH/out-dev" ] && fail "$SCRATCH/out-dev was created"
end

begin "a kit floor of another kit version is refused"
build_package "$TOP" --build-dir "$FIXTURE" --build-config "$FIXTURE_CONFIG_H" \
	--out "$SCRATCH/out-kit" --version "$VERSION" --kit-min 9.9.9~test1-1 \
	--allow-missing
expect_status 3
expect_output "is not of the kit's version $KIT_VERSION"
[ -e "$SCRATCH/out-kit" ] && fail "$SCRATCH/out-kit was created"
end

# ---- the package of this tree

HAVE_SCRIPTS=0
[ -f "$TOP/packaging/scripts/post-install.sh" ] \
	&& [ -f "$TOP/packaging/scripts/pre-uninstall.sh" ] && HAVE_SCRIPTS=1
HAVE_TESTING=0
[ -f "$TOP/packaging/TESTING.txt" ] && HAVE_TESTING=1
ALLOW=
[ $HAVE_SCRIPTS = 1 ] && [ $HAVE_TESTING = 1 ] || ALLOW=--allow-missing

begin "the package of this tree (scripts $HAVE_SCRIPTS, TESTING.txt $HAVE_TESTING)"
build_package "$TOP" --build-dir "$FIXTURE" --build-config "$FIXTURE_CONFIG_H" \
	--out "$SCRATCH/out" --version "$VERSION" --kit-min "$KIT_MIN" $ALLOW
expect_status 0
[ $STATUS = 0 ] && check_package "$TOP" "$SCRATCH/out" $HAVE_SCRIPTS \
	$HAVE_TESTING
end

begin "a second build needs --force"
build_package "$TOP" --build-dir "$FIXTURE" --build-config "$FIXTURE_CONFIG_H" \
	--out "$SCRATCH/out" --version "$VERSION" --kit-min "$KIT_MIN" $ALLOW
expect_status 3
expect_output "use --force to replace it"
end

# ---- without the package scripts

NOSCRIPTS=$SCRATCH/src-noscripts
mkdir -p "$NOSCRIPTS/tools" "$NOSCRIPTS/packaging" || exit 1
cp -a "$TOP/tools/build-package.sh" "$TOP/tools/check-release-clean.sh" \
	"$NOSCRIPTS/tools/" || exit 1
cp -a "$TOP/packaging/PackageInfo.in" "$NOSCRIPTS/packaging/" || exit 1
[ $HAVE_TESTING = 1 ] && { cp -a "$TOP/packaging/TESTING.txt" \
	"$NOSCRIPTS/packaging/" || exit 1; }
cp -a "$TOP/LICENSE" "$TOP/THIRD_PARTY.md" "$NOSCRIPTS/" || exit 1

begin "without the scripts: refused unless --allow-missing"
build_package "$NOSCRIPTS" --build-dir "$FIXTURE" \
	--build-config "$FIXTURE_CONFIG_H" --out "$SCRATCH/out-noscripts" \
	--version "$VERSION" --kit-min "$KIT_MIN"
expect_status 3
expect_output "post-install.sh is missing (--allow-missing builds without it)"
[ -e "$SCRATCH/out-noscripts" ] && fail "$SCRATCH/out-noscripts was created"
end

begin "without the scripts: --allow-missing drops them and their entries"
build_package "$NOSCRIPTS" --build-dir "$FIXTURE" \
	--build-config "$FIXTURE_CONFIG_H" --out "$SCRATCH/out-noscripts" \
	--version "$VERSION" --kit-min "$KIT_MIN" --allow-missing
expect_status 0
expect_output "post-install.sh is missing; the package is built without it"
expect_output "pre-uninstall.sh is missing; the package is built without it"
[ $STATUS = 0 ] && check_package "$NOSCRIPTS" "$SCRATCH/out-noscripts" 0 \
	$HAVE_TESTING
end

echo "package-check: $((CASES - FAILURES)) passed, $FAILURES failed"
[ $FAILURES -eq 0 ]
