# Se ejecuta desde build/ para que las reglas de Circle generen aquí la imagen.
CIRCLEHOME := ../third_party/circle
vpath %.cpp ../src
EXTRAINCLUDE += -I../src -I../../shared/include
OBJS := main.o kernel.o HyperNaturalSoundGenerator.o Kit.o Nxac.o Sampler.o
CPPFLAGS += -ffp-contract=off

LIBS := $(CIRCLEHOME)/addon/fatfs/libfatfs.a \
        $(CIRCLEHOME)/lib/sched/libsched.a \
        $(CIRCLEHOME)/lib/sound/libsound.a \
        $(CIRCLEHOME)/lib/usb/libusb.a \
        $(CIRCLEHOME)/lib/input/libinput.a \
        $(CIRCLEHOME)/lib/fs/libfs.a \
        $(CIRCLEHOME)/lib/libcircle.a

include $(CIRCLEHOME)/Rules.mk
-include $(DEPS)
