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
