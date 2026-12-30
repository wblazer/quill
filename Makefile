PREFIX ?= /usr/local
CPPFLAGS += -Inative -Ibuild $(shell pkg-config --cflags Qt6Widgets Qt6Concurrent)
CXXFLAGS += -std=c++20 -Wall -Wextra -O2 -MMD
LDLIBS += $(shell pkg-config --libs Qt6Widgets Qt6Concurrent) -pthread -ldl
HOST = $(patsubst native/%.cpp,build/%.o,$(wildcard native/*.cpp))
TESTS = $(patsubst tests/%.cpp,build/test-%,$(wildcard tests/*.cpp))

all: build/quill

build:
	mkdir -p $@

build/core.h build/libcore.a &: core/package.blood $(wildcard core/src/*.blood) | build
	cd core && blood build quill --release --emit staticlib --emit-header ../build/core.h -o ../build/libcore.a

build/modal.o: build/core.h
build/test-modal: build/libcore.a
build/test-selection: tests/selection.cpp build/markdown.o
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $^ $(LDLIBS) -o $@
build/test-window: $(filter-out build/main.o,$(HOST)) build/libcore.a build/liboutline.a
build/helix-driver: tests/helix/driver.cpp $(filter-out build/main.o,$(HOST)) build/libcore.a build/liboutline.a
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $^ $(LDLIBS) -o $@
build/%.o: native/%.cpp | build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -c $< -o $@

build/librune_markdown.rlib: $(RUNE_MD) | build
	rustc --edition 2024 --crate-name rune_markdown --crate-type rlib -O $< -o $@

build/liboutline.a: native/outline.rs build/librune_markdown.rlib
	rustc --edition 2024 --crate-type staticlib --extern rune_markdown=build/librune_markdown.rlib -O $< -o $@

build/quill: $(HOST) build/libcore.a build/liboutline.a
	$(CXX) $^ $(LDLIBS) -o $@

build/test-%: tests/%.cpp build/%.o | build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $^ $(LDLIBS) -o $@

check: all $(TESTS)
	cd core && blood test --release
	for test in $(TESTS); do QT_QPA_PLATFORM=offscreen $$test || exit 1; done
	build/quill --help

install: all
	install -Dm755 build/quill $(PREFIX)/bin/quill
	install -Dm644 data/io.github.quill.Editor.desktop $(PREFIX)/share/applications/io.github.quill.Editor.desktop
	install -Dm644 data/quill.svg $(PREFIX)/share/icons/hicolor/scalable/apps/quill.svg

-include $(HOST:.o=.d)
.PHONY: all check install
