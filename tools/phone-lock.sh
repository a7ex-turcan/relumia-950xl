#!/usr/bin/env bash
# phone-lock.sh: the mutex for the live phone, shared by every agent on this PC (docs/multi-agent.md).
#
# The lock is a key in a local Redis (Docker container `relumia-phone-lock`, 127.0.0.1:6390). It
# expires by itself (30 min by default), so a crashed agent cannot hold the phone for ever: renew it
# during long work, and never start a flash or a reboot with less than 15 min left on it.
#
#   phone-lock.sh status                       who holds it, for how long, and the last handover note
#   phone-lock.sh acquire <name> [min] [note]  take it if free (exit 0), else print the holder (exit 1)
#   phone-lock.sh wait <name> [min] [note]     poll every 15 s until it is yours
#   phone-lock.sh renew <name> [min]           extend it, only if you hold it
#   phone-lock.sh release <name> [note]        let it go, only if you hold it; the note says the phone's
#                                              state for the next agent (OS, kernel, battery, anything odd)
#   phone-lock.sh note <name> <text>           update the handover note
#   phone-lock.sh log [n]                      the last n events (default 20)
#
# <name> is the agent's own fixed name (e.g. claude-main, perf-agent). Any Redis client works the same
# way; the raw commands are in docs/multi-agent.md.
set -u
C=${PHONE_LOCK_CONTAINER:-relumia-phone-lock}
K=phone:950xl:lock N=phone:950xl:note L=phone:950xl:log
r() { MSYS_NO_PATHCONV=1 docker exec "$C" redis-cli --no-raw "$@" | sed 's/^"\(.*\)"$/\1/; s/^(integer) //'; }
rr() { MSYS_NO_PATHCONV=1 docker exec "$C" redis-cli --raw "$@"; }
now() { date '+%Y-%m-%d %H:%M:%S'; }
ev() { r LPUSH $L "$(now) $*" >/dev/null; r LTRIM $L 0 499 >/dev/null; }
IFMINE_EXPIRE="if redis.call('get',KEYS[1])==ARGV[1] then return redis.call('expire',KEYS[1],ARGV[2]) else return 0 end"
IFMINE_DEL="if redis.call('get',KEYS[1])==ARGV[1] then return redis.call('del',KEYS[1]) else return 0 end"

cmd=${1:-status}; shift || true
case $cmd in
status)
	h=$(rr GET $K); t=$(rr TTL $K)
	if [ -n "$h" ]; then echo "held by $h, $((t / 60)) min $((t % 60)) s left"; else echo "free"; fi
	n=$(rr GET $N); [ -n "$n" ] && echo "note: $n"
	exit 0 ;;
acquire|wait)
	name=${1:?name}; min=${2:-30}; note=${3:-}
	while :; do
		if [ "$(r SET $K "$name" NX EX $((min * 60)))" = OK ]; then
			ev "$name acquired ($min min)${note:+: $note}"
			[ -n "$note" ] && r SET $N "$(now) $name: $note" >/dev/null
			echo "acquired by $name for $min min"; exit 0
		fi
		h=$(rr GET $K)
		if [ "$h" = "$name" ]; then echo "already yours ($(rr TTL $K) s left); renew to extend"; exit 0; fi
		[ "$cmd" = acquire ] && { echo "held by $h, $(rr TTL $K) s left"; n=$(rr GET $N); [ -n "$n" ] && echo "note: $n"; exit 1; }
		sleep 15
	done ;;
renew)
	name=${1:?name}; min=${2:-30}
	if [ "$(r EVAL "$IFMINE_EXPIRE" 1 $K "$name" $((min * 60)))" = 1 ]; then echo "renewed: $min min"; exit 0; fi
	echo "not yours (held by $(rr GET $K))"; exit 1 ;;
release)
	name=${1:?name}; note=${2:-}
	if [ "$(r EVAL "$IFMINE_DEL" 1 $K "$name")" = 1 ]; then
		ev "$name released${note:+: $note}"
		[ -n "$note" ] && r SET $N "$(now) $name: $note" >/dev/null
		echo "released"; exit 0
	fi
	echo "not yours (held by $(rr GET $K))"; exit 1 ;;
note)
	name=${1:?name}; shift; r SET $N "$(now) $name: $*" >/dev/null; ev "$name note: $*"; echo ok ;;
log)
	rr LRANGE $L 0 $((${1:-20} - 1)) ;;
*)
	sed -n '2,20p' "$0"; exit 2 ;;
esac
