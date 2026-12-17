# PlatformIO puede estar en el PATH o en el entorno de la extensión de VS Code.
PIO ?= $(or $(shell command -v pio),$(HOME)/.platformio/penv/bin/pio)

.PHONY: all teensy upload monitor sampler circle test clean

all: teensy sampler

teensy:
	"$(PIO)" run -e teensy41

upload:
	"$(PIO)" run -e teensy41 -t upload

monitor:
	"$(PIO)" device monitor -e teensy41

sampler circle:
	$(MAKE) -C HyperNaturalSG $@

test:
	@mkdir -p shared/build
	$(CXX) -std=c++11 -Wall -Wextra -Ishared/include -IABRSecuencer/src \
		ABRSecuencer/src/SGSettings.cpp shared/test/hn_protocol.cpp -o shared/build/hn_protocol
	./shared/build/hn_protocol
	$(MAKE) -C HyperNaturalSG test

clean:
	$(MAKE) -C HyperNaturalSG clean
	$(RM) shared/build/hn_protocol
	"$(PIO)" run -e teensy41 -t clean
