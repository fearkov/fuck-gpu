CXX ?= g++
CXXFLAGS ?= -std=c++20 -O2 -Wall -Wextra
GTK_FLAGS := $(shell pkg-config --cflags --libs gtk4)

all: gpu-viewer

gpu-viewer: gui.cpp
	$(CXX) $(CXXFLAGS) $(GTK_FLAGS) gui.cpp -o $@

web: server.cpp
	$(CXX) $(CXXFLAGS) server.cpp -o gpu-server

clean:
	rm -f gpu-viewer gpu-server

.PHONY: all web clean