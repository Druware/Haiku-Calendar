#!/bin/sh
# Copyright 2026, Druware.
# Distributed under the terms of the MIT License.
#
# Renders HVIF files on a Haiku machine with Haiku's own icon library
# (tools/hvifrender.cpp) and copies the PNGs back, to check the output of
# tools/svg2hvif.py by eye. Run on the Mac from anywhere in the tree. A
# development tool; nothing built or shipped depends on it.
#
# Usage: tools/hvif-render.sh [-z "<sizes>"] [-s <name>=<a.hvif>,<b.hvif>...]...
#                             <hvif dir> <png dir>
#   -z  sizes in pixels (default: "16 32 64")
#   -s  also render a stack: the listed layers, given relative to <hvif
#       dir>, drawn in order into one bitmap and written as
#       <name>-<size>.png; may be repeated
# Every *.hvif under <hvif dir> becomes <png dir>/<relative path>-<size>.png.
# Environment: EM_HVIF_HOST (required, ssh target such as user@127.0.0.1),
# EM_HVIF_PORT (default 22), EM_HVIF_KEY (ssh identity file; default: ssh's
# own choice). The Haiku side needs the development headers (g++, libbe,
# libtranslation) and a running desktop session.
#
# Uses one ssh session; on the Haiku machine it works in a fresh mktemp
# directory under /tmp and removes it afterwards. Exit status 0 when every file rendered, 1 when any
# render, the build or the copy failed, 2 on a usage error.
#
# Example (from the repository root):
#   tools/svg2hvif.py --tree artwork artwork/hvif
#   EM_HVIF_HOST=user@127.0.0.1 EM_HVIF_PORT=2222 \
#       tools/hvif-render.sh -s NoMail+Error=deskbar/Envelope-NoMail.hvif,deskbar/Badge-Error.hvif \
#       artwork/hvif /tmp/hvif-png

usage()
{
	echo "usage: $0 [-z \"<sizes>\"] [-s <name>=<a.hvif>,<b.hvif>...]... <hvif dir> <png dir>" >&2
	exit 2
}

SIZES="16 32 64"
STACKS=""
while getopts "z:s:" option; do
	case $option in
		z) SIZES=$OPTARG ;;
		s) STACKS="$STACKS $OPTARG" ;;
		*) usage ;;
	esac
done
shift $((OPTIND - 1))
[ $# -eq 2 ] || usage
HVIF_DIR=$1
PNG_DIR=$2

[ -n "$EM_HVIF_HOST" ] || { echo "$0: set EM_HVIF_HOST (e.g. user@127.0.0.1)" >&2; exit 2; }
[ -d "$HVIF_DIR" ] || { echo "$0: no such directory: $HVIF_DIR" >&2; exit 2; }
for size in $SIZES; do
	case "$size" in ""|*[!0-9]*) echo "$0: invalid size '$size'" >&2; exit 2 ;; esac
done
for stack in $STACKS; do
	case "$stack" in
		*=*) ;;
		*) echo "$0: invalid stack '$stack' (want <name>=<a.hvif>,<b.hvif>...)" >&2; exit 2 ;;
	esac
	case "$stack" in
		*[!A-Za-z0-9._+=,/-]*|*..*) echo "$0: unsupported characters in stack '$stack'" >&2; exit 2 ;;
	esac
done

TOOLS=$(cd "$(dirname "$0")" && pwd) || exit 2
SSH_OPTS="-o BatchMode=yes -o ConnectTimeout=20 -o ServerAliveInterval=30 -o ServerAliveCountMax=4 -p ${EM_HVIF_PORT:-22}"
[ -n "$EM_HVIF_KEY" ] && SSH_OPTS="$SSH_OPTS -i $EM_HVIF_KEY"

ssh_haiku()
{
	ssh $SSH_OPTS "$EM_HVIF_HOST" "$@"
}

# One ssh session does everything: the icons and the tool go in on stdin as
# a tar stream, the PNGs come back on stdout as one, logs go to stderr. The
# remote side works in a mktemp directory and removes it on exit; the render
# status travels back as out/.status.
REMOTE_SCRIPT="SIZES='$SIZES'; STACKS='$STACKS'; "'
d=$(mktemp -d /tmp/hvif-render.XXXXXX) || exit 1
trap "rm -rf \"$d\"" EXIT
cd "$d" && mkdir in out && tar -xf - -C in && mv in/hvifrender.cpp . \
	|| { echo "hvif-render: upload failed" >&2; exit 1; }
status=0
if g++ -O2 -o hvifrender hvifrender.cpp -lbe -ltranslation >&2; then
	for f in $(cd in && find . -name "*.hvif" | sort); do
		base=${f#./}; base=${base%.hvif}
		mkdir -p "out/$(dirname "$base")"
		for s in $SIZES; do
			./hvifrender icon "in/$f" $s "out/$base-$s.png" >&2 \
				|| { echo "FAIL $f $s" >&2; status=1; }
		done
	done
	for stack in $STACKS; do
		name=${stack%%=*}; args=""
		for l in $(echo "${stack#*=}" | tr "," " "); do args="$args in/$l"; done
		for s in $SIZES; do
			./hvifrender stack $s "out/$name-$s.png" $args >&2 \
				|| { echo "FAIL stack $name $s" >&2; status=1; }
		done
	done
else
	echo "hvif-render: build failed" >&2; status=1
fi
echo $status > out/.status
tar -cf - -C out .'

mkdir -p "$PNG_DIR" || exit 1
(COPYFILE_DISABLE=1 tar --no-xattrs -cf - -C "$TOOLS" hvifrender.cpp \
	-C "$(cd "$HVIF_DIR" && pwd)" .) \
	| ssh_haiku "$REMOTE_SCRIPT" \
	| tar -xf - -C "$PNG_DIR" \
	|| { echo "$0: transfer to or from $EM_HVIF_HOST failed" >&2; exit 1; }

STATUS=$(cat "$PNG_DIR/.status" 2>/dev/null)
rm -f "$PNG_DIR/.status"
echo "hvif-render: PNGs in $PNG_DIR"
[ "$STATUS" = 0 ] || exit 1
exit 0
