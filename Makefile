# Makefile for SIDFactoryII linux distribution
#
# Also used to build a 'linux-style' macOS binary for debugging only.
#
# There is a 'proper' macOS Makefile in /macos, which compiles and
# packages a self-contained SIDFactoryII.app, and distribution disk image.
#
# Prerequisites:
# - gnu make
# - g++ (Xcode with command line utilities on macOS)
# - git
# - sdl2
# - libusb-1.0 and pkg-config (USBSID-Pico and HardSID 4U output, not needed on macOS)
# - libasound2 (LINUXAUDIO=ALSA, default) or libjack (LINUXAUDIO=JACK)
#
# Make an executable:
#   make
#
# Make a complete distribution:
#   make dist
#
# Make an executable that finds a simulated HardSID 4U, see tools/hardsid4u-sim:
#   make hardsid4u-sim
#
# Clean build artifacts:
#   make clean
#
# Build artifacts are in /artifacts

PLATFORM=LINUX
# MIDI backend on Linux: ALSA or JACK, override with `make LINUXAUDIO=JACK` or the environment
LINUXAUDIO?=ALSA

APP_NAME=SIDFactoryII
BUILD_NR= $(shell git show --no-patch --format='%cs').$(shell git rev-parse --short HEAD)
ARTIFACTS_FOLDER=artifacts
DIST_FOLDER=$(ARTIFACTS_FOLDER)/$(APP_NAME)_$(PLATFORM)_$(LINUXAUDIO)_$(BUILD_NR)

# SF2 sources
PROJECT_ROOT=./SIDFactoryII
SOURCE=$(PROJECT_ROOT)/source
SRC_TMP=$(PROJECT_ROOT)/main.cpp $(shell find $(SOURCE) -name "*.cpp")
SRC=$(patsubst %miniz_tester.cpp,,$(SRC_TMP))

# Artifacts
EXE=$(ARTIFACTS_FOLDER)/$(APP_NAME)

# Compiler
CC=g++
CC_FLAGS=$(shell sdl2-config --cflags) -I$(SOURCE) -D_SF2_$(PLATFORM) -D_BUILD_NR=\"$(BUILD_NR)\" -std=gnu++14 -g
LINKER_FLAGS=$(shell sdl2-config --libs) -flto

# USBSID-Pico and HardSID 4U output
ifeq ($(PLATFORM),MACOS)
	# Never link libusb from Homebrew: some versions of macOS crash when it opens a HardSID 4U,
	# see libs/libusb/README.md
	LIBUSB_ROOT=libs/libusb
	LIBUSB_SRC=core descriptor hotplug io strerror sync os/darwin_usb os/events_posix os/threads_posix
	LIBUSB_OBJ=$(LIBUSB_SRC:%=$(ARTIFACTS_FOLDER)/libusb/%.o)
	CC_FLAGS := $(CC_FLAGS) -I$(LIBUSB_ROOT)/libusb
	LINKER_FLAGS := $(LINKER_FLAGS) -framework IOKit -framework Security -lobjc -lpthread
else
  # Goals clean and ubuntu (build in a container) need no host libraries
  ifneq ($(filter-out clean ubuntu,$(or $(MAKECMDGOALS),all)),)
    ifneq ($(shell pkg-config --exists libusb-1.0 && echo found),found)
      $(error libusb-1.0 and pkg-config are required for USBSID-Pico and HardSID 4U output, see DEVELOPMENT.md)
    endif
  endif

	CC_FLAGS := $(CC_FLAGS) $(shell pkg-config --cflags libusb-1.0)
	LINKER_FLAGS := $(LINKER_FLAGS) $(shell pkg-config --libs libusb-1.0) -lpthread
endif

# MIDI library flags come from pkg-config, a distribution may keep the library in its own folder.
# Plain linker flag when the query returns nothing
ifeq ($(PLATFORM),LINUX)
	ifeq ($(LINUXAUDIO),JACK)
		CC_FLAGS := $(CC_FLAGS) -D__UNIX_JACK__ $(shell pkg-config --cflags jack 2>/dev/null)
		LINKER_FLAGS := $(LINKER_FLAGS) $(or $(shell pkg-config --libs jack 2>/dev/null),-ljack)
	endif

	ifeq ($(LINUXAUDIO),ALSA)
		CC_FLAGS := $(CC_FLAGS) -D__LINUX_ALSA__ $(shell pkg-config --cflags alsa 2>/dev/null)
		LINKER_FLAGS := $(LINKER_FLAGS) $(or $(shell pkg-config --libs alsa 2>/dev/null),-lasound)
	endif
endif

ifeq ($(PLATFORM),MACOS)
	CC_FLAGS := $(CC_FLAGS) -D__MACOSX_CORE__
	LINKER_FLAGS := $(LINKER_FLAGS) \
	-framework ApplicationServices \
	-framework CoreMIDI \
	-framework CoreAudio \
	-framework CoreFoundation
endif

ifneq ($(TARGET),DEBUG)
  # optimizations, don't play well with debugging
	CC_FLAGS := $(CC_FLAGS) -O2 -flto -DNDEBUG
endif


# Rule to compile .o from .cpp. -MMD writes a .d file next to the object that lists the headers
# it was built from, a changed header rebuilds every object that includes it
%.o: %.cpp
	$(CC) $(CC_FLAGS) -MMD -MP -c $< -o $@

