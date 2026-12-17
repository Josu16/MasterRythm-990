CIRCLE := third_party/circle
MODULES := lib lib/sched lib/sound lib/usb lib/input lib/fs addon/fatfs

.PHONY: sampler circle clean $(MODULES)

sampler: circle
	@mkdir -p build
	$(MAKE) -C build -f ../firmware.mk kernel8.img

circle: $(MODULES)

$(MODULES):
	$(MAKE) -C $(CIRCLE)/$@

clean:
	$(RM) build/*.d build/*.o build/*.elf build/*.lst build/*.img build/*.map
	@for module in $(MODULES); do \
		$(MAKE) -C $(CIRCLE)/$$module CHECK_DEPS=0 clean || exit 1; \
	done
