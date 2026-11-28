#!/bin/bash
# mkcard.sh <card> <image>...
# Writes a GPT to <card> (an SD card device such as /dev/sdX, or an image file)
# with one partition per image, in argument order, and copies each image raw into
# its partition. The acata block-device backend (iop/acata/src/image_bd.c) names
# partition N "sdc0pN". Images are ISOs (2048-byte sectors) or raw HDD dumps,
# e.g. from "chdman extractdvd" / "chdman extracthd".
# MKCARD_TABLE_ONLY=1 writes the partition table without copying the images.
# Needs sfdisk (util-linux). Everything on <card> is overwritten.
set -eu
CARD=$1; shift
ALIGN=2097152 # sectors: partitions start on 1 GiB boundaries
# ponytail: 1 GiB alignment wastes up to 1 GiB per image; it keeps each partition
# on whole 1 GiB chunks of a card image (tools/hostbd), use 2048 for real cards if space matters.
start=$ALIGN table="label: gpt"$'\n'
for img in "$@"; do
	sectors=$(( ($(stat -L -c %s "$img") + 511) / 512 ))
	# BDM sizes a GPT partition as last_lba - first_lba (one sector short), so add one.
	table+="start=$start, size=$((sectors + 1)), name=\"$(basename "$img")\""$'\n'
	starts+=("$start")
	start=$(( (start + sectors + 1 + ALIGN - 1) / ALIGN * ALIGN ))
done
need=$(( (start + ALIGN) * 512 )) # room for the backup GPT
if [ -f "$CARD" ] || [ ! -e "$CARD" ]; then
	[ -e "$CARD" ] && [ "$(stat -c %s "$CARD")" -ge $need ] || truncate -s $need "$CARD"
	sparse=,sparse
else
	[ "$(blockdev --getsize64 "$CARD")" -ge $need ] || { echo "$CARD: need $need bytes" >&2; exit 1; }
	sparse=
fi
printf '%s' "$table" | sfdisk -q "$CARD"
i=0
for img in "$@"; do
	echo "sdc0p$((i + 1)): $img (sector ${starts[$i]})"
	[ "${MKCARD_TABLE_ONLY:-}" ] || dd if="$img" of="$CARD" bs=1M seek=$(( starts[i] * 512 )) oflag=seek_bytes conv=notrunc$sparse status=none
	i=$((i + 1))
done
