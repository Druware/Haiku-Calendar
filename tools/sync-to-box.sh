#!/bin/sh
# Copyright 2026, Druware.
# Distributed under the terms of the MIT License.
#
# Copies the working tree to the Haiku box and runs make there
# (docs/design/phase2.md section 2.3). Run on the Mac from anywhere in the
# tree.
#
# Usage: tools/sync-to-box.sh [-p <pkg>] [-t "<make targets>"]
#   -p  scratch name; the tree goes to $EM_BOX_ROOT/build/hc-<pkg>/ on the box
#       (default: scratch). Each implementer uses its own name.
#   -t  make targets (default: "all test")
# Environment: EM_BOX (default user@192.168.68.44; the box's address is
# DHCP-assigned and may move: set EM_BOX), EM_BOX_KEY (default
# ~/.ssh/id_ed25519_haiku), EM_BOX_ROOT (the box-side root, default
# /Data/Sources; the same default as tests/integration/lib.sh).
#
# Everything in the destination except its build/ directory is replaced, so
# deleted files do not linger. build/, .git and agent files are not copied.
# The exit status is the one of make on the box; 1 if the copy fails (also
# when the connection dies during it).
#
# Only sources are replaced here. The programs in build/ are written by make,
# whose link steps rename a new binary into place: Tracker may have the
# Calendar loaded for its replicants, and overwriting a loaded executable in
# place crashes it (docs/design/replicants.md section 6).

PKG=scratch
TARGETS="all test"
while getopts "p:t:" option; do
	case $option in
		p) PKG=$OPTARG ;;
		t) TARGETS=$OPTARG ;;
		*) echo "usage: $0 [-p <pkg>] [-t \"<make targets>\"]" >&2; exit 2 ;;
	esac
done

case "$PKG" in
	""|*[!A-Za-z0-9._-]*|.*)
		echo "$0: invalid package name '$PKG'" >&2
		exit 2
		;;
esac

BOX=${EM_BOX:-user@192.168.68.44}
KEY=${EM_BOX_KEY:-$HOME/.ssh/id_ed25519_haiku}
DEST="${EM_BOX_ROOT:-/Data/Sources}/build/hc-$PKG"
ROOT=$(cd "$(dirname "$0")/.." && pwd) || exit 2
# Keepalives: when the box drops off the network, ssh gives up after about
# two minutes (and the tar pipe with it) instead of hanging forever. The
# same options as BOX_SSH_OPTS in tests/integration/lib.sh.
BOX_SSH_OPTS="-o BatchMode=yes -o ConnectTimeout=20 -o ServerAliveInterval=30 -o ServerAliveCountMax=4"

ssh_box()
{
	ssh -i "$KEY" $BOX_SSH_OPTS "$BOX" "$@"
}

echo "sync-to-box: $ROOT -> $BOX:$DEST"
(cd "$ROOT" && COPYFILE_DISABLE=1 tar --no-xattrs \
	--exclude=.git --exclude=build --exclude=CLAUDE.md \
	--exclude=CLAUDE.local.md --exclude=AGENTS.md --exclude=AGENTS.local.md \
	--exclude=.claude -cf - .) \
	| ssh_box "mkdir -p $DEST && cd $DEST \
		&& find . -mindepth 1 -maxdepth 1 ! -name build -exec rm -rf {} + \
		&& tar -xf -" || exit 1

echo "sync-to-box: make $TARGETS"
ssh_box "cd $DEST && make $TARGETS"
