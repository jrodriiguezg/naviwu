#---------------------------------------------------------------------------------
.SUFFIXES:
#---------------------------------------------------------------------------------

ifeq ($(strip $(DEVKITPRO)),)
$(error "Please set DEVKITPRO in your environment. export DEVKITPRO=<path to>/devkitPro")
endif

TOPDIR ?= $(CURDIR)

#---------------------------------------------------------------------------------
# Metadatos del paquete .wuhb (Aroma) — DEBEN definirse antes de incluir wut_rules
#---------------------------------------------------------------------------------
TARGET        := naviwu
APP_NAME      := NaviWU
APP_SHORTNAME := NaviWU
APP_AUTHOR    := NaviWU
APP_ICON      := $(TOPDIR)/meta/icon.png
APP_CONTENT   := $(TOPDIR)/romfs

include $(DEVKITPRO)/wut/share/wut_rules

BUILD         := build
SOURCES       := src src/config src/i18n src/net src/audio src/system src/ui
INCLUDES      := src

#---------------------------------------------------------------------------------
# Flags de compilación y librerías (verificadas con pkg-config de portlibs)
#---------------------------------------------------------------------------------
WIIU_PKG_CONFIG := $(PORTLIBS_PATH)/wiiu/bin/powerpc-eabi-pkg-config
PPC_PKG_CONFIG  := $(PORTLIBS_PATH)/ppc/bin/powerpc-eabi-pkg-config

PKG_CFLAGS := $(shell $(WIIU_PKG_CONFIG) --cflags sdl2 SDL2_ttf SDL2_image libcurl) \
              $(shell $(PPC_PKG_CONFIG) --cflags jansson libmpg123)
PKG_LIBS   := $(shell $(WIIU_PKG_CONFIG) --libs sdl2 SDL2_ttf SDL2_image libcurl) \
              $(shell $(PPC_PKG_CONFIG) --libs jansson libmpg123)

ARCH     := -mcpu=750 -meabi -mhard-float
CFLAGS   := -g -Wall -Wextra -O2 -ffunction-sections $(ARCH) $(PKG_CFLAGS)
CFLAGS   += $(INCLUDE) -D__WIIU__ -D__WUT__
CXXFLAGS := $(CFLAGS) -std=gnu++17 -fno-rtti
ASFLAGS  := -g $(ARCH)
LDFLAGS   = -g $(ARCH) -Wl,-Map,$(notdir $*.map) $(RPXSPECS)

LIBS     := $(PKG_LIBS) -lm
LIBDIRS  := $(PORTLIBS) $(WUT_ROOT)

#---------------------------------------------------------------------------------
# Construcción fuera del árbol fuente (directorio build/)
#---------------------------------------------------------------------------------
ifneq ($(BUILD),$(notdir $(CURDIR)))

export OUTPUT  := $(CURDIR)/$(TARGET)
export TOPDIR  := $(CURDIR)
export VPATH   := $(foreach dir,$(SOURCES),$(CURDIR)/$(dir))
export DEPSDIR := $(CURDIR)/$(BUILD)

CFILES   := $(foreach dir,$(SOURCES),$(notdir $(wildcard $(dir)/*.c)))
CPPFILES := $(foreach dir,$(SOURCES),$(notdir $(wildcard $(dir)/*.cpp)))
SFILES   := $(foreach dir,$(SOURCES),$(notdir $(wildcard $(dir)/*.s)))

export LD      := $(CXX)
export OFILES  := $(CPPFILES:.cpp=.o) $(CFILES:.c=.o) $(SFILES:.s=.o)
export INCLUDE := $(foreach dir,$(INCLUDES),-I$(CURDIR)/$(dir)) \
                  $(foreach dir,$(LIBDIRS),-I$(dir)/include) \
                  -I$(CURDIR)/$(BUILD)
export LIBPATHS := $(foreach dir,$(LIBDIRS),-L$(dir)/lib)

.PHONY: $(BUILD) clean all

all: $(BUILD)

$(BUILD):
	@[ -d $@ ] || mkdir -p $@
	@$(MAKE) --no-print-directory -C $(BUILD) -f $(CURDIR)/Makefile

clean:
	@echo clean ...
	@rm -fr $(BUILD) $(TARGET).elf $(TARGET).rpx $(TARGET).wuhb

else

DEPENDS := $(OFILES:.o=.d)

$(OUTPUT).wuhb: $(OUTPUT).rpx
$(OUTPUT).rpx: $(OUTPUT).elf
$(OUTPUT).elf: $(OFILES)

-include $(DEPENDS)

endif
