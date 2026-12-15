RACK_DIR ?= ../Rack-SDK
SOURCES += $(wildcard src/*.cpp)
DISTRIBUTABLES += res
include $(RACK_DIR)/plugin.mk
# (el SDK pide C++11; el codigo de DAWAAAH! es C++17)
CXXFLAGS := $(filter-out -std=c++11,$(CXXFLAGS)) -std=c++17
