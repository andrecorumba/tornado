CXX      := /usr/bin/clang++
CXXFLAGS := -std=c++20 -O3 -ffast-math -march=native -Wall -Wextra -MMD -MP
SRC      := $(wildcard src/*.cpp)
OBJ      := $(SRC:src/%.cpp=build/%.o)
BIN      := build/tornado
FFMPEG   ?= ffmpeg
T        ?= 22.5

# segunda cena: câmera de segurança em Corumbá-MS (reaproveita o núcleo de src/)
CSRC     := $(wildcard corumba/*.cpp)
COBJ     := $(CSRC:corumba/%.cpp=build/corumba_%.o) build/raster.o build/osd.o
CBIN     := build/corumba

all: $(BIN) $(CBIN)

$(BIN): $(OBJ)
	$(CXX) $(OBJ) -o $@

build/%.o: src/%.cpp Makefile | build
	$(CXX) $(CXXFLAGS) -c $< -o $@

$(CBIN): $(COBJ)
	$(CXX) $(COBJ) -o $@

build/corumba_%.o: corumba/%.cpp Makefile | build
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

corumba-video: $(CBIN) | out
	$(CBIN) --out out/corumba_cftv.mp4

corumba-preview: $(CBIN) | out
	$(CBIN) --scale 0.5 --out out/corumba_preview.mp4

corumba-still: $(CBIN) | out
	$(CBIN) --frame $(T) --out out/corumba_$(T).ppm
	$(FFMPEG) -loglevel error -y -i out/corumba_$(T).ppm out/corumba_$(T).png
	rm -f out/corumba_$(T).ppm

clean:
	rm -rf build

-include $(OBJ:.o=.d) $(COBJ:.o=.d)
.PHONY: all video preview still corumba-video corumba-preview corumba-still clean
