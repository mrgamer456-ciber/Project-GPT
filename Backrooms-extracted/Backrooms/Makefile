EE_BIN = menu.elf
EE_OBJS = main.o freesd_irx.o audsrv_irx.o

GSKIT ?= $(PS2DEV)/gsKit

EE_INCS  += -I$(GSKIT)/include -I$(PS2SDK)/ports/include
EE_LDFLAGS += -L$(GSKIT)/lib -L$(PS2SDK)/ports/lib
EE_LIBS = -lgskit -ldmakit -lpad -laudsrv -lpatches -lc -lkernel -lm

all: $(EE_BIN)

# Embute os modulos de audio do IOP dentro do ELF
freesd_irx.c: $(PS2SDK)/iop/irx/freesd.irx
	$(PS2SDK)/bin/bin2c $< $@ freesd_irx

audsrv_irx.c: $(PS2SDK)/iop/irx/audsrv.irx
	$(PS2SDK)/bin/bin2c $< $@ audsrv_irx

clean:
	rm -f $(EE_BIN) $(EE_OBJS) freesd_irx.c audsrv_irx.c

include $(PS2SDK)/samples/Makefile.pref
include $(PS2SDK)/samples/Makefile.eeglobal
