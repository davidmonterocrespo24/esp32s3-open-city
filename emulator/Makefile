# PC builds of Open City.
#   make            -> open_city_emu.exe   (Raylib window, Windows/MinGW)
#   make headless   -> open_city_headless  (no window; writes PPM frames)
#
# Both compile the SAME game sources as the ESP32 (every ../open_city/*.cpp;
# the ESP32-only files are guarded by ARDUINO_ARCH_ESP32 and compile to
# nothing here). Only Arduino.cpp, host_io.cpp and the frontends (main*.cpp)
# are PC-specific. New game .cpp files need no change here.

# Default Raylib path. Change this if your Raylib installation is different.
RAYLIB_PATH ?= C:/raylib

GAME_DIR  = ../open_city
CXX      ?= g++
CXXFLAGS  = -I. -I$(GAME_DIR) -O2 -std=c++17 -Wall -Wno-unused-function -Wno-unused-variable

GAME_SRCS = $(wildcard $(GAME_DIR)/*.cpp)
GAME_HDRS = $(wildcard $(GAME_DIR)/*.h)
HOST_SRCS = Arduino.cpp host_io.cpp open_city_wrapper.cpp

all: open_city_emu.exe

open_city_emu.exe: main.cpp $(HOST_SRCS) $(GAME_SRCS) $(GAME_HDRS) host_io.h Arduino.h $(GAME_DIR)/open_city.ino
	$(CXX) $(CXXFLAGS) -I$(RAYLIB_PATH)/include main.cpp $(HOST_SRCS) $(GAME_SRCS) -o $@ \
	  -L$(RAYLIB_PATH)/lib -lraylib -lopengl32 -lgdi32 -lwinmm -static-libgcc -static-libstdc++

headless: open_city_headless

open_city_headless: main_headless.cpp $(HOST_SRCS) $(GAME_SRCS) $(GAME_HDRS) host_io.h Arduino.h $(GAME_DIR)/open_city.ino
	$(CXX) $(CXXFLAGS) main_headless.cpp $(HOST_SRCS) $(GAME_SRCS) -o $@

clean:
	-rm -f open_city_emu.exe open_city_headless open_city_headless.exe *.o

.PHONY: all headless clean
