#!/bin/sh
# test the netstat input with a faked netstat, which prints the formats of the different
# versions. called by make check. only the formats bwm-ng was built for are tested

BWM=${BWM:-../src/bwm-ng}
case $BWM in /*) ;; *) BWM=$PWD/$BWM ;; esac
skip() { echo "$1, skipping"; exit 77; }
"$BWM" -h | grep -q 'one of:.* netstat' || skip "no netstat input"
"$BWM" -h | grep -q ', csv' || skip "no csv output"
"$BWM" -h | grep -q -e '--type' || skip "no extended stats"
TMP=$(mktemp -d) || exit 1
trap 'rm -rf "$TMP"' EXIT
: > "$TMP/empty"
failed=0

# every call with the same options gets the next file, the last one is repeated
mkdir "$TMP/bin"
cat > "$TMP/bin/netstat" <<'END'
#!/bin/sh
dir=${0%/bin/netstat}
echo "$LC_ALL $*" >> "$dir/calls"
name=$(echo "$*" | tr -d ' -')
[ "$name" = ia ] && name=i
count=$(cat "$dir/count.$name" 2> /dev/null || echo 0)
count=$((count+1))
[ -f "$dir/$name.$count" ] || count=$((count-1))
echo $count > "$dir/count.$name"
cat "$dir/$name.$count"
END
chmod +x "$TMP/bin/netstat"
PATH=$TMP/bin:$PATH
export PATH

# usage: put <options of netstat without - and spaces>, the content is read from stdin
put() {
	n=1
	while [ -f "$TMP/$1.$n" ]; do n=$((n+1)); done
	cat > "$TMP/$1.$n"
}

# usage: check <name> <expected> <options>. columns of the output are:
# iface;[bytes out;in;total;]packets out;in;total;errors out;in
check() {
	name=$1; expected=$2; shift 2
	got=$("$BWM" -i netstat -o csv -T sum -c 1 -t 10 "$@" "$TMP/empty" | cut -d';' -f2- | tr '\n' ' ')
	if [ "$got" = "$expected " ]; then
		echo "ok: $name"
	else
		echo "FAILED: $name: expected '$expected ' got '$got'"
		failed=1
	fi
	# type rate has other columns, but the same ifaces
	expected=$(echo "$expected" | tr ' ' '\n' | cut -d';' -f1)
	got=$("$BWM" -i netstat -o csv -T rate -c 1 -t 10 "$@" "$TMP/empty" | cut -d';' -f2)
	if [ "$got" = "$expected" ]; then
		echo "ok: $name, rate"
	else
		echo "FAILED: $name, rate: expected '$expected' got '$got'"
		failed=1
	fi
	rm -f "$TMP"/i*.[0-9] "$TMP"/count.*
}

# the path of netstat as option
if "$BWM" -h | grep -q 'as netstat binary'; then
	other="$TMP/it's here/netstat"
	mkdir "${other%/*}"
	printf '#!/bin/sh\ntouch "${0%%/*}/called"\n' > "$other"
	chmod +x "$other"
	echo "NETSTAT=$other" > "$TMP/conf"
	# usage: path <name> <options>
	path() {
		name=$1; shift
		"$BWM" -i netstat -o csv -c 1 -t 10 "$@" > /dev/null 2>&1
		if [ -f "${other%/*}/called" ]; then
			echo "ok: $name"
		else
			echo "FAILED: $name: $other was not called"
			failed=1
		fi
		rm -f "${other%/*}/called"
	}
	path "path as option" -n "$other" "$TMP/empty"
	path "path in config" "$TMP/conf"
fi

# look which netstat is used, this output is good enough for linux and netbsd
put i <<'END'
Name Mtu Network Address Ipkts Ierrs Opkts Oerrs Colls
Iface MTU RX-OK RX-ERR TX-OK TX-ERR
END
"$BWM" -i netstat -o csv -c 1 -t 10 "$TMP/empty" > /dev/null 2>&1
rm -f "$TMP"/i.1 "$TMP"/count.*
if [ ! -f "$TMP/calls" ]; then
	[ $failed = 0 ] || exit 1
	skip "built with a fixed path of netstat"
fi
calls=$(cat "$TMP/calls")
case $calls in
	*"-i -f inet"*) format=solaris ;;
	*-iW*) format=bsd ;;
	*-ib*) format=netbsd ;;
	*) format=linux ;;
esac
echo "testing the formats of $format"
if [ "${calls%%-*}" != "C " ]; then
	echo "FAILED: netstat was not called with LC_ALL=C"
	failed=1
fi

case $format in
linux)
	# net-tools 2.10
	for rx in 100 107; do put i <<END; done
Kernel Interface table
Iface             MTU    RX-OK RX-ERR RX-DRP RX-OVR    TX-OK TX-ERR TX-DRP TX-OVR Flg
lan              1500      $rx      $((rx-90))      5 6           2$rx      3$rx      7      8 BMRU
lo              65536        9      0      0 0             9      0      0      0 LRU
END
	check "net-tools" "lan;7;7;14;7;7 lo;0;0;0;0;0 total;7;7;14;7;7"

	# net-tools 1.60 has the column Met
	for rx in 100 107; do put i <<END; done
Kernel Interface table
Iface       MTU Met    RX-OK RX-ERR RX-DRP RX-OVR    TX-OK TX-ERR TX-DRP TX-OVR Flg
lan        1500   0      $rx      1$rx      5      6      2$rx      3$rx      7      8 BMRU
END
	check "net-tools with Met" "lan;7;7;14;7;7 total;7;7;14;7;7"

	# broken lines and no flags
	for rx in 100 107; do put i <<END; done
Kernel Interface table
Iface             MTU    RX-OK RX-ERR RX-DRP RX-OVR    TX-OK TX-ERR TX-DRP TX-OVR Flg
tun0             1500      - no statistics available -                        [NO FLAGS]
lan              1500      $rx      0      0 0             $rx      0      0      0
wan
END
	check "missing values" "tun0;0;0;0;0;0 lan;7;7;14;0;0 wan;0;0;0;0;0 total;7;7;14;0;0"
	;;
bsd)
	# the options depend on the build
	args=$(sed -n '1s/^[^-]*//p' "$TMP/calls" | tr -d ' -')
	bytes=
	case $args in *b) bytes=1 ;; esac
	# with and without Idrop, the loopback has no address
	for drop in "" "Idrop"; do
		for rx in 100 107; do
			d=${drop:+5}; dash=${drop:+-}
			put "$args" <<END
