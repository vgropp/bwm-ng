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
	check "optional value after config" "lo lan total " "$("$BWM" -f "$TMP/net" -o csv -c 1 -t 10 "$TMP/conf" -a | names)"
	if "$BWM" --version > /dev/null; then
		check "long optional value after config" "lo lan total " "$("$BWM" -f "$TMP/net" -o csv -c 1 -t 10 "$TMP/conf" --allif | names)"
	fi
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
	for name in cciss/c0d0 cciss/c0d1 cciss/c0d1p1 etherd/e0.1; do
		echo "8 0 $name 100 100 800 0 100 0 800 0 0 0 0"
	done > "$TMP/disk"
	check "disk names with slash" "cciss/c0d0 cciss/c0d1 cciss/c0d1p1 etherd/e0.1 total " \
		"$("$BWM" -i disk -o csv -c 1 -t 10 -a 2 "$TMP/empty" --diskstatsfile "$TMP/disk" | names)"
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

# all outputs with the same change of the counters. sum is used, as the other types depend on the time
if "$BWM" -h | grep -q -e --type; then
	# usage: outnet <file> <values of lan>
	outnet() {
		netdev "$TMP/$1" wan 5000000000
		echo "  lan:$2" >> "$TMP/$1"
	}
	outnet out "5000000000 100 10 0 0 0 0 0 6000000000 200 20 0 0 0 0 0"
	outnet out.new "5000001536 107 13 0 0 0 0 0 9221225472 205 21 0 0 0 0 0"
	# usage: output <case> <options>
	output() {
		name=$1; shift
		"$BWM" -f "$TMP/out" -c 1 -t 4000 -a 2 "$@" "$TMP/empty" > "$TMP/out.$name" &
	}
	output csv -o csv -T sum
	output rate -o csv -T rate
	output max -o csv -T max
	output avg -o csv -T avg
	output json -o json -T sum
	output html -o html -T sum
	output htmlheader -o html -T sum -H 1 -R 7
	output bytes -o plain -T sum
	output bits -o plain -T sum -u bits
	output packets -o plain -T sum -u packets
	output errors -o plain -T sum -u errors
	output dynbytes -o plain -T sum -d 1
	output dynbits -o plain -T sum -d 1 -u bits
	if [ -n "$disk" ]; then
		cat > "$TMP/parts" <<END
   8       0 sda 100 5 800 1 200 6 1600 1 0 1 1 0 0 0 0 0 0
   7       0 loop0 1 0 8 0 0 0 0 0 0 0 0 0 0 0 0 0 0
   8       1 sda1 10 80 20 160
END
		cat > "$TMP/parts.new" <<END
   8       0 sda 103 9 810 1 205 9 1604 1 0 1 1 0 0 0 0 0 0
   7       0 loop0 9 0 99 0 0 0 0 0 0 0 0 0 0 0 0 0 0
   8       1 sda1 11 82 22 163
END
		output parts -i disk --diskstatsfile "$TMP/parts" -o csv -T sum
		output diskplain -i disk --diskstatsfile "$TMP/parts" -o plain -T sum -u packets
	fi
	if [ -n "$disk" ] && "$BWM" -h | grep -q partitionsfile; then
		# linux 2.4, the values are in the file stat of the same directory
		mkdir "$TMP/old" "$TMP/old.new"
		printf 'major minor  #blocks  name\n\n   8     0  1000 sda\n   8     1  500 sda1\n' > "$TMP/old/partitions"
		echo "disk_io: (3,0):(1,1,1,1,1) (8,0):(300,100,800,200,1600) " > "$TMP/old/stat"
		echo "disk_io: (3,0):(9,9,9,9,9) (8,0):(308,103,810,205,1604) " > "$TMP/old/stat.new"
		output partitions -i disk --diskstatsfile "$TMP/none" --partitionsfile "$TMP/old/partitions" -o csv -T sum
	fi
	(
		sleep 2
		for file in out parts old/stat; do
			[ ! -f "$TMP/$file.new" ] || mv -f "$TMP/$file.new" "$TMP/$file"
		done
	) &
fi
# there should be only one screen, not an endless loop without delay
if "$BWM" -h | grep -q ', curses'; then
	( TERM=vt100 "$BWM" -f "$TMP/total" -o curses -t 20000 "$TMP/empty" < /dev/null > "$TMP/curses.out" 2>&1 & pid=$!; sleep 2; kill $pid; wait $pid )
	check "curses without stdin" ok "$(size=$(wc -c < "$TMP/curses.out"); [ $size -lt 50000 ] && echo ok || echo $size)"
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

