MODULE := engines/jmp3

MODULE_OBJS = \
	arthur.o \
	console.o \
	convo.o \
	effects.o \
	game.o \
	inventory.o \
	exedata.o \
	jmp3.o \
	metaengine.o \
	panorama.o \
	script.o \
	solver.o \
	sound.o \
	sprites.o

# This module can be built as a plugin
ifeq ($(ENABLE_JMP3), DYNAMIC_PLUGIN)
PLUGIN := 1
endif

# Include common rules
include $(srcdir)/rules.mk

# Detection objects
DETECT_OBJS += $(MODULE)/detection.o
