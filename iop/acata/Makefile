# _____     ___ ____     ___ ____
#  ____|   |    ____|   |        | |____|
# |     ___|   |____ ___|    ____| |    \    PS2DEV Open Source Project.
#-----------------------------------------------------------------------
# Copyright ps2dev - http://www.ps2dev.org
# Licenced under Academic Free License version 2.0
# Review ps2sdk README & LICENSE files for further details.

IOP_SRC_DIR = src/

IOP_INCS += -Isrc

IOP_BIN = acata.irx

IOP_OBJS = \
	acata-entry.o \
	ata.o \
	atacmd.o \
	atapicmd.o \
	image_cd.o \
	$(IMAGE_OBJ) \
	imports.o \
	exports.o

IOP_CFLAGS += -Wall -Wextra

# Image backend: bd = raw partitions through ps2sdk BDM (SD card via mx4sio_bd),
# file = image files through ioman (host: under PCSX2), mmce = image files on an
# MMCE device (sd2psXtd) through mmcedrv. See src/image_bd.c, src/image.c, src/mmce.c.
# The bd backend embeds bdm.irx and the block device driver (ACATA_BD_IRX) and
# starts them itself: the game loads ACATA/ACATAHD from a buffer sent by the EE,
# and no other file on the dongle is reachable from the IOP at that point.
ACATA_BACKEND ?= bd
ACATA_BDM_IRX ?= $(PS2SDK)/iop/irx/bdm.irx
ACATA_BD_IRX ?= $(PS2SDK)/iop/irx/mx4sio_bd.irx
# mmce: tools/mmcedrv builds mmcedrv.irx with open/close (MMCEMAN_DIR = mmceman checkout).
ACATA_MMCEDRV_IRX ?= ../../tools/mmcedrv/mmcedrv.irx
ifeq ($(ACATA_BACKEND),file)
IMAGE_OBJ = image.o
else ifeq ($(ACATA_BACKEND),mmce)
IMAGE_OBJ = image.o mmce.o mmcedrv_irx.o
IOP_CFLAGS += -DACATA_MMCE
else
IMAGE_OBJ = image_bd.o bdm_irx.o bd_irx.o
endif

# make ACATA_READAHEAD=<sectors>: disc read-ahead for sequential reads (streams),
# 2048-byte sectors, 0 = off; on by default where each read has a fixed cost (mmce).
ifeq ($(ACATA_BACKEND),mmce)
ACATA_READAHEAD ?= 32
else
ACATA_READAHEAD ?= 0
endif
IOP_CFLAGS += -DACATA_READAHEAD=$(ACATA_READAHEAD)

# mmce: make ACATA_MMCE_ACK_WAIT=<0-4> (SIO2 wait cycles after /ACK, mmcedrv default 5),
# ACATA_MMCE_NO_ALARMS=1 (no timeout alarm per 4 KiB block of a read)
ifdef ACATA_MMCE_ACK_WAIT
IOP_CFLAGS += -DACATA_MMCE_ACK_WAIT=$(ACATA_MMCE_ACK_WAIT)
endif
ifdef ACATA_MMCE_NO_ALARMS
IOP_CFLAGS += -DACATA_MMCE_NO_ALARMS
endif

# make ACATA_DEBUG=1: log every image read/write
ifdef ACATA_DEBUG
IOP_CFLAGS += -DACATA_DEBUG
endif

# make ACATA_CD_PATH=mass:cd.iso ACATA_HD_PATH=mass:hdd: default image paths
ifdef ACATA_CD_PATH
IOP_CFLAGS += -DACATA_CD_PATH=\"$(ACATA_CD_PATH)\"
endif
ifdef ACATA_HD_PATH
IOP_CFLAGS += -DACATA_HD_PATH=\"$(ACATA_HD_PATH)\"
endif

all: $(IOP_BIN)

clean:
	rm -rf $(IOP_OBJS_DIR) *.irx *.elf

include $(PS2SDK)/Defs.make
include $(PS2SDK)/samples/Makefile.pref
include $(PS2SDK)/samples/Makefile.iopglobal

# Embedded modules (bd backend): obj/<label>.c from the .irx via ps2sdk bin2c.
$(IOP_OBJS_DIR)bdm_irx.c: $(ACATA_BDM_IRX)
	mkdir -p $(IOP_OBJS_DIR)
	$(PS2SDK)/bin/bin2c $< $@ bdm_irx

$(IOP_OBJS_DIR)bd_irx.c: $(ACATA_BD_IRX)
	mkdir -p $(IOP_OBJS_DIR)
	$(PS2SDK)/bin/bin2c $< $@ bd_irx

$(IOP_OBJS_DIR)mmcedrv_irx.c: $(ACATA_MMCEDRV_IRX)
	mkdir -p $(IOP_OBJS_DIR)
	$(PS2SDK)/bin/bin2c $< $@ mmcedrv_irx

../../tools/mmcedrv/mmcedrv.irx:
	$(MAKE) -C ../../tools/mmcedrv

$(IOP_OBJS_DIR)%_irx.o: $(IOP_OBJS_DIR)%_irx.c
	$(IOP_C_COMPILE) -c $< -o $@
