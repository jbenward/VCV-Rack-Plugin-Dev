# Path to the Rack SDK. Override on the command line, e.g.: make RACK_DIR=/c/Users/you/Rack-SDK
RACK_DIR ?= ../Rack-SDK

FLAGS +=
CFLAGS +=
CXXFLAGS +=
LDFLAGS +=

SOURCES += $(wildcard src/*.cpp)

include $(RACK_DIR)/plugin.mk
