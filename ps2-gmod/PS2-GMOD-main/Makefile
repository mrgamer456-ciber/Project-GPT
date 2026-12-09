# PS2 build of the GMod-style sandbox: the shared engine (engine/) on the PS2 platform layer (ps2/).
# Run through build.sh, which sets up the ps2dev environment and also builds DATA.PAK and the ISO.

EE_BIN = build/ps2mod.elf

ENGINE = camera collision ents game map menu npc pak physics player proplib propx script settings sky ui vmodel
PLATFORM = gu pakfs timer input audio hud mem net main
IRX = audsrv ps2dev9 netman smap
VU1 = vu1_map vu1_lit
EE_OBJS = $(ENGINE:%=build/engine/%.o) $(PLATFORM:%=build/ps2/%.o) $(VU1:%=build/ps2/%.o) $(IRX:%=build/%_irx.o)

# -iquote: the engine's "input.h" must win over the PS2SDK's <input.h>
EE_INCS += -iquote engine -Ips2/compat -Iengine -I$(GSKIT)/include -I$(PS2SDK)/ports/include
EE_CFLAGS += -DPS2 -O2 -std=gnu11 -ffast-math -Wall -Wno-unused-parameter -MMD -MP
EE_LDFLAGS += -L$(GSKIT)/lib -L$(PS2SDK)/ports/lib
EE_LIBS += -lgskit -ldmakit -ldma -lpad -laudsrv -lnetman -lps2ip -lpatches -llua -lm

all: $(EE_BIN)

build/engine/%.o: engine/%.c
	@mkdir -p $(dir $@)
	$(EE_CC) $(EE_CFLAGS) $(EE_INCS) -c $< -o $@

build/ps2/%.o: ps2/%.c
	@mkdir -p $(dir $@)
	$(EE_CC) $(EE_CFLAGS) $(EE_INCS) -c $< -o $@

# VU1 microprograms
build/ps2/%.o: ps2/%.vsm
	@mkdir -p $(dir $@)
	dvp-as $< -o $@

# IOP drivers embedded in the ELF: sound (audsrv) and the network adapter (dev9, netman, smap)
build/%_irx.c: $(PS2SDK)/iop/irx/%.irx
	@mkdir -p build
	bin2c $< $@ $*_irx

build/%_irx.o: build/%_irx.c
	$(EE_CC) $(EE_CFLAGS) -c $< -o $@

clean:
	rm -rf build/engine build/ps2 build/*_irx.* $(EE_BIN)

-include $(EE_OBJS:.o=.d)

include $(PS2SDK)/samples/Makefile.pref
include $(PS2SDK)/samples/Makefile.eeglobal
