#!/bin/sh
# test the rtacct input with a real route realm. uses an own network namespace,
# so there is no need to be root and the routes of the system are not changed.
# called by make check, to watch it use: tests/rtacct.sh show

BWM=${BWM:-$(dirname "$0")/../src/bwm-ng}
skip() { echo "$1, skipping"; exit 77; }

if [ "$1" != "inside" ]; then
	"$BWM" -h | grep -q 'one of:.* rtacct' || skip "no rtacct input"
	"$BWM" -h | grep -q ', csv' || skip "no csv output"
	[ -r /proc/net/rt_acct ] || skip "kernel without route realms"
	for tool in unshare ip mount bash; do
		command -v $tool > /dev/null || skip "no $tool"
	done
	user=-r
	[ "$(id -u)" = 0 ] && user=
	unshare $user -n -m true 2> /dev/null || skip "not allowed to create a namespace"
	TMP=$(mktemp -d) || exit 1
	trap 'rm -rf "$TMP"' EXIT
	BWM=$BWM TMP=$TMP unshare $user -n -m "$0" inside "$1"
	exit $?
fi

# from here on we are in the namespace
: > "$TMP/empty"
echo "200 testrealm" > "$TMP/realms"
# the first one which exists is used by bwm-ng
for file in /etc/iproute2/rt_realms /usr/share/iproute2/rt_realms; do
	[ -f $file ] && break
done
name=realm200
[ -f $file ] && mount --bind "$TMP/realms" $file 2> /dev/null && name=testrealm
ip link set lo up 2> /dev/null &&
	ip route add local 192.0.2.0/24 dev lo table local realm 200 2> /dev/null ||
	skip "not allowed to add a route with realm"

# 5 packets with 34 bytes (20 ip, 8 udp and 6 data). nobody listens there, so each
# one is answered with an icmp error of 62 bytes. makes 10 packets with 480 bytes
send() { bash -c 'for i in 1 2 3 4 5; do echo hello > /dev/udp/192.0.2.1/9; done' 2> /dev/null; }

if [ "$2" = "show" ]; then
	while sleep 0.2; do send; done &
	"$BWM" -i rtacct "$TMP/empty"
	kill $!
	exit 0
fi

# unused realms are not shown, so use it once before
send
"$BWM" -i rtacct -o csv -c 2 -t 2000 "$TMP/empty" > "$TMP/out" &
sleep 3
send
wait $!
# name, bytes_out and packets_out since last output
got=$(grep ";$name;" "$TMP/out" | tail -n 1 | cut -d';' -f2,7,12)
if [ "$got" = "$name;480;10" ]; then
	echo "ok: $got"
else
	echo "FAILED: expected '$name;480;10' got '$got'"
	cat "$TMP/out"
	exit 1
fi
