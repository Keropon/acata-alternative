# hostbd.irx: emulator stand-in for mx4sio_bd (see src/hostbd.c).
# make HOSTBD_PATH=host:acata/card: card image chunk prefix

IOP_SRC_DIR = src/

IOP_INCS += -Isrc

IOP_BIN = hostbd.irx

IOP_OBJS = hostbd.o imports.o

IOP_CFLAGS += -Wall -Wextra

ifdef HOSTBD_PATH
IOP_CFLAGS += -DHOSTBD_PATH=\"$(HOSTBD_PATH)\"
endif

all: $(IOP_BIN)

clean:
	rm -f $(IOP_OBJS) *.irx *.elf

include $(PS2SDK)/Defs.make
include $(PS2SDK)/samples/Makefile.pref
include $(PS2SDK)/samples/Makefile.iopglobal
