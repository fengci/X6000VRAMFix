SDK ?= /Library/Developer/CommandLineTools/SDKs/MacOSX15.5.sdk
LILU_REF := 05001c3997eb2d7f342ebf006068702732710e37
LILU_SHA256 := 1d817fedcab892bac4c118008838376259083b69ea21499e30851b1b036b480f
LILU := build/Lilu-$(LILU_REF)/Lilu
ARCHIVE := build/Lilu-$(LILU_REF).tar.gz
VERSION := $(shell /usr/libexec/PlistBuddy -c 'Print :CFBundleVersion' src/Info.plist)
PACKAGE := X6000VRAMFix-$(VERSION)-Sequoia.zip
CONTENTS := X6000VRAMFix.kext/Contents
BINARY := $(CONTENTS)/MacOS/X6000VRAMFix
KERNEL := $(SDK)/System/Library/Frameworks/Kernel.framework
ARCH := -arch x86_64 -mmacosx-version-min=15.5 -isysroot "$(SDK)" -mkernel
COMMON := $(ARCH) -Os -DNDEBUG -fno-builtin -fno-common -fvisibility=hidden \
          -DKERNEL -DKERNEL_PRIVATE -DDRIVER_PRIVATE -DAPPLE -DNeXT -D__ACIDANTHERA_MAC_SDK \
          -DLILU_CUSTOM_IOKIT_INIT -DPRODUCT_NAME=X6000VRAMFix -DMODULE_VERSION=$(VERSION) \
          -I"$(KERNEL)/Headers" -I"$(KERNEL)/PrivateHeaders" -isystem "$(LILU)"
CXXFLAGS := $(COMMON) -fapple-kext -std=c++14 -fno-rtti -fno-exceptions -fno-use-cxa-atexit

.PHONY: all test package
all: $(LILU)/.ready
	/usr/bin/plutil -lint src/Info.plist
	mkdir -p build/$(CONTENTS)/MacOS
	clang++ $(CXXFLAGS) -c src/X6000VRAMFix.cpp -o build/X6000VRAMFix.o
	clang++ $(CXXFLAGS) -c $(LILU)/Library/plugin_start.cpp -o build/plugin_start.o
	clang $(COMMON) -c src/kmod_info.c -o build/kmod_info.o
	clang++ $(ARCH) -Xlinker -kext -nostdlib build/X6000VRAMFix.o build/plugin_start.o build/kmod_info.o -lkmodc++ -lkmod -o build/$(BINARY)
	/usr/bin/strip -x build/$(BINARY)
	cp src/Info.plist build/$(CONTENTS)/Info.plist

$(LILU)/.ready:
	mkdir -p build
	/usr/bin/curl -fsSL --retry 3 "https://codeload.github.com/acidanthera/Lilu/tar.gz/$(LILU_REF)" -o $(ARCHIVE)
	printf '%s  %s\n' '$(LILU_SHA256)' '$(ARCHIVE)' | /usr/bin/shasum -a 256 -c -
	/usr/bin/tar -xzf $(ARCHIVE) -C build
	touch $@

test:
	mkdir -p build
	clang++ -std=c++14 -Wall -Wextra -Werror -isysroot "$(SDK)" src/test_scanner.cpp -o build/test_scanner
	./build/test_scanner

package: all test
	mkdir -p dist
	rm -f dist/$(PACKAGE)
	cd build && /usr/bin/zip -X ../dist/$(PACKAGE) $(CONTENTS)/Info.plist $(BINARY)
	/usr/bin/zip -X dist/$(PACKAGE) README.md README.zh-CN.md THIRD_PARTY_NOTICES.txt
	cd dist && /usr/bin/shasum -a 256 $(PACKAGE) > $(PACKAGE).sha256
