#---------------------------------------------------------------------------------
.SUFFIXES:
#---------------------------------------------------------------------------------

ifeq ($(strip $(DEVKITPRO)),)
$(error "Please set DEVKITPRO in your environment. export DEVKITPRO=<path to>/devkitpro")
endif

TOPDIR ?= $(CURDIR)
include $(DEVKITPRO)/libounce/switch2_rules

#---------------------------------------------------------------------------------
# Civ-Autoloader-S2.nro: writes the autoloader save into Civ VII's save data
# while kaiHEN is running. Launch it from hbmenu as a title override of Civ VII,
# so the process holds Civ VII's program ID and fs allows its save.
#
# The UI follows ns2-lang-tool: pl:u shared fonts, stb_truetype, and a linear
# RGBA framebuffer with a 1280x720 logical canvas.
#---------------------------------------------------------------------------------
TARGET		:=	Civ-Autoloader-S2
BUILD		:=	build
SOURCES		:=	source
DATA		:=	data assets
INCLUDES	:=	third_party/stb
APP_TITLE	:=	Civ-Autoloader-S2
APP_AUTHOR	:=	civ-autoloader
APP_VERSION	:=	$(shell python3 -c "import json;print(json.load(open('$(TOPDIR)/../../userland/version.json'))['version'])")
ICON		:=	icon.jpg

ARCH	:=	$(SWITCH2_CPU) -mtp=soft -fPIE

CFLAGS	:=	-g -Wall -O2 -ffunction-sections -fdata-sections \
			$(ARCH) $(DEFINES)
CFLAGS	+=	$(INCLUDE) -D__SWITCH__ -DAPP_VERSION='"$(APP_VERSION)"'
# stb_truetype.h's asserts expand __FILE__, which put the build machine's
# absolute path in the NRO's .rodata. Map the project directory to "." so the
# shipped binary carries no local path. TOPDIR, not CURDIR: the inner make
# runs in build/.
CFLAGS	+=	-ffile-prefix-map=$(TOPDIR)=.

CXXFLAGS	:= $(CFLAGS) -fno-rtti -fno-exceptions
ASFLAGS		:=	-g $(ARCH)
LDFLAGS	=	-specs=$(LIBNX)/switch.specs -g $(ARCH) -Wl,-Map,$(notdir $*.map)

LIBS	:= -lounce_core -lm
LIBDIRS	:= $(PORTLIBS) $(LIBNX)

ifneq ($(BUILD),$(notdir $(CURDIR)))
#---------------------------------------------------------------------------------

export OUTPUT	:=	$(CURDIR)/$(TARGET)
export TOPDIR	:=	$(CURDIR)
export VPATH	:=	$(foreach dir,$(SOURCES),$(CURDIR)/$(dir)) \
			$(foreach dir,$(DATA),$(CURDIR)/$(dir))
export DEPSDIR	:=	$(CURDIR)/$(BUILD)

CFILES		:=	$(foreach dir,$(SOURCES),$(notdir $(wildcard $(dir)/*.c)))
CPPFILES	:=	$(foreach dir,$(SOURCES),$(notdir $(wildcard $(dir)/*.cpp)))
SFILES		:=	$(foreach dir,$(SOURCES),$(notdir $(wildcard $(dir)/*.s)))
BINFILES	:=	$(foreach dir,$(DATA),$(notdir $(wildcard $(dir)/*.*)))

ifeq ($(strip $(CPPFILES)),)
	export LD	:=	$(CC)
else
	export LD	:=	$(CXX)
endif

export OFILES_BIN	:=	$(addsuffix .o,$(BINFILES))
export OFILES_SRC	:=	$(CPPFILES:.cpp=.o) $(CFILES:.c=.o) $(SFILES:.s=.o)
export OFILES 	:=	$(OFILES_BIN) $(OFILES_SRC)
export HFILES_BIN	:=	$(addsuffix .h,$(subst .,_,$(BINFILES)))

export INCLUDE	:=	$(foreach dir,$(INCLUDES),-I$(CURDIR)/$(dir)) \
			$(foreach dir,$(LIBDIRS),-I$(dir)/include) \
			-I$(CURDIR)/$(BUILD)
export LIBPATHS	:=	$(foreach dir,$(LIBDIRS),-L$(dir)/lib)

ifeq ($(strip $(ICON)),)
	icons := $(wildcard *.jpg)
	ifneq (,$(findstring $(TARGET).jpg,$(icons)))
		export APP_ICON := $(TOPDIR)/$(TARGET).jpg
	else
		ifneq (,$(findstring icon.jpg,$(icons)))
			export APP_ICON := $(TOPDIR)/icon.jpg
		endif
	endif
else
	export APP_ICON := $(TOPDIR)/$(ICON)
endif

ifeq ($(strip $(NO_ICON)),)
	export NROFLAGS += --icon=$(APP_ICON)
endif

ifeq ($(strip $(NO_NACP)),)
	export NROFLAGS += --nacp=$(CURDIR)/$(TARGET).nacp
endif

$(OUTPUT).nacp: $(TOPDIR)/../../userland/version.json

.PHONY: $(BUILD) clean all payload
.DEFAULT_GOAL := all

# The save image is generated from the persist payload; run the persist build
# (make_persist_blobs.py / tools/persist-build.mjs) before this if dist/ is
# missing.
payload:
	@mkdir -p $(CURDIR)/data
	@grep -q '^ShowIntroSequences 0' $(CURDIR)/assets/AppOptions.txt || \
		(echo "assets/AppOptions.txt must set ShowIntroSequences 0" >&2; exit 1)
	@grep -q '^DisplayLanguage en_US' $(CURDIR)/assets/AppOptions.txt || \
		(echo "assets/AppOptions.txt must set DisplayLanguage en_US" >&2; exit 1)
	@grep -q '^FirstBoot 0' $(CURDIR)/assets/AppOptions.txt || \
		(echo "assets/AppOptions.txt must set FirstBoot 0" >&2; exit 1)
	@node $(CURDIR)/../tools/make_save.mjs \
		--cfs $(CURDIR)/../../../third_party/CivSwitchFS \
		--out $(CURDIR)/data/autoloader-save.bin
	@node $(CURDIR)/../tools/make_save.mjs \
		--cfs $(CURDIR)/../../../third_party/CivSwitchFS \
		--stage $(CURDIR)/stage/manual-stage.js \
		--out $(CURDIR)/data/manual-save.bin

all:
	@$(MAKE) --no-print-directory payload
	@$(MAKE) --no-print-directory $(BUILD)

$(BUILD):
	@[ -d $@ ] || mkdir -p $@
	@$(MAKE) --no-print-directory -C $(BUILD) -f $(CURDIR)/Makefile

clean:
	@rm -fr $(BUILD) $(TARGET).nro $(TARGET).nacp $(TARGET).elf

else

DEPENDS	:=	$(OFILES:.o=.d)

$(OUTPUT).nro	:	$(OUTPUT).elf $(OUTPUT).nacp $(APP_ICON)
$(OUTPUT).elf	:	$(OFILES)
$(OFILES_SRC)	: $(HFILES_BIN)

%.bin.o	%_bin.h :	%.bin
	@echo $(notdir $<)
	@$(bin2o)

%.txt.o	%_txt.h :	%.txt
	@echo $(notdir $<)
	@$(bin2o)

-include $(DEPENDS)

endif
