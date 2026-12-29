CXXFLAGS = -std=c++20 -Wall -Wextra -Wpedantic -O2
shaftscope: main.cpp sensor.hpp spectrum.hpp
	$(CXX) $(CXXFLAGS) $< -o $@
