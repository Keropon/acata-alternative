#include "irx_imports.h"

#include "mmce_cmds.h"
#include "mmce_sio2.h"

// Same packets as mmce_fs_open/mmce_fs_close in mmceman src/mmce_fs.c, without
// iomanX: name is the path on the MMCE's SD card ("/acata/cd.iso"), flags are
// ioman O_* flags, the result is the MMCE's file descriptor or -1. The port is
// the one set with mmcedrv_config_set(MMCEDRV_SETTING_PORT, 2 or 3).

int mmcedrv_open(const char *name, int flags, int mode)
{
    u8 wrbuf[0x5];
    u8 rdbuf[0x3];
    u8 packed_flags;
    int res;

    (void)mode;

    packed_flags  = (flags & 3) - 1;        //O_RDONLY, O_WRONLY, O_RDWR
    packed_flags |= (flags & 0x100) >> 5;   //O_APPEND
    packed_flags |= (flags & 0xE00) >> 4;   //O_CREAT, O_TRUNC, O_EXCL

    wrbuf[0x0] = MMCE_ID;
    wrbuf[0x1] = MMCE_CMD_FS_OPEN;
    wrbuf[0x2] = MMCE_RESERVED;
    wrbuf[0x3] = packed_flags;
    wrbuf[0x4] = 0xff;

    mmce_sio2_lock();

    //Packet #1: Command and flags
    res = mmce_sio2_tx_rx_pio(0x5, 0x2, wrbuf, rdbuf, &timeout_1s);
    if (res == -1 || rdbuf[0x1] != MMCE_REPLY_CONST) {
        mmce_sio2_unlock();
        return -1;
    }

    //Packet #2: Filename
    res = mmce_sio2_tx_rx_pio(strlen(name) + 1, 0x0, (u8 *)name, NULL, &timeout_1s);
    if (res == -1) {
        mmce_sio2_unlock();
        return -1;
    }

    //Packet #3: File descriptor
    res = mmce_sio2_tx_rx_pio(0x0, 0x3, wrbuf, rdbuf, &timeout_1s);
    mmce_sio2_unlock();
    if (res == -1 || rdbuf[0x1] == 0xff)
        return -1;

    return rdbuf[0x1];
}

int mmcedrv_close(int fd)
{
    u8 wrbuf[0x6];
    u8 rdbuf[0x6];
    int res;

    wrbuf[0x0] = MMCE_ID;
    wrbuf[0x1] = MMCE_CMD_FS_CLOSE;
    wrbuf[0x2] = MMCE_RESERVED;
    wrbuf[0x3] = fd;
    wrbuf[0x4] = 0xff;
    wrbuf[0x5] = 0xff;

    mmce_sio2_lock();
    res = mmce_sio2_tx_rx_pio(sizeof(wrbuf), sizeof(rdbuf), wrbuf, rdbuf, &timeout_1s);
    mmce_sio2_unlock();
    if (res == -1 || rdbuf[0x1] != MMCE_REPLY_CONST)
        return -1;

    return rdbuf[0x4] ? -1 : 0;
}
