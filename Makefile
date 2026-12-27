#!/usr/bin/env make -f

# =============================================================================
# Configuration
# =============================================================================

SOURCE_DIR := $(abspath .)
BUILD_DIR ?= $(SOURCE_DIR)/build
BIN_DIR   := $(SOURCE_DIR)/bin
SRC_DIR   := $(SOURCE_DIR)/src
LIB_DIR   := $(SOURCE_DIR)/lib
DOCS_DIR  := $(SOURCE_DIR)/docs

CMAKE_UTILS_SOURCE_DIR := $(SOURCE_DIR)
CMAKE_UTILS_DEFAULT_BUILD_TYPE := RelWithDebInfo
CMAKE_UTILS_CONFIGURE_PREREQS := templates-native
CMAKE_UTILS_ENABLE_TEST_TARGET := 0
CMAKE_UTILS_ENABLE_CLEAN_TARGET := 0

include deps/cmake-utils/make/cmake.mk

# Compiler configuration helpers used by analysis targets
CC := clang
override CFLAGS += -I$(LIB_DIR) -I$(SRC_DIR)

Black   = "\e[1;30m"
Red     = "\e[1;31m"
Green   = "\e[1;32m"
Yellow  = "\e[1;33m"
Blue    = "\e[1;34m"
Purple  = "\e[1;35m"
Cyan    = "\e[1;36m"
White   = "\e[1;37m"
Reset   = "\e[0m"

# =============================================================================
# Project-specific driver targets
# =============================================================================

.PHONY: setup clean ninja templates templates-native templates-deployment templates-docker

setup:
	@bash scripts/install-git-hooks.sh --copy

RAPLACE_MODULE := deps/raplace/cmake/Raplace.cmake

$(RAPLACE_MODULE):
	@git submodule update --init -- deps/raplace

templates: $(RAPLACE_MODULE)
	@env MAKEFLAGS= "$(CMAKE)" -DBUILD_DIR="$(BUILD_DIR)" -DCONFIG_TYPES=project -DVERIFY_CONTENT=ON -DPACKAGE_DIR=deps/raplace -P "$(RAPLACE_MODULE)"

templates-docker: $(RAPLACE_MODULE)
	@env MAKEFLAGS= "$(CMAKE)" -DBUILD_DIR="$(BUILD_DIR)" -DCONFIG_TYPES=project -DVERIFY_CONTENT=ON -DPACKAGE_DIR=deps/raplace -DSCOPE=docker -P "$(RAPLACE_MODULE)"

templates-deployment: $(RAPLACE_MODULE)
	@env MAKEFLAGS= "$(CMAKE)" -DBUILD_DIR="$(BUILD_DIR)" -DCONFIG_TYPES=project -DVERIFY_CONTENT=ON -DPACKAGE_DIR=deps/raplace -DSCOPE=deployment -P "$(RAPLACE_MODULE)"

templates-native: $(RAPLACE_MODULE)
	@env MAKEFLAGS= "$(CMAKE)" -DBUILD_DIR="$(BUILD_DIR)" -DCONFIG_TYPES=project -DVERIFY_CONTENT=ON -DPACKAGE_DIR=deps/raplace -DSCOPE=native -P "$(RAPLACE_MODULE)"

ninja: build
	@cd "$(BUILD_DIR)" && ninja $(NINJA_ARGS)

clean:
	@rm -f {/tmp,.}/{mirror,client,server,acds,discovery,ascii-chat}.{log,json} *.log *.out
	@if [ -d "$(BUILD_DIR)" ]; then \
		"$(CMAKE)" --build "$(BUILD_DIR)" --target clean; \
	else \
		echo "Nothing to clean (build directory '$(BUILD_DIR)' not found)"; \
	fi
	rm -rf web/*/dist
	rm -rf web/node_modules/.vite-temp
	rm -rf web/*/node_modules/.vite-temp

# =============================================================================
# File Discovery (for tooling targets)
# =============================================================================

