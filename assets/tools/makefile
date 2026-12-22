CXX = g++
CXXFLAGS = -std=c++11 -O2 -Wall -Wextra

TARGETS = lr_pack_gen lr_convert

.PHONY: all clean

all: $(TARGETS)

lr_pack_gen: lr_pack_gen.cpp
	$(CXX) $(CXXFLAGS) $< -o $@

lr_convert: lr_convert.cpp
	$(CXX) $(CXXFLAGS) $< -o $@

clean:
	rm -f $(TARGETS)
