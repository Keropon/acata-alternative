#!/bin/bash
# dongle.sh <dongle> <acata.irx> <out dongle> <id> [<HDD partition>]
#
# Copies a CD/DVD game's dongle image and replaces its ACATA with <acata.irx>, an
# acata-alternative bd backend build, set to read the disc from APA partition <id>
# of the HDD image (disc image "hdd:<id>") and the HDD image from BDM partition
# <HDD partition> (default sdc0p2, see tools/mkcard.sh).
# For the file backend, build the driver with ACATA_CD_PATH=hdd:<id> instead and
# pass it with id "-" to copy it in unpatched.
# Needs perl and ps2vmc-tool ($PS2VMC). Works on whatever ps2vmc-tool opens (.ps2 with ECC).
set -eu
DONGLE=$1 IRX=$2 OUT=$3 ID=$4 HD=${5:-sdc0p2}
PS2VMC=${PS2VMC:-ps2vmc-tool}
export MSYS_NO_PATHCONV=1 # Git Bash: keep in-card paths such as /ACATA as they are
host() { if command -v cygpath >/dev/null; then cygpath -m "$1"; else echo "$1"; fi; }
vmc() { "$PS2VMC" "$(host "$1")" "${@:2}" >/dev/null; }
TMP=$(mktemp -d)
trap 'rm -rf "$TMP"' EXIT

if [ "$ID" = - ]; then
	cp "$IRX" "$TMP/ACATA"
else
	[ ${#ID} -le 11 ] || { echo "$ID: longer than 11 characters" >&2; exit 1; }
	[ ${#HD} -le 15 ] || { echo "$HD: longer than 15 characters" >&2; exit 1; }
	# iop/acata/src/image_bd.c: 16-byte fields holding "sdc0p1" and "sdc0p2"
	CD="hdd:$ID" HD="$HD" perl -0777 -e 'binmode STDIN; binmode STDOUT; $d = <STDIN>;
		$n = $d =~ s/sdc0p1\0{10}/pack("a16", $ENV{CD})/e + $d =~ s/sdc0p2\0{10}/pack("a16", $ENV{HD})/e;
		$n == 2 or die "$ARGV[0]: default image names not found (not a bd backend build?)\n"; print $d' "$IRX" < "$IRX" > "$TMP/ACATA"
fi
cp "$DONGLE" "$OUT"
"$PS2VMC" "$(host "$OUT")" -ls / | grep -q '^ACATA ' \
	|| { echo "$DONGLE: no ACATA file (the driver may be inside the IOPRP image)" >&2; rm -f "$OUT"; exit 1; }
vmc "$OUT" -rm /ACATA
vmc "$OUT" -in "$(host "$TMP/ACATA")" /ACATA
echo "$OUT: ACATA reads the disc from hdd:$ID"