C_FILES := $(wildcard $(SRC_DIR)/*.c) $(wildcard $(LIB_DIR)/*.c)
M_FILES := $(wildcard $(SRC_DIR)/*.m) $(wildcard $(LIB_DIR)/*.m)
C_HEADERS := $(wildcard $(SRC_DIR)/*.h) $(wildcard $(LIB_DIR)/*.h)

# =============================================================================
# Helper targets
# =============================================================================

.PHONY: format-docs format-config format-web format-other format-all help format format-check clang-tidy analyze cloc cloc-all-code

help:
	@echo "Available targets:"
	@echo "  all / build     - Configure (if needed) and build using CMake"
	@echo "  configure       - Run the CMake configure step"
	@echo "  reconfigure     - Remove the cache and re-run configure"
	@echo "  clean           - Invoke the generator's clean target"
	@echo "  distclean       - Remove the entire build directory"
	@echo "  install         - Build and install using CMake"
	@echo "  uninstall       - Remove installed files using CMake's install manifest"
	@echo "  ninja           - Run ninja in the build directory"
	@echo "  format          - Format the repository with dprint"
	@echo "  format-all      - Alias for format"
	@echo "  format-docs     - Format documentation in docs/"
	@echo "  format-config   - Format TOML and Markdown outside docs/"
	@echo "  format-web      - Format all web projects with dprint"
	@echo "  format-check    - Check code formatting without modifying files"
	@echo "  clang-tidy      - Run clang-tidy on sources"
	@echo "  analyze         - Run static analysis (clang --analyze, cppcheck)"
	@echo "  cloc            - Count lines of code for sections of the codebase like lib/ and src/ and web/"
	@echo "  cloc-all-code   - Count lines of code for the whole codebase"
	@echo "  help            - Show this help message"
	@echo "Options: DEBUG=$(DEBUG) RELEASE=$(RELEASE) BUILD_TYPE=$(BUILD_TYPE) BUILD_DIR=$(BUILD_DIR) PREFIX=$(PREFIX) DESTDIR=$(DESTDIR)"

format:
	dprint fmt

format-check:
	dprint check

clang-tidy: build compile_commands.json
	@echo "Verifying clang-tidy configuration..."
	@clang-tidy --verify-config --config-file=.clang-tidy
	@echo "Running clang-tidy with compile_commands.json..."
	@clang-tidy -p . -header-filter='.*' $(C_FILES) $(M_FILES) -- $(CFLAGS)

analyze:
	@echo "Running clang static analysis (C sources)..."
	@clang --analyze $(CFLAGS) $(C_FILES)
	@echo "Running clang static analysis (Objective-C sources)..."
	@clang --analyze $(OBJCFLAGS) $(M_FILES)
	@echo "Running cppcheck..."
	@cppcheck --enable=all --inline-suppr \
		-I$(LIB_DIR) -I$(SRC_DIR) $(shell pkg-config --cflags-only-I $(PKG_CONFIG_LIBS)) \
		--suppress=missingIncludeSystem \
		$(C_FILES) $(C_HEADERS)

CLOC_EXCLUDE := --exclude-dir=$(shell tr '\n' ',' < .clocignore)
CLOC_ARGS := --progress=1 --vcs=git $(CLOC_EXCLUDE)

cloc:
	@printf $(Purple)"documentation:\n"$(Reset)
	@cloc $(CLOC_ARGS) --force-lang='Markdown,dox' --force-lang='XML,in' "$(DOCS_DIR)"
	@printf $(Purple)"\n\nbuild configuration:\n"$(Reset)
	@cloc $(CLOC_ARGS) cmake/
	@printf $(Purple)"\n\ntests:\n"$(Reset)
	@cloc $(CLOC_ARGS) --include-lang='C,C/C++ Header,Bash,Bourne Shell,PowerShell,Dockerfile,YAML' tests/unit tests/benchmarks tests/integration
	@printf $(Purple)"\n\nlibasciichat:\n"$(Reset)
	@cloc $(CLOC_ARGS) --include-lang='C,C/C++ Header,Objective-C' "$(LIB_DIR)"
	@printf $(Purple)"\n\nascii-chat executable:\n"$(Reset)
	@cloc $(CLOC_ARGS) --include-lang='C,C/C++ Header,Objective-C' "$(SRC_DIR)"
	@printf $(Purple)"\n\nwebsites:\n"$(Reset)
	@cloc $(CLOC_ARGS) ./web/*/src

cloc-all-code:
	@printf $(Purple)"All of ascii-chat repo's code (only code and real code, no TODOs or cmake config):\n"$(Reset)
	@cloc $(CLOC_ARGS) \
		tests/unit tests/benchmarks tests/integration \
		"$(LIB_DIR)" \
 		"$(SRC_DIR)" \
 		./web/*/src

# =============================================================================
# Extra Makefile stuff
# =============================================================================

.PHONY: compile_commands.json fresh-clone

compile_commands.json: build
	@if [ -f "$(BUILD_DIR)/compile_commands.json" ]; then \
		ln -sf "$(BUILD_DIR)/compile_commands.json" "$@"; \
	else \
		echo "CMake did not generate compile_commands.json (is CMAKE_EXPORT_COMPILE_COMMANDS enabled?)"; \
	fi

fresh-clone: build
	touch .env
	cp web/.env.example web/.env
	cd web && pnpm install && cd ..

format-docs:
	dprint fmt docs/

format-config:
	dprint fmt '**/*.toml' '**/*.md' '**/*.mdx' --excludes 'docs/**/*.md' 'docs/**/*.mdx'

format-web:
	dprint fmt web/

format-other:
	dprint fmt --excludes 'docs/**' 'web/**' '**/*.toml' '**/*.md' '**/*.mdx'

format-all: format
