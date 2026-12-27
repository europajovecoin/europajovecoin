# EuropaJoveCoin seed node - build on Linux.   Needs: g++ (C++17), make, libsodium-dev
#   sudo apt install g++ make libsodium-dev && make

CXX      ?= g++
# Hardening flags: stack protector, libc buffer checks, position independent code (ASLR), read-only relocations.
CXXFLAGS ?= -std=c++17 -O2 -Wall -fstack-protector-strong -U_FORTIFY_SOURCE -D_FORTIFY_SOURCE=2 -fPIE
LDFLAGS  ?= -pie -Wl,-z,relro,-z,now
LDLIBS    = -lsodium -pthread

CORE     = ../core
CORE_SRC = blockchain blok hex_utils kwoty podpis_seeda portfel sha256 siec synchronizacja transakcja wezly zapis
OBJ      = build/main.o $(CORE_SRC:%=build/%.o)

ejc_seed: $(OBJ)
	$(CXX) $(CXXFLAGS) $(LDFLAGS) -o $@ $^ $(LDLIBS)

build/main.o: main.cpp $(wildcard $(CORE)/*.h)
	@mkdir -p build
	$(CXX) $(CXXFLAGS) -I$(CORE) -pthread -c main.cpp -o $@

build/%.o: $(CORE)/%.cpp $(wildcard $(CORE)/*.h)
	@mkdir -p build
	$(CXX) $(CXXFLAGS) -I$(CORE) -pthread -c $< -o $@

clean:
	rm -rf build ejc_seed

.PHONY: clean
