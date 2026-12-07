# vcr: VCR rewind look and sound for emulators. make builds the two
# libraries into build/ and the test program, vcr_test, here.
#
#   build/libvcr.a      the picture and the sound (plain C99 and libm)
#   build/libvcr_sdl.a  the "<< REWIND" on-screen display (SDL2)
#   vcr_test            the checks, headless (./vcr_test, or make test)
#
# Needs a C compiler and SDL2: sdl2-config (Homebrew's brew install sdl2, or
# a Linux distribution's libsdl2-dev), or on macOS SDL2.framework in
# /Library/Frameworks.
#
#   make                build the libraries and vcr_test
#   make libvcr         just build/libvcr.a, which needs no SDL
#   make test           build and run vcr_test
#   make clean

CC		?= cc
AR		?= ar
B		:= build

CFLAGS		?= -g -O2
CFLAGS		+= -std=c99 -Wall -Wextra -Wno-unused-parameter
CPPFLAGS	+= -MMD -MP -Isrc
LDLIBS		+= -lm

# SDL2, only for vcr_sdl and vcr_test
SDL2_CONFIG	?= $(shell command -v sdl2-config 2>/dev/null)
ifneq ($(SDL2_CONFIG),)
SDL_CFLAGS	:= $(shell $(SDL2_CONFIG) --cflags)
SDL_LIBS	:= $(shell $(SDL2_CONFIG) --libs)
else ifeq ($(shell uname -s),Darwin)
SDL_CFLAGS	:= -F/Library/Frameworks -I/Library/Frameworks/SDL2.framework/Headers
SDL_LIBS	:= -F/Library/Frameworks -framework SDL2 -Wl,-rpath,/Library/Frameworks
endif

LIBVCR		:= $(B)/libvcr.a
LIBVCR_SDL	:= $(B)/libvcr_sdl.a

all: $(LIBVCR) $(LIBVCR_SDL) vcr_test

libvcr: $(LIBVCR)

test: vcr_test
	./vcr_test

$(LIBVCR): $(B)/vcr.o
$(LIBVCR_SDL): $(B)/vcr_sdl.o

$(B)/%.a:
	@mkdir -p $(@D)
	rm -f $@
	$(AR) rcs $@ $^

$(B)/%.o: src/%.c
	@mkdir -p $(@D)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c -o $@ $<

$(B)/vcr_test.o: test/vcr_test.c
	@mkdir -p $(@D)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c -o $@ $<

# The objects that see SDL
$(B)/vcr_sdl.o $(B)/vcr_test.o: CPPFLAGS += $(SDL_CFLAGS)

vcr_test: $(B)/vcr_test.o $(LIBVCR_SDL) $(LIBVCR)
	$(CC) $(LDFLAGS) -o $@ $^ $(SDL_LIBS) $(LDLIBS)

clean:
	rm -rf $(B) vcr_test

-include $(wildcard $(B)/*.d)

.PHONY: all libvcr test clean
