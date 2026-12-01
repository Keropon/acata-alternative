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

// MMCE backend: image files on the SD card of an MMCE device (sd2psXtd, ...),
// reached through mmcedrv. image.c does the file handling with ACATA_MMCE set,
// which sends its ioman calls here. Upstream mmcedrv cannot open files (OPL
// opens them on the EE through mmceman), so the embedded mmcedrv.irx is the one
// built by tools/mmcedrv, with mmcedrv_open/mmcedrv_close as exports 10 and 11.
// A path is "mmce0:/<file>" (memory card port 1, the dongle slot) or "mmce1:/<file>".

// mmcedrv exports, looked up at run time because mmcedrv.irx is started by
// image_init, after this module has been linked.
static s64 (*drv_get_size)(int fd);
static int (*drv_read_sector)(int fd, u32 sector, u32 count, void *buf);
static void (*drv_config_set)(int setting, int value);
static int (*drv_read)(int fd, int size, void *buf);
static int (*drv_write)(int fd, int size, void *buf);
static int (*drv_lseek)(int fd, int offset, int whence);
static int (*drv_open)(const char *name, int flags, int mode);
static int (*drv_close)(int fd);

extern unsigned char mmcedrv_irx[];

static int mmce_lookup(void)
{
	iop_library_t *lib;

	for ( lib = GetLoadcoreInternalData()->let_next; lib; lib = lib->prev )
	{
		if ( !memcmp(lib->name, "mmcedrv\0", 8) )
		{
			drv_get_size = lib->exports[4];
			drv_read_sector = lib->exports[5];
			drv_config_set = lib->exports[6];
			drv_read = lib->exports[7];
			drv_write = lib->exports[8];
			drv_lseek = lib->exports[9];
			drv_open = lib->exports[10];
			drv_close = lib->exports[11];
			return 0;
		}
	}
	return -1;
}

void image_init(void)
{
	int id;
	int ret;

	if ( mmce_lookup() == 0 )
		return;
	// mmcedrv hooks SIO2MAN, so SIO2MAN must already be loaded (the game loads it for the dongle).
	id = LoadModuleBuffer(mmcedrv_irx);
	if ( id >= 0 )
		id = StartModule(id, "mmcedrv", 0, NULL, &ret);
	if ( id < 0 || mmce_lookup() < 0 )
	{
		printf("acata: mmcedrv not loaded (%d)\n", id);
		return;
	}
#ifdef ACATA_MMCE_ACK_WAIT
	// SIO2 wait cycles after each /ACK, 0-4 (mmcedrv default 5); fewer is faster
	// if the MMCE keeps up. OPL sets the same mmcedrv setting.
	drv_config_set(1 /* MMCEDRV_SETTING_ACK_WAIT_CYCLES */, ACATA_MMCE_ACK_WAIT);
#endif
#ifdef ACATA_MMCE_NO_ALARMS
	// No timeout alarm per 4 KiB of a sector read; a card that stops answering then hangs the read.
	drv_config_set(2 /* MMCEDRV_SETTING_USE_ALARMS */, 0);
#endif
}

int mmce_open(const char *path, int flags)
{
	if ( !drv_open || strncmp(path, "mmce", 4) || (path[4] != '0' && path[4] != '1') || path[5] != ':' )
		return -1;
	// warning: one port for every file, set on each open; both images must be on the same MMCE.
	drv_config_set(0 /* MMCEDRV_SETTING_PORT */, path[4] == '0' ? 2 : 3);
	return drv_open(path + 6, flags, 0);
}

int mmce_close(int fd)
{
	return drv_close(fd);
}

int mmce_read(int fd, void *buf, int size)
{
	return drv_read(fd, size, buf);
}

int mmce_write(int fd, void *buf, int size)
{
	return drv_write(fd, size, buf);
}

int mmce_lseek(int fd, int offset, int whence)
{
	return drv_lseek(fd, offset, whence);
}

// Disc reads take 2048-byte sectors with a 24-bit sector number (32 GiB),
// so a disc image is not limited to 2 GiB as with lseek.
int mmce_read_sector(int fd, acUint32 lba, void *buf, acUint32 count)
{
	return drv_read_sector(fd, lba, count, buf) == (int)count ? 0 : -5;
}

acUint32 mmce_disc_sectors(int fd)
{
	s64 size;

	size = drv_get_size(fd);
	return size > 0 ? (acUint32)(size >> 11) : 0;
}
