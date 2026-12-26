CXX      := /usr/bin/clang++
CXXFLAGS := -std=c++20 -O3 -ffast-math -march=native -Wall -Wextra -MMD -MP
SRC      := $(wildcard src/*.cpp)
OBJ      := $(SRC:src/%.cpp=build/%.o)
BIN      := build/tornado
FFMPEG   ?= ffmpeg
T        ?= 22.5

all: $(BIN)

$(BIN): $(OBJ)
	$(CXX) $(OBJ) -o $@

build/%.o: src/%.cpp Makefile | build
	$(CXX) $(CXXFLAGS) -c $< -o $@

build out:
	mkdir -p $@

video: $(BIN) | out
	$(BIN) --out out/tornado_dashcam.mp4

preview: $(BIN) | out
	$(BIN) --scale 0.5 --out out/preview.mp4

still: $(BIN) | out
	$(BIN) --frame $(T) --out out/still_$(T).ppm
	$(FFMPEG) -loglevel error -y -i out/still_$(T).ppm out/still_$(T).png
	rm -f out/still_$(T).ppm

clean:
	rm -rf build

-include $(OBJ:.o=.d)
.PHONY: all video preview still clean
