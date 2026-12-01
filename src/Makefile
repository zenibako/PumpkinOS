include common.mak

DIRS=../bin ../lib ../tools ../vfs/app_card/PALM/Programs ../vfs/app_install ../vfs/app_storage ../vfs/app_tos/A ../vfs/app_tos/B ../vfs/app_tos/C/hd
BASE_MODULES=pilrc prcbuild libpit lua libpumpkin libos BOOT Launcher Preferences Command vi LuaSyntax Japanese compat

ifeq ($(OSNAME),GNU/Linux)

ifneq ($(wildcard /usr/include/SDL3/SDL.h),)
WINDOW_MODULE=liblsdl3
else ifneq ($(wildcard /usr/include/SDL2/SDL.h),)
WINDOW_MODULE=liblsdl2
else ifneq ($(wildcard /usr/include/wayland-client.h),)
WINDOW_MODULE=libwwayland
else ifneq ($(wildcard /usr/include/xcb/xcb_ewmh.h),)
WINDOW_MODULE=libwxcb
else
ERROR=make_error
ERROR_MSG=Could not find SDL3, SDL2, Wayland or XCB development headers
endif

ifneq ($(UNICORN),)
UNICORN_MODULE=UnicornArm
else ifneq ($(wildcard /usr/include/unicorn/unicorn.h),)
UNICORN_MODULE=UnicornArm
endif

EXTRA_MODULES=$(UNICORN_MODULE) $(WINDOW_MODULE) libaalsa linux

else ifeq ($(OSNAME),filc)

WINDOW_MODULE=libwnull
UNICORN_MODULE=
EXTRA_MODULES=$(UNICORN_MODULE) $(WINDOW_MODULE) linux

else ifeq ($(OSNAME),Msys)

ifneq ($(UNICORN),)
UNICORN_MODULE=UnicornArm
endif

EXTRA_MODULES=$(UNICORN_MODULE) windows

else ifeq ($(OSNAME),Darwin)

ifeq ($(shell which sdl2-config),)
ERROR=make_error
ERROR_MSG=Could not find sdl2-config (install SDL2 and put its bin dir in PATH)
endif

ifneq ($(UNICORN),)
UNICORN_MODULE=UnicornArm
endif

EXTRA_MODULES=$(UNICORN_MODULE) liblsdl2 linux

else ifeq ($(OSNAME),Haiku)

ifneq ($(UNICORN),)
UNICORN_MODULE=UnicornArm
endif

EXTRA_MODULES=$(UNICORN_MODULE) liblsdl2 haiku

else ifeq ($(OSNAME),Android)

# cross-compiled with the NDK, see build_android.sh in the root directory
ifeq ($(SDL2),)
ERROR=make_error
ERROR_MSG=Set SDL2 to an SDL2 source tree built for Android (build_android.sh does this)
endif
# with the PIM apps, which the dock's hard buttons launch
BASE_MODULES=pilrc prcbuild libpit lua libpumpkin libos BOOT Launcher Preferences DateBook AddressBook ToDoList MemoPad
ifneq ($(UNICORN),)
UNICORN_MODULE=UnicornArm
endif
EXTRA_MODULES=$(UNICORN_MODULE) liblsdl2 android

else ifeq ($(OSNAME),Emscripten)

EMCC=$(shell which emcc)
ifeq ($(wildcard $(EMCC)),)
ERROR=make_error
ERROR_MSG=Emscripten compiler (emcc) was not found in your PATH
endif
BASE_MODULES=pilrc prcbuild libpit lua libpumpkin libos BOOT Launcher
EXTRA_MODULES=liblsdl2 emscripten

endif

MODULES=$(BASE_MODULES) $(EXTRA_MODULES)
CLEAN_MODULES=$(addsuffix _clean,$(MODULES))

all: messages $(ERROR) $(DIRS) $(MODULES)
	@echo "$(COLOR_CYAN)End$(COLOR_END)"

messages:
	@echo "$(COLOR_CYAN)Building PumpkinOS$(COLOR_END)"
	@echo "$(COLOR_CYAN)Platform:$(COLOR_END) $(OSNAME) $(BITS) bits"
	@echo "$(COLOR_CYAN)Modules:$(COLOR_END) $(MODULES)"
	@echo "$(COLOR_CYAN)Compiler flags:$(COLOR_END) $(CFLAGS)"

make_error:
	@echo "$(COLOR_RED)ERROR: $(ERROR_MSG)$(COLOR_END)"
	@exit 1

$(DIRS):
	@echo "$(COLOR_GREEN)Creating directory $@$(COLOR_END)"
	@mkdir -p $@

$(MODULES):
	@echo "$(COLOR_GREEN)Building $@$(COLOR_END)"
	@$(MAKE) -s --no-print-directory -j -C $@

clean: $(CLEAN_MODULES)

$(CLEAN_MODULES):
	@echo "$(COLOR_GREEN)Cleaning $(subst _clean,,$@)$(COLOR_END)"
	@$(MAKE) -s --no-print-directory -C $(subst _clean,,$@) clean

.PHONY: all clean conf $(MODULES) $(CLEAN_MODULES)
