# Host test: every shader the GLES 2 (Switch) renderer generates must compile.
# Needs: the patched tree (scripts/build.sh game, or scripts/prepare_tree.sh), host gcc,
# Mesa EGL + GLES 2 + desktop GL (libegl-dev libgles-dev libgl-dev) and glslang-tools.
#   make -C port/tests/shaders
#   make -C port/tests/shaders SAMPLES=20000
#
# Pass criteria:
#   1. every combiner the game precompiles compiles under GLES, with and without world_geometry;
#   2. no random combination fails under GLES unless the desktop (PC) shader for the same
#      combination fails too (those are generator limits the game never reaches, shared
#      with the PC version);
#   3. every GLES shader that compiled is valid GLSL ES 1.00 for glslangValidator.
TREE    ?= ../../../build/src
OUT     ?= ../../../build/shader-test
LUA     ?= ../../../deps/lua
SAMPLES ?= 4000
SRCS     = harness.c $(TREE)/src/pc/gfx/gfx_opengl.c $(TREE)/src/pc/gfx/gfx_cc.c
CFLAGS  := -O1 -g -std=gnu11 -DTARGET_SWITCH=1 -DF3DEX_GBI_2E=1 -D_LANGUAGE_C \
           -DNON_MATCHING=1 -DAVOID_UB=1 -Ishim -I$(TREE) -I$(TREE)/include -I$(TREE)/src -I$(LUA) -w
WRAP    := -Wl,--wrap=glShaderSource -Wl,--wrap=glCreateShader -Wl,--wrap=glCreateProgram

.PHONY: test
test: $(OUT)/harness-gles $(OUT)/harness-desktop
	mkdir -p $(OUT)/gles $(OUT)/desktop
	@echo "== GLES 2 (Switch)"
	EGL_PLATFORM=surfaceless $(OUT)/harness-gles $(SAMPLES) $(OUT)/gles 2>$(OUT)/gles/errors.txt
	@echo "== desktop GL (PC), same combinations"
	-EGL_PLATFORM=surfaceless $(OUT)/harness-desktop $(SAMPLES) $(OUT)/desktop 2>$(OUT)/desktop/errors.txt
	@sort $(OUT)/gles/failures.txt > $(OUT)/gles/failures.sorted
	@sort $(OUT)/desktop/failures.txt > $(OUT)/desktop/failures.sorted
	@only=$$(comm -23 $(OUT)/gles/failures.sorted $(OUT)/desktop/failures.sorted | wc -l); \
	  shared=$$(comm -12 $(OUT)/gles/failures.sorted $(OUT)/desktop/failures.sorted | wc -l); \
	  echo "== failures only under GLES: $$only (shared with the PC shaders: $$shared)"; \
	  [ $$only = 0 ] || { echo "  first GLES-only combinations (program index):"; \
	    comm -23 $(OUT)/gles/failures.sorted $(OUT)/desktop/failures.sorted | head -5; \
	    echo "  details: $(OUT)/gles/errors.txt"; exit 1; }
	@echo "== glslang (GLSL ES 1.00), shaders that compiled:"
	@fail=0; n=0; while read -r f; do n=$$((n+1)); \
	  glslangValidator "$$f" >/dev/null 2>&1 || { fail=$$((fail+1)); [ $$fail -le 3 ] && { echo "  $$f"; glslangValidator "$$f" | grep -m3 ERROR; }; }; \
	  done < $(OUT)/gles/list.txt; \
	  echo "  $$n shaders checked, $$fail invalid"; [ $$fail = 0 ]
	@echo "PASS"

$(OUT)/harness-gles: $(SRCS)
	mkdir -p $(OUT)
	$(CC) $(CFLAGS) -DUSE_GLES=1 -o $@ $(SRCS) $(WRAP) -lEGL -lGLESv2

$(OUT)/harness-desktop: $(SRCS)
	mkdir -p $(OUT)
	$(CC) $(CFLAGS) -DHARNESS_DESKTOP=1 -o $@ $(SRCS) $(WRAP) -lEGL -lGL