Name    Mtu Network       Address              Ipkts Ierrs $drop ${bytes:+Ibytes}    Opkts Oerrs ${bytes:+Obytes}  Coll
em0    1500 <Link#1>      02:00:00:00:00:01    $rx   1$rx  $d ${bytes:+4$rx} 2$rx  3$rx ${bytes:+5$rx}   0
em0       - 192.0.2.0/24  192.0.2.1             99     -  $dash ${bytes:+99}  99     - ${bytes:+99}     -
em1*   1500 <Link#2>      02:00:00:00:00:02    0     0  $d ${bytes:+0}  0     0 ${bytes:+0}     0
lo0   16384 <Link#3>                           $rx   0  $d ${bytes:+$rx}  $rx     0 ${bytes:+$rx}     0
END
		done
		b=${bytes:+7;7;14;}
		check "bsd${drop:+ with $drop}${bytes:+ and bytes}" \
			"em0;${b}7;7;14;7;7 lo0;${b}7;7;14;0;0 total;${bytes:+14;14;28;}14;14;28;7;7"
	done
	;;
netbsd)
	# netbsd has Ierrs and openbsd Ifail
	for names in "Ierrs Oerrs" "Ifail Ofail"; do
		for rx in 100 107; do
			put i <<END
Name    Mtu   Network     Address              Ipkts ${names% *}    Opkts ${names#* } Colls
lo0     32768 <Link>                             $rx     0      $rx     0     0
em0     1500  <Link>      02:00:00:00:00:01      1$rx     2$rx     3$rx     4$rx     0
em0     1500  192.0.2/24  192.0.2.1            99     99     99    99     0
END
			# other order and an iface which has no packets yet
			put ib <<END
Name    Mtu   Network     Address              Ibytes     Obytes
em0     1500  <Link>      02:00:00:00:00:01    5$rx       6$rx
em0     1500  192.0.2/24  192.0.2.1            99         99
new0    1500  <Link>      02:00:00:00:00:02    1$rx       1$rx
lo0     32768 <Link>                           $rx        $rx
END
		done
		check "bytes and packets with ${names% *}" "em0;7;7;14;7;7;14;7;7 lo0;7;7;14;7;7;14;0;0 total;14;14;28;14;14;28;7;7"
	done
	;;
solaris)
	for rx in 100 107; do put ifinetfinet6 <<END; done
Name  Mtu  Net/Dest      Address        Ipkts  Ierrs Opkts  Oerrs Collis Queue
lo0   8232 loopback      localhost      $rx    0     $rx    0     0      0
hme0  1500 192.0.2.0     192.0.2.1      $rx    1$rx  2$rx   3$rx  0      0
END
	check "solaris" "lo0;7;7;14;0;0 hme0;7;7;14;7;7 total;14;14;28;7;7"
	;;
esac

# nothing we know
for name in i ib iW iWb iWflink iWflinkb ifinetfinet6; do
	printf 'one two\nthree four\nlan 1 2 3\n' > "$TMP/$name.1"
done
if "$BWM" -i netstat -o csv -c 1 -t 10 "$TMP/empty" | grep -q 'unknown format'; then
	echo "ok: unknown format"
else
	echo "FAILED: unknown format is not noticed"
	failed=1
fi

exit $failed
