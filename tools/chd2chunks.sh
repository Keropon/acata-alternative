#!/bin/bash
# chd2chunks.sh <hdd.chd> <out-prefix>
# Writes the HDD image as 1 GiB chunk files <out-prefix>.000, .001, ... for the
# acata HDD backend (iop/acata/src/image.c). All-zero chunks are skipped, except
# the last one, whose end gives the disk size. Needs chdman (MAME tools) in PATH.
set -eu
CHD=$1 OUT=$2
CHDMAN=${CHDMAN:-chdman}
TMP=$(mktemp)
trap 'rm -f "$TMP"' EXIT
size=$("$CHDMAN" info -i "$CHD" | sed -n 's/^Logical size: *//p' | tr -d , | cut -d' ' -f1)
CH=$((1 << 30))
n=$(( (size + CH - 1) / CH ))
echo "$size bytes, $n chunks"
for ((i = 0; i < n; i++)); do
	len=$(( size - i * CH < CH ? size - i * CH : CH ))
	"$CHDMAN" extractraw -f -i "$CHD" -o "$TMP" -isb $((i * CH)) -ib $len >/dev/null
	if [ $i -eq $((n - 1)) ] || ! cmp -s -n $len "$TMP" /dev/zero; then
		cp "$TMP" "$(printf '%s.%03d' "$OUT" $i)"
		echo "kept $i"
	fi
done
