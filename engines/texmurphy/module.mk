MODULE := engines/texmurphy

MODULE_OBJS := \
	ap_archive.o \
	autoplay.o \
	bic_decoder.o \
	block_video.o \
	config_dialog.o \
	exe_data.o \
	game.o \
	h2o_decoder.o \
	help.o \
	host/cpu.o \
	host/dos.o \
	host/dos_test.o \
	host/draw.o \
	host/files.o \
	host/int21.o \
	host/kernel.o \
	host/media.o \
	host/msvcrt.o \
	host/pc.o \
	host/user.o \
	host/windows.o \
	interface.o \
	list_dialog.o \
	lzw.o \
	metaengine.o \
	music.o \
	overseer/ac3.o \
	overseer/hooks.o \
	overseer/movie.o \
	overseer/native.o \
	overseer/overseer.o \
	overseer/raster.o \
	overseer/test.o \
	overseer/texdll.o \
	panel.o \
	pandora/movie.o \
	pandora/pandora.o \
	ptf_decoder.o \
	room.o \
	screen.o \
	script.o \
	special.o \
	test_script.o \
	texmurphy.o \
	vr_renderer.o \
	vr_world.o

# This module can be built as a plugin
ifeq ($(ENABLE_TEXMURPHY), DYNAMIC_PLUGIN)
PLUGIN := 1
endif

# Include common rules
include $(srcdir)/rules.mk

# Detection objects
DETECT_OBJS += $(MODULE)/detection.o
