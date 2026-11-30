# mmcedrv.irx with open/close: upstream mmcedrv from MMCEMAN_DIR (https://github.com/ps2-mmce/mmceman)
# plus src/mmcedrv_fs.c, with exports 10 (mmcedrv_open) and 11 (mmcedrv_close) added.
# Upstream leaves opening files to mmceman on the EE side (OPL); acata opens its images itself.

MMCEMAN_DIR ?= $(CURDIR)/../../../mmceman
MMCEMAN_SRC = $(MMCEMAN_DIR)/mmceman/src/
ifeq (,$(wildcard $(MMCEMAN_SRC)mmcedrv.c))
$(error MMCEMAN_DIR=$(MMCEMAN_DIR) is not an mmceman checkout)
endif

IOP_SRC_DIR = src/

# src/imports.lst includes mmceman's own imports.lst from here
IOP_INCS += -I$(MMCEMAN_DIR)/mmceman/include -I$(MMCEMAN_SRC)

IOP_BIN = mmcedrv.irx

IOP_OBJS = exports.o ioplib.o sio2man_hook.o mmce_sio2.o imports.o mmcedrv.o mmcedrv_fs.o

IOP_CFLAGS += -DMMCEDRV

all: $(IOP_BIN)

clean:
	rm -rf $(IOP_OBJS_DIR) *.irx *.elf

include $(PS2SDK)/Defs.make
include $(PS2SDK)/samples/Makefile.pref
include $(PS2SDK)/samples/Makefile.iopglobal

# upstream sources, built unchanged
$(IOP_OBJS_DIR)%.o: $(MMCEMAN_SRC)%.c
	$(DIR_GUARD)
	$(IOP_C_COMPILE) -c $< -o $@
