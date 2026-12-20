# GenAI use: I discussed my ideas for the first version of this design with
# Claude Opus 5.5. Claude wrote the later versions, including this file,
# during debugging and code review, after I confirmed each change, and I
# checked each of them. I code-reviewed the complete file and all comments
# myself (with wording suggested by Claude).

# Build and run the Lab 3 RAM mapper.
#   make         build ram_mapper
#   make run     map the Stratix-IV-like architecture (-d) into mapping.txt
#   make check   run the course checker on mapping.txt (checker on Linux, checker_mac on a Mac)
# Optional search viewer (see README_viewer.txt), in this order:
#   make trace   map again and also save every search step in trace.txt
#   make view    write viewer.html from trace.txt and open it in the web browser (needs Python 3 only)
#   make clean   remove the program, trace.txt and viewer.html (mapping.txt is kept)

CXX      = g++
CXXFLAGS = -std=c++17 -O2 -pthread -ffp-contract=off -Wall -Wextra
SOURCES  = $(wildcard src/*.cpp)
HEADERS  = $(wildcard src/*.h)
INPUTS   = logical_rams.txt logic_block_count.txt

# The course gives one checker for Linux and one for a Mac.
ifeq ($(shell uname),Darwin)
CHECKER  = ./checker_mac
else
CHECKER  = ./checker
endif

ram_mapper: $(SOURCES) $(HEADERS)
	$(CXX) $(CXXFLAGS) -o $@ $(SOURCES)

run: ram_mapper
	./ram_mapper -d $(INPUTS) mapping.txt

check: run
	$(CHECKER) -d $(INPUTS) mapping.txt

trace: ram_mapper
	./ram_mapper -d --trace trace.txt $(INPUTS) mapping.txt

view:
	python3 show_mapping.py $(INPUTS) mapping.txt trace.txt

clean:
	rm -f ram_mapper trace.txt viewer.html

.PHONY: run check trace view clean
