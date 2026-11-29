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
#include <bdm.h>

// Block-device backend: the disc and HDD images are raw partitions read sector
// by sector through ps2sdk BDM, with no file system in between. The default
// block device driver is mx4sio_bd (SD card in memory card slot 2, device
// name "sdc"). An image is named the way BDM names devices: <name><devNr>p<parNr>,
// e.g. "sdc0p1" is the first partition of the first SD card; "sdc0p0" is the whole card.
// The image size is the partition size, so a disc partition must hold the ISO and
// an HDD partition the raw dump, starting at its first sector.

#ifndef ACATA_CD_PATH
#define ACATA_CD_PATH "sdc0p1"
#endif
#ifndef ACATA_HD_PATH
#define ACATA_HD_PATH "sdc0p2"
#endif
// The block device driver connects the card from its own thread, and BDM then
// connects the partitions; module start waits this long for them.
#define BD_WAIT_USEC 10000000
#define BD_POLL_USEC 100000
#define BD_MAX 20 // MAX_CONNECTIONS in bdm.c
#define BD_MAX_IO 0x4000 // sectors per bd->read/write call (count is u16)

// 16-byte fields so gatebuster's tools/mkmulti.sh can rewrite the defaults in a built acata.irx
// (it searches for "sdc0p1" and "sdc0p2" followed by NULs).
static char cd_name[16] = ACATA_CD_PATH;
static char hd_name[16] = ACATA_HD_PATH;
const char *image_cd_path = cd_name;
const char *image_hd_path = hd_name;

static struct block_device *cd_bd;
static struct block_device *hd_bd;
static void (*bd_get)(struct block_device **pbd, unsigned int count);

// bdm.irx and the block device driver (mx4sio_bd.irx by default), embedded by
// the Makefile with bin2c and started by image_init when "bdm" is not registered.
extern unsigned char bdm_irx[];
extern unsigned char bd_irx[];

// bdm_get_bd (export 8 of library "bdm"), looked up at run time because bdm.irx
// is started by image_init, after this module has been linked.
static int bdm_lookup(void)
{
	iop_library_t *lib;

	for ( lib = GetLoadcoreInternalData()->let_next; lib; lib = lib->prev )
	{
		if ( !memcmp(lib->name, "bdm\0\0\0\0\0", 8) )
		{
			bd_get = (void (*)(struct block_device **, unsigned int))lib->exports[8];
			return 0;
		}
	}
	return -1;
}

// Finds the connected block device named <name><devNr>p<parNr>.
static struct block_device *bd_find(const char *path)
{
	struct block_device *bd[BD_MAX];
	char name[32];
	int i;

	if ( !bd_get )
		return NULL;
	memset(bd, 0, sizeof(bd));
	bd_get(bd, BD_MAX);
	for ( i = 0; i < BD_MAX; i += 1 )
	{
		if ( !bd[i] || bd[i]->sectorSize != 512 )
			continue;
		sprintf(name, "%s%dp%d", bd[i]->name, bd[i]->devNr, bd[i]->parNr);
		if ( !strcmp(name, path) )
			return bd[i];
	}
	return NULL;
}

void image_init(void)
{
	unsigned char *modules[] = {bdm_irx, bd_irx};
	unsigned int i;
	int id;
	int ret;
	int waited;

	if ( bdm_lookup() < 0 )
	{
		for ( i = 0; i < sizeof(modules) / sizeof(modules[0]); i += 1 )
		{
			id = LoadModuleBuffer(modules[i]);
			if ( id >= 0 )
				id = StartModule(id, i ? "bd" : "bdm", 0, NULL, &ret);
			if ( id < 0 )
				printf("acata: embedded module %u: error %d\n", i, id);
		}
		if ( bdm_lookup() < 0 )
		{
			printf("acata: bdm not loaded\n");
			return;
		}
	}
	for ( waited = 0; waited < BD_WAIT_USEC; waited += BD_POLL_USEC )
	{
		if ( bd_find(image_cd_path) || bd_find(image_hd_path) )
			break;
		DelayThread(BD_POLL_USEC);
	}
}

static int bd_rw(struct block_device *bd, acUint32 lba, void *buf, acUint32 count, int wr)
{
	acUint8 *p;

	p = (acUint8 *)buf;
	while ( count )
	{
		acUint32 n;
		int ret;

		n = count < BD_MAX_IO ? count : BD_MAX_IO;
		ret = wr ? bd->write(bd, lba, p, n) : bd->read(bd, lba, p, n);
		if ( ret != (int)n )
			return -5;
		lba += n;
		count -= n;
		p += n << 9;
	}
	return 0;
}

int image_disc_open(void)
{
	if ( cd_bd )
		return 0;
	cd_bd = bd_find(image_cd_path);
	if ( !cd_bd )
		return -6;
	printf("acata: cd %s: %u sectors\n", image_cd_path, image_disc_sectors());
	return 0;
}

acUint32 image_disc_sectors(void)
{
	return cd_bd ? (acUint32)(cd_bd->sectorCount >> 2) : 0;
}

int image_disc_read(acUint32 lba, void *buf, acUint32 count)
{
#ifdef ACATA_DEBUG
	printf("acata: cd read %u+%u\n", (unsigned int)lba, (unsigned int)count);
#endif
	if ( image_disc_open() < 0 )
		return -6;
	if ( lba >= image_disc_sectors() || count > image_disc_sectors() - lba )
		return -5;
	// 2048-byte disc sectors are four 512-byte card sectors.
	return bd_rw(cd_bd, lba << 2, buf, count << 2, 0);
}

int image_hd_open(void)
{
	if ( hd_bd )
		return 0;
	hd_bd = bd_find(image_hd_path);
	if ( !hd_bd )
		return -6;
	printf("acata: hdd %s: %u sectors\n", image_hd_path, image_hd_sectors());
	return 0;
}

acUint32 image_hd_sectors(void)
{
	// warning: 28-bit LBA commands (atacmd.c) address at most 2^28 sectors (128 GiB).
	if ( !hd_bd )
		return 0;
	return hd_bd->sectorCount > 0x0FFFFFFF ? 0x0FFFFFFF : (acUint32)hd_bd->sectorCount;
}

int image_hd_rw(acUint32 lba, void *buf, acUint32 count, int wr)
{
#ifdef ACATA_DEBUG
	printf("acata: hdd %s %u+%u\n", wr ? "write" : "read", (unsigned int)lba, (unsigned int)count);
#endif
	if ( image_hd_open() < 0 )
		return -6;
	if ( lba >= image_hd_sectors() || count > image_hd_sectors() - lba )
		return -5;
	return bd_rw(hd_bd, lba, buf, count, wr);
}
