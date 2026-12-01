/*
# _____     ___ ____     ___ ____
#  ____|   |    ____|   |        | |____|
# |     ___|   |____ ___|    ____| |    \    PS2DEV Open Source Project.
#-----------------------------------------------------------------------
# Copyright ps2dev - http://www.ps2dev.org
# Licenced under Academic Free License version 2.0
# Review ps2sdk README & LICENSE files for further details.
*/

#include "acata_internal.h"

// Disc image served to the ATAPI side (accdvd). By default it is the backend's own
// disc image (image_disc_*). With image_cd_path "hdd:<id>" the disc is inside the HDD
// image instead: <id> is an APA partition written by hddhenshin
// (https://github.com/Keropon/hddhenshin), and the HDD itself is then hidden from
// IDENTIFY DEVICE, so a CD/DVD game sees only its drive.
//
// hddhenshin partition: an APA main partition whose sector HH_DESC_SECTOR holds
//   0x00 char magic[16]   "HDDHENSHIN"
//   0x10 u32  version     1
//   0x14 u32  data        first 512-byte sector of the ISO, from the partition start
//   0x18 u32  sectors     ISO size in 2048-byte sectors
// and the ISO follows from sector <data> on, contiguous.

#define HDD_PREFIX "hdd:"
#define APA_MAGIC 0x00415041 // 'APA\0'
#define APA_MAX_PARTS 4096
#define HH_DESC_SECTOR 0x800
#define HH_VERSION 1

static acUint32 hh_start; // first HDD sector of the ISO; 0 = not found yet
static acUint32 hh_sectors;
// apa_header_t (ps2sdk libapa.h) is two sectors; only these fields are used.
static acUint32 hh_buf[256];

static int in_hdd(void)
{
	return !strncmp(image_cd_path, HDD_PREFIX, sizeof(HDD_PREFIX) - 1);
}

int image_hd_visible(void)
{
	return !in_hdd();
}

// Walks the APA chain from the MBR at sector 0 for the partition named by image_cd_path.
static int hh_open(void)
{
	const char *id;
	acUint32 lba;
	acUint32 start;
	acUint32 length;
	int i;

	if ( hh_start )
		return 0;
	if ( image_hd_open() < 0 )
		return -6;
	id = image_cd_path + sizeof(HDD_PREFIX) - 1;
	lba = 0;
	for ( i = 0; i < APA_MAX_PARTS; i += 1 )
	{
		if ( image_hd_rw(lba, hh_buf, 2, 0) < 0 || hh_buf[1] != APA_MAGIC )
			break;
		// id[32] at 0x10, start at 0x40, length at 0x44
		if ( !strncmp((const char *)&hh_buf[4], id, 32) )
		{
			start = hh_buf[16];
			length = hh_buf[17];
			if ( image_hd_rw(start + HH_DESC_SECTOR, hh_buf, 1, 0) < 0 )
				return -6;
			if ( memcmp(hh_buf, "HDDHENSHIN\0\0\0\0\0\0", 16) || hh_buf[4] != HH_VERSION || hh_buf[5] >= length
				|| hh_buf[6] > (length - hh_buf[5]) >> 2 )
			{
				printf("acata: cd %s: not a hddhenshin partition\n", image_cd_path);
				return -6;
			}
			hh_sectors = hh_buf[6];
			hh_start = start + hh_buf[5];
			printf("acata: cd %s: %u sectors at hdd sector %u\n", image_cd_path, (unsigned int)hh_sectors, (unsigned int)hh_start);
			return 0;
		}
		// next at 0x08; the chain ends at 0 (back to the MBR)
		lba = hh_buf[2];
		if ( !lba )
			break;
	}
	printf("acata: cd %s: partition not found\n", image_cd_path);
	return -6;
}

int image_cd_open(void)
{
	return in_hdd() ? hh_open() : image_disc_open();
}

acUint32 image_cd_sectors(void)
{
	if ( !in_hdd() )
		return image_disc_sectors();
	return hh_start ? hh_sectors : 0;
}

// Reads from the disc image, without read-ahead.
static int cd_read_direct(acUint32 lba, void *buf, acUint32 count)
{
	if ( !in_hdd() )
		return image_disc_read(lba, buf, count);
#ifdef ACATA_DEBUG
	printf("acata: cd read %u+%u\n", (unsigned int)lba, (unsigned int)count);
#endif
	if ( hh_open() < 0 )
		return -6;
	if ( lba >= hh_sectors || count > hh_sectors - lba )
		return -5;
	// 2048-byte disc sectors are four 512-byte HDD sectors.
	return image_hd_rw(hh_start + (lba << 2), buf, count << 2, 0);
}

#if ACATA_READAHEAD > 0
static acUint32 ra_buf[ACATA_READAHEAD << 9]; // word-aligned for DMA
static acUint32 ra_lba;
static acUint32 ra_count; // sectors in ra_buf; 0 = empty
static acUint32 ra_next = (acUint32)-1; // sector after the previous request

int image_cd_read(acUint32 lba, void *buf, acUint32 count)
{
	acUint8 *p;
	acUint32 sectors;
	int sequential;
	int ret;

	sequential = lba == ra_next;
	ra_next = lba + count;
	p = (acUint8 *)buf;
	while ( count )
	{
		acUint32 n;

		if ( ra_count && lba >= ra_lba && lba < ra_lba + ra_count )
		{
			n = ra_lba + ra_count - lba;
			if ( n > count )
				n = count;
			memcpy(p, (acUint8 *)ra_buf + ((lba - ra_lba) << 11), n << 11);
			lba += n;
			count -= n;
			p += n << 11;
			continue;
		}
		if ( !sequential || count >= ACATA_READAHEAD )
			return cd_read_direct(lba, p, count);
		sectors = image_cd_sectors();
		if ( lba >= sectors )
			return -5;
		n = sectors - lba;
		if ( n > ACATA_READAHEAD )
			n = ACATA_READAHEAD;
		ra_count = 0;
		ret = cd_read_direct(lba, ra_buf, n);
		if ( ret < 0 )
			return ret;
		ra_lba = lba;
		ra_count = n;
	}
	return 0;
}
#else
int image_cd_read(acUint32 lba, void *buf, acUint32 count)
{
	return cd_read_direct(lba, buf, count);
}
#endif
