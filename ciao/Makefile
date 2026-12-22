CXX ?= g++
CXXFLAGS ?= -std=c++20 -O2 -Wall -Wextra
CIAO_SRCS = ciao/lexer.cpp ciao/parser.cpp ciao/monitor.cpp ciao/example_app.cpp
TOOLS = build/ciao_monitor build/ciao_unit_tests build/ciao_batch build/ciao_bench \
        build/ciao_property_tests build/ciao_diff_fuzz

all: $(TOOLS)

build/ciao_monitor: $(CIAO_SRCS) ciao/main.cpp
	@mkdir -p build
	$(CXX) $(CXXFLAGS) -Iciao -o $@ $(CIAO_SRCS) ciao/main.cpp

build/ciao_unit_tests: $(CIAO_SRCS) ciao/unit_tests.cpp
	@mkdir -p build
	$(CXX) $(CXXFLAGS) -Iciao -o $@ $(CIAO_SRCS) ciao/unit_tests.cpp

build/ciao_batch: ciao/lexer.cpp ciao/parser.cpp ciao/monitor.cpp ciao/batch.cpp
	@mkdir -p build
	$(CXX) $(CXXFLAGS) -Iciao -o $@ $^

build/ciao_bench: ciao/lexer.cpp ciao/parser.cpp ciao/monitor.cpp ciao/bench.cpp
	@mkdir -p build
	$(CXX) $(CXXFLAGS) -Iciao -o $@ $^

build/ciao_property_tests: ciao/lexer.cpp ciao/parser.cpp ciao/monitor.cpp ciao/property_tests.cpp
	@mkdir -p build
	$(CXX) $(CXXFLAGS) -Iciao -o $@ $^

build/ciao_diff_fuzz: ciao/lexer.cpp ciao/parser.cpp ciao/monitor.cpp ciao/diff_fuzz.cpp
	@mkdir -p build
	$(CXX) $(CXXFLAGS) -Iciao -o $@ $^

clean:
	rm -f $(TOOLS)

.PHONY: all clean
