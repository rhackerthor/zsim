CIRCT_ROOT := $(CURDIR)/tools/circt
CXX        := g++
CXXFLAGS   := -std=c++17 -O2 -Wall -Wextra -fno-rtti \
              -D_GNU_SOURCE -D_GLIBCXX_USE_CXX11_ABI=1 \
              -D__STDC_CONSTANT_MACROS -D__STDC_FORMAT_MACROS -D__STDC_LIMIT_MACROS \
              -isystem $(CIRCT_ROOT)/include
LDFLAGS    := -L$(CIRCT_ROOT)/lib -Wl,-rpath,$(CIRCT_ROOT)/lib
LDLIBS     := -lCIRCTHW -lCIRCTComb -lCIRCTSeq \
              -lMLIRParser -lMLIRIR -lMLIRSupport -lLLVMSupport

SRC_DIR   := src
BUILD_DIR := build
TARGET    := $(BUILD_DIR)/zsim
SRCS      := $(SRC_DIR)/main.cpp
HDRS      := $(wildcard $(SRC_DIR)/*.hpp)

.PHONY: all clean bear test

all: $(TARGET)

$(TARGET): $(SRCS) $(HDRS)
	@mkdir -p $(BUILD_DIR)
	$(CXX) $(CXXFLAGS) $(SRCS) $(LDFLAGS) $(LDLIBS) -o $@

bear: clean
	bear --output $(CURDIR)/compile_commands.json -- $(MAKE) all

test: $(TARGET)
	./$(TARGET) $(CURDIR)/test/top.mlir

clean:
	rm -rf $(BUILD_DIR)
