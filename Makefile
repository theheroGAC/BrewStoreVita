VITASDK ?= /c/msys64/usr/local/vitasdk
export VITASDK
TOOLCHAIN := $(VITASDK)/bin
PREFIX := $(TOOLCHAIN)/arm-vita-eabi-
CC := $(PREFIX)gcc
INCLUDE := $(VITASDK)/arm-vita-eabi/include
LIBDIR := $(VITASDK)/arm-vita-eabi/lib
TARGET := BrewStoreVita
TITLE := BrewStore
TITLEID := BREWSVITA
BUILD := build
TMPDIR := $(BUILD)/tmp
export TMPDIR
export TMP := $(TMPDIR)
export TEMP := $(TMPDIR)
$(shell mkdir -p $(TMPDIR))

CFLAGS := -std=gnu11 -O2 -pipe -Wall -Wextra -Wno-unused-parameter -ffunction-sections -fdata-sections -I$(INCLUDE) -I$(INCLUDE)/freetype2 -Isrc
CFLAGS += -D__psp2__ -D_BSD_SOURCE -D_DEFAULT_SOURCE
LDFLAGS := -L$(LIBDIR) -Wl,-q -Wl,--gc-sections -Wl,-z,noexecstack
LDLIBS := -lvita2d -lfreetype -lpng -ljpeg -lbz2 -lcurl -lssl -lcrypto -lz -lzip -lzstd -llzma -lpthread -lm
LDLIBS += -lSceDisplay_stub -lSceGxm_stub -lSceCtrl_stub -lSceIme_stub -lSceCommonDialog_stub
LDLIBS += -lSceAppUtil_stub
LDLIBS += -lScePower_stub -lSceNet_stub -lSceNetCtl_stub -lSceSysmodule_stub
LDLIBS += -lSceAppMgr_stub -lSceLibKernel_stub -lSceSysmem_stub -lSceKernelThreadMgr_stub
LDLIBS += -lSceIofilemgr_stub -lSceProcessmgr_stub -lSceRtc_stub -lSceTouch_stub -lScePromoterUtil_stub

SRC := main store net sha256 fileio queue favs backup dlhist match vercmp sfo scan pkglist img icons shots ime ui ftext vpk_installer vpk_zip sha1 update settings
OBJ := $(addprefix $(BUILD)/,$(addsuffix .o,$(SRC)))
UPDATER_OBJ := $(BUILD)/updater_main.o $(BUILD)/vpk_installer.o $(BUILD)/vpk_zip.o $(BUILD)/sha1.o $(BUILD)/scan.o $(BUILD)/sfo.o $(BUILD)/vercmp.o
UPDATER_LIBS := -lzip -lcrypto -lz -lzstd -llzma -lbz2 -lpthread -lm -lSceDisplay_stub -lSceCtrl_stub -lSceAppMgr_stub -lSceLibKernel_stub -lSceSysmem_stub -lSceKernelThreadMgr_stub -lSceIofilemgr_stub -lSceProcessmgr_stub -lSceSysmodule_stub -lScePromoterUtil_stub

all: $(TARGET).vpk

$(BUILD)/%.o: src/%.c
	@mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD)/updater.elf: $(UPDATER_OBJ)
	$(CC) $(CFLAGS) $(LDFLAGS) $(UPDATER_OBJ) $(UPDATER_LIBS) -o $@

$(BUILD)/updater_eboot.bin: $(BUILD)/updater.elf
	$(TOOLCHAIN)/vita-elf-create.exe $< $(BUILD)/updater.velf
	$(TOOLCHAIN)/vita-make-fself.exe -s -a 0x2808000000000000 $(BUILD)/updater.velf $@

$(BUILD)/updater_param.sfo: Makefile src/version.h
	$(TOOLCHAIN)/vita-mksfoex.exe -s TITLE_ID=BREWSUPDT -s APP_VER=01.10 -s VERSION=01.10 -d ATTRIBUTE2=12 "BrewStore Updater" $@

$(BUILD)/updater.vpk: $(BUILD)/updater_eboot.bin $(BUILD)/updater_param.sfo sce_sys/icon0.png
	$(TOOLCHAIN)/vita-pack-vpk.exe -s $(BUILD)/updater_param.sfo -b $(BUILD)/updater_eboot.bin \
		-a sce_sys/icon0.png=sce_sys/icon0.png \
		$@

$(BUILD)/$(TARGET).elf: $(OBJ)
	$(CC) $(CFLAGS) $(LDFLAGS) $(OBJ) $(LDLIBS) -o $@

$(BUILD)/eboot.bin: $(BUILD)/$(TARGET).elf
	$(TOOLCHAIN)/vita-elf-create.exe $< $(BUILD)/$(TARGET).velf
	$(TOOLCHAIN)/vita-make-fself.exe -s -a 0x2808000000000000 $(BUILD)/$(TARGET).velf $@

sce_sys/param.sfo: Makefile src/version.h
	$(TOOLCHAIN)/vita-mksfoex.exe -s TITLE_ID=$(TITLEID) -s APP_VER=01.10 -s VERSION=01.10 -d ATTRIBUTE2=12 "$(TITLE)" $@

$(TARGET).vpk: $(BUILD)/eboot.bin $(BUILD)/updater.vpk sce_sys/param.sfo assets/Poppins-Regular.ttf assets/Poppins-SemiBold.ttf assets/cacert.pem assets/sections.png sce_sys/icon0.png sce_sys/livearea/contents/bg.png sce_sys/livearea/contents/startup.png sce_sys/livearea/contents/template.xml
	$(TOOLCHAIN)/vita-pack-vpk.exe -s sce_sys/param.sfo -b $(BUILD)/eboot.bin \
		-a sce_sys/icon0.png=sce_sys/icon0.png \
		-a sce_sys/livearea/contents/bg.png=sce_sys/livearea/contents/bg.png \
		-a sce_sys/livearea/contents/startup.png=sce_sys/livearea/contents/startup.png \
		-a sce_sys/livearea/contents/template.xml=sce_sys/livearea/contents/template.xml \
		-a assets/Poppins-Regular.ttf=assets/Poppins-Regular.ttf \
		-a assets/Poppins-SemiBold.ttf=assets/Poppins-SemiBold.ttf \
		-a assets/cacert.pem=assets/cacert.pem \
		-a assets/sections.png=assets/sections.png \
		-a assets/icon0.png=assets/icon0.png \
		-a $(BUILD)/updater.vpk=assets/updater.vpk \
		$(TARGET).vpk

clean:
	rm -rf $(BUILD) $(TARGET).vpk

.PHONY: all clean
