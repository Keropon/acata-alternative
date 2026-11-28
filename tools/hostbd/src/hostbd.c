/*
# _____     ___ ____     ___ ____
#  ____|   |    ____|   |        | |____|
# |     ___|   |____ ___|    ____| |    \    PS2DEV Open Source Project.
#-----------------------------------------------------------------------
# Copyright ps2dev - http://www.ps2dev.org
# Licenced under Academic Free License version 2.0
# Review ps2sdk README & LICENSE files for further details.
*/

// Emulator stand-in for mx4sio_bd: registers a BDM block device named "sdc"
// whose sectors come from an SD card image on host:, so the acata block-device
// backend (iop/acata/src/image_bd.c) can be tested under PCSX2 without MX4SIO
// emulation. PCSX2's host: lseek takes a signed 32-bit offset, so the card image
// is split into 1 GiB chunk files <prefix>.000, <prefix>.001, ...; a missing
// chunk reads as zeros and the card size is the end of the highest chunk present.

#include "irx_imports.h"

IRX_ID("hostbd", 1, 1);

#ifndef HOSTBD_PATH
#define HOSTBD_PATH "host:acata/card"
#endif
#define CHUNK_SECTORS (1u << 21) // 1 GiB in 512-byte sectors
#define CHUNK_MAX 1024

static int fd = -1;
static int fd_chunk = -1;

static int chunk_open(int chunk, int mode)
{
	char path[64];

	sprintf(path, "%s.%03d", HOSTBD_PATH, chunk);
	return open(path, mode);
}

static int hostbd_rw(struct block_device *bd, u64 sector, void *buffer, u16 count, int wr)
{
	u8 *p = buffer;
	u32 left = count;

	(void)bd;
	while ( left )
	{
		u32 chunk = sector / CHUNK_SECTORS;
		u32 off = sector % CHUNK_SECTORS;
		u32 n = CHUNK_SECTORS - off < left ? CHUNK_SECTORS - off : left;
		int ret = 0;

		if ( chunk != (u32)fd_chunk )
		{
			if ( fd >= 0 )
				close(fd);
			fd_chunk = chunk;
			fd = chunk_open(chunk, wr ? (O_RDWR | O_CREAT) : O_RDWR);
			if ( fd < 0 )
				fd = chunk_open(chunk, O_RDONLY);
		}
		if ( fd >= 0 && lseek(fd, off << 9, SEEK_SET) >= 0 )
			ret = wr ? write(fd, p, n << 9) : read(fd, p, n << 9);
		else if ( wr )
			return -1;
		if ( ret < 0 || (wr && (u32)ret != n << 9) )
			return -1;
		// A chunk shorter than 1 GiB (or missing) ends in zeros.
		if ( (u32)ret < n << 9 )
			memset(p + ret, 0, (n << 9) - ret);
		sector += n;
		left -= n;
		p += n << 9;
	}
	return count;
}

static int hostbd_read(struct block_device *bd, u64 sector, void *buffer, u16 count)
{
	return hostbd_rw(bd, sector, buffer, count, 0);
}

static int hostbd_write(struct block_device *bd, u64 sector, const void *buffer, u16 count)
{
	return hostbd_rw(bd, sector, (void *)buffer, count, 1);
}

static void hostbd_flush(struct block_device *bd)
{
	(void)bd;
}

static int hostbd_stop(struct block_device *bd)
{
	(void)bd;
	return 0;
}

static struct block_device g_bd = {
	NULL, "sdc", 0, 0, 0, 512, 0, 0, hostbd_read, hostbd_write, hostbd_flush, hostbd_stop, NULL,
};

int _start(int argc, char *argv[])
{
	int chunk;

	(void)argc;
	(void)argv;
	for ( chunk = CHUNK_MAX - 1; chunk >= 0; chunk -= 1 )
	{
		int f = chunk_open(chunk, O_RDONLY);
		int size;

		if ( f < 0 )
			continue;
		size = lseek(f, 0, SEEK_END);
		close(f);
		g_bd.sectorCount = (u64)chunk * CHUNK_SECTORS + (size > 0 ? (u32)size >> 9 : 0);
		printf("hostbd: %s.*: %u sectors\n", HOSTBD_PATH, (unsigned int)g_bd.sectorCount);
		bdm_connect_bd(&g_bd);
		return MODULE_RESIDENT_END;
	}
	printf("hostbd: no %s.* chunks\n", HOSTBD_PATH);
	return MODULE_NO_RESIDENT_END;
}
