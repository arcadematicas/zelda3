TARGET_EXEC:=zelda3
SRCS:=$(wildcard src/*.c snes/*.c hd2d/*.c third_party/rcheevos/src/runtime/*.c third_party/rcheevos/src/util/*.c) third_party/gl_core/gl_core_3_1.c third_party/opus-1.3.1-stripped/opus_decoder_amalgam.c
CXXSRCS:=$(wildcard hd2d/*.cpp)
OBJS:=$(SRCS:%.c=%.o) $(CXXSRCS:%.cpp=%.o)
PYTHON:=/usr/bin/env python3
CFLAGS:=$(if $(CFLAGS),$(CFLAGS),-O2 -Werror) -I .
RA_CFLAGS:=-Ithird_party/rcheevos/include -Ithird_party/rcheevos/src
CFLAGS:=${CFLAGS} $(shell sdl2-config --cflags) -DSYSTEM_VOLUME_MIXER_AVAILABLE=0

ifeq (${OS},Windows_NT)
    WINDRES:=windres
    RES:=zelda3.res
    CFLAGS:=${CFLAGS} -D_USE_MATH_DEFINES
    SDLFLAGS:=-Wl,-Bstatic $(shell sdl2-config --static-libs)
else
    SDLFLAGS:=$(shell sdl2-config --libs) -lm -pthread
endif

.PHONY: all clean clean_obj clean_gen test-terrain

all: $(TARGET_EXEC) zelda3_assets.dat
$(TARGET_EXEC): $(OBJS) $(RES)
	$(CXX) $^ -o $@ $(LDFLAGS) $(SDLFLAGS)
%.o : %.cpp
	$(CXX) -std=c++17 -c $(CFLAGS) $< -o $@
%.o : %.c
	$(CC) -c $(CFLAGS) $(RA_CFLAGS) $< -o $@

$(RES): src/platform/win32/zelda3.rc
	@echo "Generating Windows resources"
	@$(WINDRES) $< -O coff -o $@

zelda3_assets.dat:
	@echo "Extracting game resources"
	$(PYTHON) assets/restool.py --extract-from-rom

clean: clean_obj clean_gen
clean_obj:
	@$(RM) $(OBJS) $(TARGET_EXEC) tests/terrain-test.out
clean_gen:
	@$(RM) $(RES) zelda3_assets.dat assets/zelda3_assets.dat assets/*.txt tables/*.png assets/sprites/*.png assets/*.yaml
	@rm -rf assets/__pycache__ assets/dungeon assets/img assets/overworld assets/sound
# Everything that shares the HD-2D headers
# A changed header rebuilds everything that may use it.
$(OBJS): $(wildcard hd2d/*.h src/*.h snes/*.h)


# ROM-free terrain checks. Use production mesh builders without the game entry point.
test-terrain: tests/terrain-test.out
	./tests/terrain-test.out

tests/terrain-test.out: tests/terrain-test.cpp hd2d/terrain.o hd2d/rooms.o hd2d/towers.o hd2d/grove.o hd2d/pipes.o
	$(CXX) -std=c++17 $(CFLAGS) $^ -o $@ $(LDFLAGS)
