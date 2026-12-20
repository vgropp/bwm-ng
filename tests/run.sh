#!/bin/sh
# simple regression tests, uses faked /proc files. called by make check

BWM=${BWM:-../src/bwm-ng}
TMP=$(mktemp -d) || exit 1
trap 'rm -rf "$TMP"' EXIT
failed=0

# not available in all builds
"$BWM" -h | grep -q 'one of:.* proc' || { echo "no proc input, skipping"; exit 77; }
"$BWM" -h | grep -q ', csv' || { echo "no csv output, skipping"; exit 77; }

# usage: check <name> <expected> <got>
check() {
	if [ "$2" = "$3" ]; then
		echo "ok: $1"
	else
		echo "FAILED: $1: expected '$2' got '$3'"
		failed=1
	fi
}

# usage: netdev <file> [<iface> <bytes>]...
netdev() {
	out=$1; shift
	{
		echo "Inter-|   Receive  |  Transmit"
		echo " face |bytes packets errs drop fifo frame compressed multicast|bytes packets errs drop fifo colls carrier compressed"
		while [ $# -gt 0 ]; do
			echo "  $1: $2 10 0 0 0 0 0 0 $2 10 0 0 0 0 0 0"
			shift 2
		done
	} > "$out.new"
	mv -f "$out.new" "$out"
}

# an empty config file, so the one of the user is not used
: > "$TMP/empty"

names() { cut -d';' -f2 | tr '\n' ' '; }

# column 7 of type rate is bytes_out since last output
# usage: delta <case> <iface>
delta() { grep ";$2;" "$TMP/$1.out" | tail -n 1 | cut -d';' -f7; }

# start bwm-ng with 2 outputs, change the procfile in between. runs in background
# start values are above 32bit, else a reset looks like a wrap on 32bit systems
# usage: change <case> <new ifaces> -- <options>
change() {
	name=$1; shift
	ifaces=
	while [ "$1" != "--" ]; do ifaces="$ifaces $1"; shift; done
	shift
	netdev "$TMP/$name" lan 5000000000 wan 5000000000
	"$BWM" -f "$TMP/$name" -o csv -c 2 -t 2000 "$@" "$TMP/empty" > "$TMP/$name.out" &
	( sleep 3; netdev "$TMP/$name" $ifaces ) &
}

if "$BWM" -h | grep -q CONFIGFILE; then
	netdev "$TMP/net" lo 1000 lan 1000 nosuchif 1000
	printf 'ALLIF=0\nINTERFACES=lan\n' > "$TMP/conf"
	check "ALLIF=0" "lan total " "$("$BWM" -f "$TMP/net" -o csv -c 1 -t 10 "$TMP/conf" | names)"
	echo "ALLIF=2" > "$TMP/conf"
	check "ALLIF=2" "lo lan nosuchif total " "$("$BWM" -f "$TMP/net" -o csv -c 1 -t 10 "$TMP/conf" | names)"
fi

change total lan 5000000100 wan 5000000050 -- -a 2
change busy lan 5000000100 wan 5000000500 -- -a 2 -s total
change reset lan 100 wan 5000000050 -- -a 2
change gone wan 5000000050 -- -a 2
change hidden lan 5000000100 wan 5000000050 -- -a 0 -I lan -S 0
change sumhidden lan 5000000100 wan 5000000050 -- -a 0 -I lan -S 1

if "$BWM" -h | grep -q max-bandwidth; then
	"$BWM" -o csv -c 1 --min-bandwidth 100 --max-bandwidth 50 "$TMP/empty" > /dev/null
	check "min-bandwidth above max-bandwidth" 1 $?
fi

# the disk files can only be set if there are long options
disk=
if "$BWM" -h | grep -q 'one of:.* disk' && "$BWM" --version > /dev/null; then
	disk=1
	"$BWM" -i disk -o csv -c 1 -t 10 "$TMP/empty" --diskstatsfile "$TMP/none" --partitionsfile "$TMP/none" > /dev/null
	check "missing diskstats" 1 $?
	echo "8 0 sda 100 100 800 0 100 0 800 0 0 0 0" > "$TMP/disk"
	"$BWM" -i disk -o csv -c 2 -t 2000 "$TMP/empty" --diskstatsfile "$TMP/disk" > "$TMP/disk.out" &
	(
		sleep 3
		echo "8 0 sda 110 105 880 0 100 0 800 0 0 0 0" > "$TMP/disk.new"
		mv -f "$TMP/disk.new" "$TMP/disk"
	) &
fi
if "$BWM" -h | grep -q rtacctfile && "$BWM" --version > /dev/null; then
	# 256 realms with 4 counters of 32bit, use the same value for all bytes to not depend on the endianness
	realms() {
		dd if=/dev/zero bs=16 count=200 2> /dev/null
		printf "$1$1$1$1"
		dd if=/dev/zero bs=16 count=55 2> /dev/null
	}
	realms '\001\001\001\001' > "$TMP/rtacct"
	"$BWM" -i rtacct --rtacctfile "$TMP/rtacct" -o csv -c 2 -t 2000 "$TMP/empty" > "$TMP/rtacct.out" &
	(
		sleep 3
		realms '\002\002\002\002' > "$TMP/rtacct.new"
		mv -f "$TMP/rtacct.new" "$TMP/rtacct"
	) &
	"$BWM" -i rtacct --rtacctfile "$TMP/empty" -o csv -c 1 -t 10 "$TMP/empty" > /dev/null
	check "broken rtacct" 1 $?
fi
wait

[ ! -f "$TMP/rtacct" ] || check "rtacct" "realm200 total 16843009" "$(tail -n 2 "$TMP/rtacct.out" | names)$(delta rtacct total)"
check "total" 150 "$(delta total total)"
check "counter reset" 0 "$(delta reset lan)"
check "total on counter reset" 50 "$(delta reset total)"
check "total if interface is gone" 50 "$(delta gone total)"
check "total without hidden" 100 "$(delta hidden total)"
check "total with hidden" 150 "$(delta sumhidden total)"
# column 11 is packets_in since last output
[ -z "$disk" ] || check "disk reads" 10 "$(grep ';sda;' "$TMP/disk.out" | tail -n 1 | cut -d';' -f11)"

check "sort by list" "wan lan total " "$("$BWM" -f "$TMP/total" -o csv -c 1 -t 10 -a 0 -I wan,lan -s list "$TMP/empty" | names)"
netdev "$TMP/net" eth10 1 eth2 1 br0 1
check "sort by name" "br0 eth2 eth10 total " "$("$BWM" -f "$TMP/net" -o csv -c 1 -t 10 -a 2 -s name "$TMP/empty" | names)"
check "sort by total" "wan lan total " "$(tail -n 3 "$TMP/busy.out" | names)"

# broken input and options
netdev "$TMP/net"
printf '  lan:\n:\n' >> "$TMP/net"
check "incomplete lines" "lan unknown total " "$("$BWM" -f "$TMP/net" -o csv -c 1 -t 10 -a 2 "$TMP/empty" | names)"
if "$BWM" -h | grep -q avglength; then
	check "huge timeout" 1 "$("$BWM" -f "$TMP/net" -o plain -c 1 -t 4294967296 -A 99999999999 "$TMP/empty" | grep -c 'avglength needs')"
fi
netdev "$TMP/net" "$(printf 'l\033[2Jn')" 1000
check "control chars in name" "l?[2Jn total " "$("$BWM" -f "$TMP/net" -o csv -c 1 -t 10 -a 2 "$TMP/empty" | names)"
if "$BWM" -h | grep -q 'plain.*, html'; then
	netdev "$TMP/net" '<b>&"' 1000
	check "html" 1 "$("$BWM" -f "$TMP/net" -o html -t 10 -a 2 "$TMP/empty" | grep -c '>          &lt;b&gt;&amp;&quot;:<')"
fi

netdev "$TMP/net" lan 1000
"$BWM" -f "$TMP/net" -o csv -c 1 -t 10 -F "$TMP/outfile" "$TMP/empty"
check "outfile" 1 "$(grep -c ';total;' "$TMP/outfile")"

if "$BWM" -h | grep -q ', json'; then
	netdev "$TMP/net" 'a"b' 1000
	check "json" '{"timestamp":0,"interface":"a\"b","type":"rate","bytes":{"in":0.00,"out":0.00,"total":0.00},"packets":{"in":0.00,"out":0.00,"total":0.00},"errors":{"in":0.00,"out":0.00,"total":0.00}}' \
		"$("$BWM" -f "$TMP/net" -a 2 -o json -c 1 -t 10 "$TMP/empty" | sed -n '1s/:[0-9.]*,/:0,/p')"
fi

exit $failed
