# Test of the HardSID 4U and UPlay output on a simulated device, see README.md
#
#   make test               build and run the test
#   make test SANITIZE=thread   same, with a sanitizer
#   make clean

SOURCE=../../SIDFactoryII/source
BUILD=build
TEST=$(BUILD)/test$(SANITIZE)

SRC=test.cpp fake_libusb.cpp $(wildcard $(SOURCE)/runtime/emulation/hardsid/*.cpp)
HEADERS=simulator.h $(wildcard stubs/utils/*.h) $(wildcard $(SOURCE)/runtime/emulation/hardsid/*.h) $(SOURCE)/runtime/emulation/hardwaresid.h

# The stubs go first, they replace the headers of the application
CXX_FLAGS=-std=gnu++14 -g -Wall -Istubs -I$(SOURCE) -I../../libs/libusb/libusb

ifneq ($(SANITIZE),)
	CXX_FLAGS := $(CXX_FLAGS) -fsanitize=$(SANITIZE)
endif

.PHONY: test
test: $(TEST)
	./$(TEST)
	./$(TEST) uplay

$(TEST): $(SRC) $(HEADERS)
	mkdir -p $(BUILD)
	$(CXX) $(CXX_FLAGS) $(SRC) -lpthread -o $@

.PHONY: clean
clean:
	rm -rf $(BUILD)
