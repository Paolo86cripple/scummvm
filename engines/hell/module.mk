MODULE := engines/hell

MODULE_OBJS := \
	cpu.o \
	cutscene.o \
	dos.o \
	flic.o \
	hell.o \
	library.o \
	machine.o \
	metaengine.o \
	music.o \
	test_script.o

# This module can be built as a plugin
ifeq ($(ENABLE_HELL), DYNAMIC_PLUGIN)
PLUGIN := 1
endif

# Include common rules
include $(srcdir)/rules.mk

# Detection objects
DETECT_OBJS += $(MODULE)/detection.o
