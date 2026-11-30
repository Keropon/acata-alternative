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

// Disc and HDD images are plain files opened through ioman, so any registered
// ioman device works ("host:" under PCSX2, or a device driver loaded earlier).
// ioman lseek takes a signed 32-bit offset, so the HDD image is split into
// 1 GiB chunk files named <prefix>.000, <prefix>.001, ... A missing chunk reads
// as zeros, which lets an all-zero region of a sparse dump be left out.
#define HD_CHUNK_SECTORS (1u << 21) // 1 GiB in 512-byte sectors
#define HD_CHUNK_MAX 128 // 128 GiB, the 28-bit LBA limit

#ifdef ACATA_MMCE
// MMCE backend (mmce.c): the same files on the SD card of an MMCE device.
int mmce_open(const char *path, int flags);
int mmce_close(int fd);
int mmce_read(int fd, void *buf, int size);
int mmce_write(int fd, void *buf, int size);
int mmce_lseek(int fd, int offset, int whence);
int mmce_read_sector(int fd, acUint32 lba, void *buf, acUint32 count);
acUint32 mmce_disc_sectors(int fd);
#define open(path, flags) mmce_open(path, flags)
#define close mmce_close
#define read mmce_read
#define write mmce_write
#define lseek mmce_lseek
#ifndef ACATA_CD_PATH
#define ACATA_CD_PATH "mmce0:/acata/cd.iso"
#endif
#ifndef ACATA_HD_PATH
#define ACATA_HD_PATH "mmce0:/acata/hdd"
#endif
#endif

#ifndef ACATA_CD_PATH
#define ACATA_CD_PATH "host:acata/cd.iso"
#endif
#ifndef ACATA_HD_PATH
#define ACATA_HD_PATH "host:acata/hdd"
#endif

const char *image_cd_path = ACATA_CD_PATH;
const char *image_hd_path = ACATA_HD_PATH;

static int cd_fd = -1;
static acUint32 cd_sectors;

static int hd_fd = -1;
static int hd_chunk = -1;
static acUint32 hd_sectors;

static int image_open_chunk(int chunk, int mode)
{
	char path[128];

	sprintf(path, "%s.%03d", image_hd_path, chunk);
	return open(path, mode);
}

int image_disc_open(void)
{
	int size;

	if ( cd_fd >= 0 )
		return 0;
	// warning: opened on first use and retried on every later request until it works;
	// a device driver that registers later is picked up without a module option.
	cd_fd = open(image_cd_path, O_RDONLY);
	if ( cd_fd < 0 )
		return -6;
#ifdef ACATA_MMCE
	(void)size;
	cd_sectors = mmce_disc_sectors(cd_fd);
#else
	size = lseek(cd_fd, 0, SEEK_END);
	cd_sectors = size > 0 ? (acUint32)size >> 11 : 0;
#endif
	printf("acata: cd %s: %u sectors\n", image_cd_path, (unsigned int)cd_sectors);
	return 0;
}

acUint32 image_disc_sectors(void)
{
	return cd_sectors;
}

int image_disc_read(acUint32 lba, void *buf, acUint32 count)
{
#ifdef ACATA_DEBUG
	printf("acata: cd read %u+%u\n", (unsigned int)lba, (unsigned int)count);
#endif
	if ( image_disc_open() < 0 )
		return -6;
	if ( lba >= cd_sectors || count > cd_sectors - lba )
		return -5;
#ifdef ACATA_MMCE
	return mmce_read_sector(cd_fd, lba, buf, count);
#endif
	// warning: one file with a signed 32-bit offset, so discs up to 2 GiB; a larger
	// DVD needs the HDD chunk scheme.
	if ( lseek(cd_fd, lba << 11, SEEK_SET) < 0 || read(cd_fd, buf, count << 11) != (int)(count << 11) )
		return -5;
	return 0;
}

int image_hd_open(void)
{
	int chunk;
	int fd;
	int size;

	if ( hd_sectors )
		return 0;
	// The image size is the end of the highest-numbered chunk present.
	for ( chunk = HD_CHUNK_MAX - 1; chunk >= 0; chunk -= 1 )
	{
		fd = image_open_chunk(chunk, O_RDONLY);
		if ( fd < 0 )
			continue;
		size = lseek(fd, 0, SEEK_END);
		close(fd);
		hd_sectors = chunk * HD_CHUNK_SECTORS + (size > 0 ? (acUint32)size >> 9 : 0);
		printf("acata: hdd %s.*: %u sectors\n", image_hd_path, (unsigned int)hd_sectors);
		return hd_sectors ? 0 : -6;
	}
	return -6;
}

acUint32 image_hd_sectors(void)
{
	return hd_sectors;
}

// Selects the chunk holding the sector; returns 0 for a missing chunk on reads.
static int image_hd_select(int chunk, int write)
{
	if ( chunk == hd_chunk && hd_fd >= 0 )
		return 1;
	if ( hd_fd >= 0 )
		close(hd_fd);
	hd_chunk = chunk;
	hd_fd = image_open_chunk(chunk, write ? (O_RDWR | O_CREAT) : O_RDWR);
	if ( hd_fd < 0 && !write )
		hd_fd = image_open_chunk(chunk, O_RDONLY);
	if ( hd_fd < 0 )
		return write ? -5 : 0;
	return 1;
}

int image_hd_rw(acUint32 lba, void *buf, acUint32 count, int wr)
{
	acUint8 *p;

#ifdef ACATA_DEBUG
	printf("acata: hdd %s %u+%u\n", wr ? "write" : "read", (unsigned int)lba, (unsigned int)count);
#endif
	if ( image_hd_open() < 0 )
		return -6;
	if ( lba >= hd_sectors || count > hd_sectors - lba )
		return -5;
	p = (acUint8 *)buf;
	while ( count )
	{
		acUint32 off;
		acUint32 n;
		int ret;

		off = lba % HD_CHUNK_SECTORS;
		n = HD_CHUNK_SECTORS - off;
		if ( n > count )
			n = count;
		ret = image_hd_select(lba / HD_CHUNK_SECTORS, wr);
		if ( ret < 0 )
			return ret;
		if ( ret > 0 && lseek(hd_fd, off << 9, SEEK_SET) < 0 )
			return -5;
		if ( wr )
		{
			if ( write(hd_fd, p, n << 9) != (int)(n << 9) )
				return -5;
		}
		else
		{
			ret = ret > 0 ? read(hd_fd, p, n << 9) : 0;
			if ( ret < 0 )
				return -5;
			// A chunk shorter than 1 GiB (or missing) ends in zeros.
			if ( (acUint32)ret < (n << 9) )
				memset(p + ret, 0, (n << 9) - ret);
		}
		lba += n;
		count -= n;
		p += n << 9;
	}
	return 0;
}

#ifndef ACATA_MMCE
// The file backend opens images on first use; nothing to set up.
void image_init(void)
{
}
#endif
