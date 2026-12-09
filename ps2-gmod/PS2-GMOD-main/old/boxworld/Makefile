EE_BIN = ps2mod.elf
EE_OBJS = src/main.o src/gfx.o src/world.o src/input.o src/maps.o src/game.o src/ui.o

EE_INCS += -I$(GSKIT)/include -Isrc
EE_LDFLAGS += -L$(GSKIT)/lib
EE_LIBS += -lgskit -ldmakit -lpad -lm
EE_CFLAGS += -O2 -Wall

all: $(EE_BIN)

clean:
	rm -f $(EE_BIN) $(EE_OBJS)

include $(PS2SDK)/samples/Makefile.pref
include $(PS2SDK)/samples/Makefile.eeglobal
