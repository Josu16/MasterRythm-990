CIRCLE := third_party/circle
MODULES := lib lib/sched lib/sound lib/usb lib/input lib/fs addon/fatfs
HOSTFLAGS := -std=c++14 -O3 -ffp-contract=off -Wall -Wextra -pthread -I../shared/include -Isrc
ENGINE := src/Nxac.cpp src/Kit.cpp src/Sampler.cpp
HEADERS := src/Nxac.h src/Kit.h src/Sampler.h src/RenderTeam.h ../shared/include/HNProtocol.h

.PHONY: sampler circle clean $(MODULES) test kits verify demo

sampler: circle
	@mkdir -p build
	$(MAKE) -C build -f ../firmware.mk kernel8.img

circle: $(MODULES)

$(MODULES):
	$(MAKE) -C $(CIRCLE)/$@

build/probe: tools/probe.cpp $(ENGINE) $(HEADERS)
	@mkdir -p build
	$(CXX) $(HOSTFLAGS) $(CXXFLAGS) $(ENGINE) $< -o $@

build/reference: tests/reference.cpp $(ENGINE) $(HEADERS)
	@mkdir -p build
	$(CXX) $(HOSTFLAGS) $(CXXFLAGS) $(ENGINE) $< -o $@

build/test-sampler: tests/sampler.cpp $(ENGINE) $(HEADERS)
	@mkdir -p build
	$(CXX) $(HOSTFLAGS) $(CXXFLAGS) $(ENGINE) $< -o $@

test: build/test-sampler
	./build/test-sampler

kits:
	python3 -B tools/kit.py kits/pearl.json build/PEARL.HNK
	python3 -B tools/kit.py kits/gospel.json build/KIT.HNK
	python3 -B tools/kit.py kits/gospel20.json build/GOSPEL20.HNK

verify: build/reference
	python3 -B tests/reference.py kits/pearl.json build/PEARL.HNK
	python3 -B tests/reference.py kits/gospel.json build/KIT.HNK
	python3 -B tests/reference.py kits/gospel20.json build/GOSPEL20.HNK

demo: build/probe
	./build/probe build/KIT.HNK build/Gospel.wav
	./build/probe build/GOSPEL20.HNK build/Gospel20.wav

clean:
	$(RM) build/probe build/reference build/test-sampler
	$(RM) build/*.d build/*.o build/*.elf build/*.lst build/*.img build/*.map
	@for module in $(MODULES); do \
		$(MAKE) -C $(CIRCLE)/$$module CHECK_DEPS=0 clean || exit 1; \
	done
