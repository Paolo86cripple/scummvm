MODULE := engines/riana

MODULE_OBJS := \
	metaengine.o \
	movie.o \
	pict.o \
	props.o \
	riana.o \
	test_script.o

# This module can be built as a plugin
ifeq ($(ENABLE_RIANA), DYNAMIC_PLUGIN)
PLUGIN := 1
endif

# Include common rules
include $(srcdir)/rules.mk

# Detection objects
DETECT_OBJS += $(MODULE)/detection.o
