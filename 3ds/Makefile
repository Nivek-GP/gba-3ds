# GBA DS para New 3DS. Antes, una vez: 3ds/scripts/build-libmgba.sh
#   make -C 3ds        -> build/3ds/gba-ds.cia
# Con PGO=gen o PGO=use hay que compilar antes libmgba con el mismo PGO y usar make -B.
ROOT      := $(abspath ..)
MGBA      := $(ROOT)/deps/mgba
MGBA_LIB  := $(MGBA)/build-3ds-lib
OUT       := $(ROOT)/build/3ds/obj
DIST      := $(ROOT)/build/3ds
TOOLS     ?= $(HOME)/Developer/gba-3ds-tools/bin

export DEVKITPRO ?= /opt/devkitpro
BIN       := $(DEVKITPRO)/devkitARM/bin
CC        := $(BIN)/arm-none-eabi-gcc
CTRU      := $(DEVKITPRO)/libctru

# PGO solo en libmgba (ahi se va el tiempo); al recoger datos el programa enlaza libgcov y los
# guarda al salir del juego.
ifeq ($(PGO),gen)
PGOFLAGS  := -DPGO_GENERATE
PGOLIBS   := -lgcov
endif

ARCH      := -march=armv6k -mtune=mpcore -mfloat-abi=hard -mtp=soft
# los mismos defines con los que se compilo libmgba (cambian el diseno de sus estructuras)
MGBA_DEFS  = $(shell sed -n 's/^C_DEFINES = //p' $(MGBA_LIB)/CMakeFiles/mgba.dir/flags.make)
VERSION   := $(shell cat $(ROOT)/VERSION)
BUILD_ID  := $(shell git -C $(ROOT) rev-parse --short HEAD 2>/dev/null)
CFLAGS     = $(ARCH) -O3 -flto -ffunction-sections -mword-relocations -std=gnu11 -Wall -Wextra \
             -Wno-unused-parameter -Wno-missing-field-initializers -Wno-format \
             $(MGBA_DEFS) -DGBADS_VERSION='"$(VERSION)"' -DGBADS_BUILD='"$(BUILD_ID)"' \
             -I$(ROOT)/src -I$(MGBA)/include -I$(MGBA_LIB)/include -I$(ROOT)/third_party/rzstd/include -I$(CTRU)/include $(PGOFLAGS)
LDFLAGS   := $(ARCH) -flto -O3 -specs=3dsx.specs -Wl,--gc-sections -L$(CTRU)/lib
LIBS      := $(MGBA_LIB)/libmgba.a $(wildcard $(MGBA_LIB)/zlib/libzlibstatic.a) -lcitro2d -lcitro3d -lctru -lm $(PGOLIBS)

# la parte de GBA DS sin SDL (las mismas fuentes que build/host/harness)
CORE_SRC  := src/emu.c src/patch.c src/mapcap.c src/profiles.c src/logo_masks.c
SRC       := $(addprefix $(ROOT)/,$(CORE_SRC)) $(wildcard $(ROOT)/third_party/rzstd/src/*.c) $(ROOT)/3ds/source/main_3ds.c $(ROOT)/3ds/source/audio.c $(ROOT)/3ds/source/stretch.c $(ROOT)/3ds/source/mapview.c $(ROOT)/3ds/source/menu.c $(ROOT)/3ds/source/prefs.c
OBJ       := $(patsubst $(ROOT)/%.c,$(OUT)/%.o,$(SRC))

all: $(DIST)/gba-ds.cia

$(OUT)/%.o: $(ROOT)/%.c $(ROOT)/src/emu.h $(ROOT)/src/mapcap.h $(ROOT)/src/profiles.h $(ROOT)/3ds/source/audio.h $(ROOT)/3ds/source/stretch.h $(ROOT)/3ds/source/mapview.h $(ROOT)/3ds/source/menu.h $(MGBA_LIB)/include/mgba/flags.h
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c -o $@ $<

$(DIST)/gba-ds.elf: $(OBJ) $(MGBA_LIB)/libmgba.a
	$(CC) $(LDFLAGS) -o $@ $(OBJ) $(LIBS)

$(OUT)/gba-ds.smdh: $(MGBA)/res/mgba-48.png
	@mkdir -p $(OUT)
	$(TOOLS)/bannertool makesmdh -s "GBA DS" -l "GBA DS para New 3DS" -p "GBA DS" -i $< -o $@

$(OUT)/gba-ds.bnr: $(MGBA)/src/platform/3ds/banner.cgfx $(MGBA)/src/platform/3ds/bios.wav
	@mkdir -p $(OUT)
	$(TOOLS)/bannertool makebanner -ci $< -a $(MGBA)/src/platform/3ds/bios.wav -o $@

# la configuracion New 3DS del CIA de mGBA (804 MHz, L2, 124 MB, nucleo 2) con nombre e id propios
$(OUT)/cia.rsf: $(MGBA)/src/platform/3ds/cia.rsf.in
	@mkdir -p $(OUT)
	sed -e 's/$${PROJECT_NAME}/GBA DS/' -e 's/CTR-P-MGBA/CTR-P-GBDS/' -e 's/0xD721/0xFBAD5/' $< > $@

$(DIST)/gba-ds.cia: $(DIST)/gba-ds.elf $(OUT)/gba-ds.smdh $(OUT)/gba-ds.bnr $(OUT)/cia.rsf
	$(BIN)/arm-none-eabi-strip -o $(OUT)/gba-ds-stripped.elf $<
	$(TOOLS)/makerom -f cia -o $@ -rsf $(OUT)/cia.rsf -target t -exefslogo -elf $(OUT)/gba-ds-stripped.elf -icon $(OUT)/gba-ds.smdh -banner $(OUT)/gba-ds.bnr

.PHONY: all
