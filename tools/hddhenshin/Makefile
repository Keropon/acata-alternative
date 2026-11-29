# make           hddhenshin for this system (gcc, clang, MinGW)
# make windows   hddhenshin.exe with a MinGW cross compiler (MINGW_CC)
CC ?= cc
CFLAGS ?= -O2 -Wall -Wextra
MINGW_CC ?= x86_64-w64-mingw32-gcc

all: hddhenshin

hddhenshin: hddhenshin.c
	$(CC) $(CFLAGS) -o $@ $<

windows: hddhenshin.exe

hddhenshin.exe: hddhenshin.c
	$(MINGW_CC) $(CFLAGS) -static -o $@ $<

clean:
	rm -f hddhenshin hddhenshin.exe

.PHONY: all windows clean
