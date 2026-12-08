# BombDollar Hothouse firmware, 29 effects.
TARGET = bombdollar_hothouse_29
APP_TYPE ?= BOOT_SRAM
OPT = -Os
CPP_STANDARD = -std=gnu++17

LONGSPAN_SRC = ../Longspan/upstream/src
CPP_SOURCES = \
  main.cpp \
  slots.cpp \
  slot_driftloom.cpp \
  slot_longspan.cpp \
  ../HothouseDriftLoom/beads_units.cpp \
  $(LONGSPAN_SRC)/Plateau/Dattorro.cpp \
  $(LONGSPAN_SRC)/dsp/filters/OnePoleFilters.cpp

LIBDAISY_DIR ?= ../../libDaisy
DAISYSP_DIR ?= ../../DaisySP
SYSTEM_FILES_DIR = $(LIBDAISY_DIR)/core
include $(SYSTEM_FILES_DIR)/Makefile

C_INCLUDES += -I../../include -I../HothouseDriftLoom/upstream
CPPFLAGS += -Wno-unused-local-typedefs -Wno-misleading-indentation

# Flash image = program + spoken effect names (voice-pack.bin, made by make-voice-pack.py).
# Flash build/bombdollar_hothouse_29_voice.bin at 0x90040000; see voice.h for why this is safe.
VOICE_IMAGE = $(BUILD_DIR)/bombdollar_hothouse_29_voice.bin
all: $(VOICE_IMAGE)
$(VOICE_IMAGE): $(BUILD_DIR)/$(TARGET).bin voice-pack.bin make-voice-pack.py
	python3 make-voice-pack.py --image $< $@