if [ -f "$TMP/out.csv" ]; then
	# without the timestamp
	csv() { cut -d';' -f2- "$TMP/out.$1" | tr '\n' ' '; }
	check "csv sum" "wan;0;0;0;0;0;0;0;0 lan;3221225472;1536;3221227008;5;7;12;1;3 total;3221225472;1536;3221227008;5;7;12;1;3 " "$(csv csv)"

	# the rate depends on the time, so only check if it is close to 4 seconds. avg has two items, the first one is 0
	# usage: near <name> <case> <column> <expected>
	near() { check "$1" ok "$(awk -F';' -v c="$3" -v e="$4" '$2=="lan" {print ($c>e*0.8 && $c<e*1.05) ? "ok" : $c}' "$TMP/out.$2")"; }
	near "csv rate" rate 3 805306368
	near "csv rate bits" rate 17 6442450944
	near "csv max" max 3 805306368
	near "csv avg" avg 3 402653184
	check "csv rate counters" "1536;3221225472;7;5;3;1;12288;25769803776" "$(grep ';lan;' "$TMP/out.rate" | cut -d';' -f6,7,11,12,15,16,20,21)"

	if "$BWM" -h | grep -q ', json'; then
		check "json sum" '"interface":"lan","type":"sum","bytes":{"in":1536,"out":3221225472,"total":3221227008},"packets":{"in":7,"out":5,"total":12},"errors":{"in":3,"out":1,"total":4}}' \
			"$(sed -n '2s/^{"timestamp":[0-9]*\.[0-9]*,//p' "$TMP/out.json")"
	fi
	if "$BWM" -h | grep -q 'plain.*, html'; then
		check "html sum" '<tr><td class="bwm-ng-name">            lan:</td><td class="bwm-ng-in"><span class="bwm-ng-error">           1.50 KB  </span> </td><td class="bwm-ng-out"><span class="bwm-ng-error">     3145728.00 KB  </span> </td><td class="bwm-ng-total"><span class="bwm-ng-error">     3145729.50 KB  </span></td></tr>' \
			"$(grep 'lan:' "$TMP/out.html")"
		check "html without header" 0 "$(grep -c '<html>' "$TMP/out.html")"
		check "html header" "1 1 1" "$(for tag in '<html>' 'CONTENT="7"' '</html>'; do grep -c "$tag" "$TMP/out.htmlheader"; done | tr '\n' ' ' | sed 's/ $//')"
	fi

	# usage: plain <case> <expected values of lan>
	plain() { check "plain $1" "            lan:$2" "$(grep 'lan:' "$TMP/out.$1")"; }
	plain bytes "           1.50 KB        3145728.00 KB        3145729.50 KB  "
	plain bits "          12.29 kb       25769803.78 kb       25769816.06 kb  "
	plain packets "            7.00 P               5.00 P              12.00 P  "
	plain errors "            3.00 E               1.00 E               4.00 E  "
	plain dynbytes "           1.50 KB              3.00 GB              3.00 GB  "
	plain dynbits "          12.29 kb             25.77 Gb             25.77 Gb  "

	if [ -n "$disk" ]; then
		# sectors have 512 bytes, merged requests are no errors, loop devices are skipped
		check "disk with old partition" "sda;2048;5120;7168;5;3;8;0;0 sda1;1536;1024;2560;2;1;3;0;0 total;3584;6144;9728;7;4;11;0;0 " "$(csv parts)"
		check "disk plain" "            sda:            3.00 #               5.00 #               8.00 #  " "$(grep 'sda:' "$TMP/out.diskplain")"
	fi
	[ ! -f "$TMP/out.partitions" ] || check "disk of linux 2.4" "sda;2048;5120;7168;5;3;8;0;0 total;2048;5120;7168;5;3;8;0;0 " "$(csv partitions)"
fi

# config file: spaces, unknown keys and comments are fine, the command line wins
if "$BWM" -h | grep -q CONFIGFILE; then
	netdev "$TMP/net" lan 1000 eth1 1000 "eth0" 1000
	cat > "$TMP/conf" <<END
# OUTPUT=plain
no value
unknown=1

  output = none
count=1
TIMEOUT=10
PROCFILE=$TMP/net
CSVCHAR=,
ALLIF=0
INTERFACES=%lan
SUMHIDDEN=1
SORT=name
END
	printf '\tOUTPUT=CSV  \n' >> "$TMP/conf"
	check "config" "eth0 eth1 total " "$("$BWM" "$TMP/conf" -a 2 | cut -d, -f2 | tr '\n' ' ')"
	check "config and options" "eth1 eth0 total " "$("$BWM" -C ';' "$TMP/conf" -a 2 -s none | names)"
	for option in OUTPUT INPUT SORT; do
		echo "$option=nosuchvalue" > "$TMP/conf"
		"$BWM" "$TMP/conf" -f "$TMP/net" -c 1 -t 10 > /dev/null
		check "config with invalid $option" 1 $?
	done
fi

# options
netdev "$TMP/net" lan 1000 wan 1000
check "blacklist" "wan total " "$("$BWM" -f "$TMP/net" -o csv -c 1 -t 10 -a 2 -I %LAN "$TMP/empty" | names)"
check "count 0 skips the first output" 1 "$( ("$BWM" -f "$TMP/net" -o csv -c 0 -t 1500 "$TMP/empty" & pid=$!; sleep 2; kill $pid; wait $pid) | grep -c total)"
for option in "-o nosuchvalue" "-i nosuchvalue" "-s nosuchvalue" "-X"; do
	"$BWM" "$TMP/empty" -f "$TMP/net" -c 1 $option > /dev/null
	check "invalid option $option" 1 $?
done

"$BWM" -t > /dev/null
check "missing value" 1 $?
check "missing optional value" "lan wan total " "$("$BWM" -f "$TMP/net" -o csv -c 1 -t 10 -I lan,wan -s none -S | names)"

# broken files
echo "nothing useful" > "$TMP/broken"
"$BWM" -f "$TMP/broken" -o csv -c 1 -t 10 "$TMP/empty" > /dev/null
check "too short procfile" 1 $?
printf 'a\nb\nno colon\n' > "$TMP/broken"
"$BWM" -f "$TMP/broken" -o csv -c 1 -t 10 "$TMP/empty" > /dev/null
check "procfile without colon" 1 $?
if [ -n "$disk" ]; then
	"$BWM" -i disk --diskstatsfile "$TMP/broken" -o csv -c 1 -t 10 "$TMP/empty" > /dev/null
	check "broken diskstats" 1 $?
fi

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
