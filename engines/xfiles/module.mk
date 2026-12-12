MODULE := engines/xfiles

MODULE_OBJS = \
	hdb.o \
	pe.o \
	exetables.o \
	neodb.o \
	save.o \
	media/lang.o \
	media/asset.o \
	media/inflate.o \
	media/qt.o \
	media/captions.o \
	media/cinepak2.o \
	media/rpza2.o \
	media/audio.o \
	media/hot.o \
	media/jpeg.o \
	media/pict.o \
	media/qdmc.o \
	media/pcmcache.o \
	media/subs.o \
	media/media.o \
	vfs.o \
	front/front.o \
	front/intro.o \
	front/rewind.o \
	front/ui.o \
	front/doc.o \
	front/computer.o \
	front/pda.o \
	front/ai.o \
	front/text.o \
	front/font.o \
	front/host.o \
	front/menu.o \
	front/light.o \
	front/cursor.o \
	front/altkeys.o \
	front/avsync.o \
	front/script.o \
	front/settings.o \
	front/pad.o \
	world/world.o \
	world/action.o \
	world/vars.o \
	world/sched.o \
	world/h76.o \
	world/h89.o \
	world/ai.o \
	world/pda.o \
	world/dbox.o \
	world/devices.o \
	world/icons.o \
	world/langlayout.o \
	world/moviehot.o \
	world/procs.o \
	world/computer.o \
	world/shootout.o \
	world/run.o \
	world/saving.o \
	io.o \
	metaengine.o \
	selftest.o \
	xfiles.o

# This module can be built as a plugin
ifeq ($(ENABLE_XFILES), DYNAMIC_PLUGIN)
PLUGIN := 1
endif

# Include common rules
include $(srcdir)/rules.mk

# Detection objects
DETECT_OBJS += $(MODULE)/detection.o
