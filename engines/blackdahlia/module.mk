MODULE := engines/blackdahlia

MODULE_OBJS = \
	blackdahlia.o \
	console.o \
	graphics.o \
	metaengine.o \
	notebook.o \
	puzzles.o \
	script.o \
	video.o \
	worldmap.o \
	vm.o

# This module can be built as a plugin
ifeq ($(ENABLE_BLACKDAHLIA), DYNAMIC_PLUGIN)
PLUGIN := 1
endif

# Include common rules
include $(srcdir)/rules.mk

# Detection objects
DETECT_OBJS += $(MODULE)/detection.o