# Rule to compile vendored libusb. Kept apart from the objects of macos/Makefile, which has other targets
$(ARTIFACTS_FOLDER)/libusb/%.o: libs/libusb/libusb/%.c libs/libusb/Xcode/config.h
	mkdir -p $(dir $@)
	gcc -O2 -Ilibs/libusb/Xcode -Ilibs/libusb/libusb -c $< -o $@

# Rule to compile .o from .c
%.o: %.c
	gcc -c $< -o $@

# Determine all .o files to be built
OBJ = $(SRC:.cpp=.o) $(SOURCE)/libraries/miniz/miniz.o

# Header dependencies written by the compiler. They define targets, keep the executable the default goal
.DEFAULT_GOAL := $(EXE)
-include $(OBJ:.o=.d)

# Compile SIDFactoryII
$(EXE): $(OBJ) $(LIBUSB_OBJ) $(ARTIFACTS_FOLDER) \
$(ARTIFACTS_FOLDER)/drivers \
$(ARTIFACTS_FOLDER)/overlay \
$(ARTIFACTS_FOLDER)/color_schemes \
$(ARTIFACTS_FOLDER)/config/config.ini
	$(CC) $(OBJ) $(LIBUSB_OBJ) $(LINKER_FLAGS) -o $(EXE)

# Same objects, linked with a simulated HardSID 4U instead of libusb
SIM_OBJ=tools/hardsid4u-sim/fake_libusb.o
-include $(SIM_OBJ:.o=.d)

.PHONY: hardsid4u-sim
hardsid4u-sim: $(EXE)_hardsid4u_sim

$(EXE)_hardsid4u_sim: $(EXE) $(SIM_OBJ)
	$(CC) $(OBJ) $(SIM_OBJ) $(filter-out -lusb-1.0,$(LINKER_FLAGS)) -o $@

$(ARTIFACTS_FOLDER)/drivers: $(PROJECT_ROOT)/drivers
	cp -r $(PROJECT_ROOT)/drivers $(ARTIFACTS_FOLDER)

$(ARTIFACTS_FOLDER)/overlay: $(PROJECT_ROOT)/overlay
	cp -r $(PROJECT_ROOT)/overlay $(ARTIFACTS_FOLDER)

$(ARTIFACTS_FOLDER)/color_schemes: $(PROJECT_ROOT)/color_schemes
	cp -r $(PROJECT_ROOT)/color_schemes $(ARTIFACTS_FOLDER)

$(ARTIFACTS_FOLDER)/config/config.ini: $(ARTIFACTS_FOLDER)/config ${PROJECT_ROOT}/config.ini
	cp $(PROJECT_ROOT)/config.ini $@

$(ARTIFACTS_FOLDER)/config:
	mkdir -p $@

# Create a distribution folder with executables and resources
.PHONY: dist
dist: $(EXE) $(DIST_FOLDER)
	strip $(EXE)
	mv $(EXE) $(DIST_FOLDER)
	mkdir -p ${DIST_FOLDER}/config
	mv $(ARTIFACTS_FOLDER)/drivers $(DIST_FOLDER)
	mv $(ARTIFACTS_FOLDER)/overlay $(DIST_FOLDER)
	mv $(ARTIFACTS_FOLDER)/color_schemes $(DIST_FOLDER)
	mv $(ARTIFACTS_FOLDER)/config $(DIST_FOLDER)
	cp -r $(PROJECT_ROOT)/music $(DIST_FOLDER)
	cp -r dist/documentation $(DIST_FOLDER)
	cp $(PROJECT_ROOT)/COPYING $(DIST_FOLDER)
	cp $(SOURCE)/runtime/emulation/hardsid/LICENSE-hardsid4u $(DIST_FOLDER)

$(ARTIFACTS_FOLDER):
	mkdir -p $@

$(DIST_FOLDER):
	mkdir -p $@

.PHONY: clean
clean:
	rm ${OBJ} || true
	rm -f $(OBJ:.o=.d) $(SIM_OBJ) $(SIM_OBJ:.o=.d)
	rm -rf $(ARTIFACTS_FOLDER) || true

# Local development specific

.PHONY: run
run: $(EXE)
	cd $(ARTIFACTS_FOLDER) && ./$(APP_NAME) "../SIDFactoryII/music/Laxity/Laxity - Farfisa.sf2"


.PHONY: debug
debug: $(EXE)
	cd $(ARTIFACTS_FOLDER) && lldb $(APP_NAME)

# For local development with ccls, make this file first
compile_commands.json: clean
	bear -- make TARGET=DEBUG PLATFORM=$(PLATFORM)

# --- DOCKER BUILD FOR UBUNTU ---

TMP_CONTAINER=sf2_build_tmp

# Compile with the Ubuntu image
BUILD_IMAGE_UBUNTU=sidfactory2/build-ubuntu

.PHONY: ubuntu
ubuntu:
	docker container rm $(TMP_CONTAINER) || true
	docker build -t $(BUILD_IMAGE_UBUNTU) .
	docker run --name $(TMP_CONTAINER) $(BUILD_IMAGE_UBUNTU)
	docker cp $(TMP_CONTAINER):/home/$(ARTIFACTS_FOLDER) .
	docker container rm $(TMP_CONTAINER)
