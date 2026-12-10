R := vendor/portmaster-unity/runtime
H := $(R)/thirdparty/libhybris/hybris
O := build/out
CPPFLAGS := -D_GNU_SOURCE -D_LARGEFILE64_SOURCE \
    -I$(R)/loader -I$(R)/android -I$(R)/jni -I$(R)/jni/include \
    -I$(R)/loader/hybris -I$(H)/include -I$(H)/common
CFLAGS := -O1 -g -fno-omit-frame-pointer -fPIC -ffunction-sections -w
CXXFLAGS := $(CFLAGS)
LDLIBS := -lSDL2 -lEGL -lGLESv2 -lz -ldl -lpthread -lm -lrt

SOURCES_C := $(addprefix src/,brawlhalla_host.c air_files.c air_egl.c air_fre.c \
    air_input.c air_alloc.c air_hybris_compat.c opensles.c) \
    $(addprefix $(R)/loader/,so_loader.c relayout.c eglproc.c fastclock.c) \
    $(addprefix $(R)/android/,log_shim.c native_window.c asset_manager.c \
        looper_input_sensor.c choreographer.c egl_glue.c) \
    $(R)/jni/fakejni.c \
    $(addprefix $(H)/common/,sysconf.c hooks_shm.c logging.c strlcpy.c strlcat.c \
        legacy_properties/properties.c legacy_properties/cache.c legacy_properties/runtime_cache.c) \
    $(H)/properties/hybris_properties.c
SOURCES_CPP := $(H)/common/dso_handle_counters.cpp
SOURCES_ASM := $(R)/loader/bionic_setjmp.S
OBJECTS := $(addprefix $(O)/,$(SOURCES_C:.c=.o) $(SOURCES_CPP:.cpp=.o) $(SOURCES_ASM:.S=.o))
TARGET := $(O)/brawlhalla_host.aarch64

.PHONY: all
all: $(TARGET)

$(TARGET): $(OBJECTS)
	$(CXX) -rdynamic -o $@ $(OBJECTS) $(LDLIBS)

$(O)/%.o: %.c
	@mkdir -p $(dir $@)
	$(CC) $(CPPFLAGS) $(CFLAGS) -MMD -MP -c $< -o $@

$(O)/%.o: %.cpp
	@mkdir -p $(dir $@)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -MMD -MP -c $< -o $@

$(O)/%.o: %.S
	@mkdir -p $(dir $@)
	$(CC) $(CPPFLAGS) -MMD -MP -c $< -o $@

-include $(OBJECTS:.o=.d)
