#!/bin/sh
# Run a command with a /tmp of its own, kept in build-native/ (plorpos-7ny.51). The checks use fixed names
# under /tmp, so another worktree's run, or a full tmpfs, would fail them. Where that cannot be done (no user
# namespaces, not Linux) the command just runs.
set -u
R=$(cd "$(dirname "$0")/.." && pwd)
ns() { unshare -U --map-current-user -m --keep-caps "$@"; }
case $R in /tmp/*) exec "$@" ;; esac
command -v setpriv > /dev/null && ns true 2> /dev/null || exec "$@"
mkdir -p "$R/build-native"
d=$(mktemp -d "$R/build-native/tmp.XXXXXX") || exit 1
trap 'rm -rf "$d"' EXIT
trap 'exit 130' INT TERM
# The mounts exist only inside the namespace. PATH folders under /tmp (tool wrappers) stay reachable, and
# the capabilities the mount needed are dropped before the command, so permission checks still mean something.
ns sh -c '
	d=$1; shift
	old=$IFS; IFS=:
	for p in $PATH; do
		case $p in /tmp/*) [ ! -d "$p" ] || { mkdir -p "$d${p#/tmp}" && mount --bind "$p" "$d${p#/tmp}"; } ;; esac
	done
	IFS=$old
	mount --rbind "$d" /tmp || exit 1
	TMPDIR=/tmp exec setpriv --inh-caps=-all --ambient-caps=-all "$@"
' sh "$d" "$@"
