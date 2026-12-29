CXXFLAGS = -pthread -std=c++20 -Wall -Wextra -Wpedantic -O2
shaftscope: main.cpp sensor.hpp spectrum.hpp stream.hpp
	$(CXX) $(CXXFLAGS) $< -o $@

test_driver: test.cpp sensor.hpp spectrum.hpp stream.hpp
	$(CXX) $(CXXFLAGS) $< -o $@

.PHONY: test clean
test: shaftscope test_driver
	./test_driver
	sh check.sh
	python3 -m unittest -v test_monitor

clean:
	rm -f shaftscope test_driver
