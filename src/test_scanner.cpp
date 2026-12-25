#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>
#include "PatchScanner.hpp"

static constexpr uint8_t kContext[] {
    0x8b, 0x4b, 0x08,
    0x81, 0xc9, 0x00, 0x42, 0x80, 0x30,
    0x89, 0x4b, 0x08,
    0xc7, 0x43, 0x64, 0x4b, 0, 0, 0
};

static std::vector<uint8_t> buildSyntheticImage(size_t textOffset, size_t textSize) {
    std::vector<uint8_t> img(textOffset + textSize, 0x90);
    memset(img.data(), 0, textOffset);
    auto *hdr = reinterpret_cast<mach_header_64 *>(img.data());
    hdr->magic = MH_MAGIC_64;
    hdr->cputype = CPU_TYPE_X86_64;
    hdr->ncmds = 1;
    hdr->sizeofcmds = sizeof(segment_command_64) + sizeof(section_64);

    auto *seg = reinterpret_cast<segment_command_64 *>(img.data() + sizeof(mach_header_64));
    seg->cmd = LC_SEGMENT_64;
    seg->cmdsize = sizeof(segment_command_64) + sizeof(section_64);
    memcpy(seg->segname, "__TEXT", 6);
    seg->vmaddr = 0xffffff7f80000000ULL;
    seg->vmsize = img.size();
    seg->nsects = 1;

    auto *sect = reinterpret_cast<section_64 *>(
        img.data() + sizeof(mach_header_64) + sizeof(segment_command_64));
    memcpy(sect->sectname, "__text", 6);
    memcpy(sect->segname, "__TEXT", 6);
    sect->addr = seg->vmaddr + textOffset;
    sect->size = textSize;
    return img;
}

int main() {
    size_t off = 0, textOff = 0, textSize = 0;

    // 1. Valid synthetic Mach-O: 0 matches, 1 unique match, 2 ambiguous matches.
    auto img = buildSyntheticImage(0x200, 0x400);
    assert(PatchScanner::findTextSection(img.data(), img.size(), textOff, textSize));
    assert(textOff == 0x200 && textSize == 0x400);
    assert(PatchScanner::findUniquePattern(img.data() + textOff, textSize, kContext, sizeof(kContext), off) == 0);

    memcpy(img.data() + textOff + 0x120, kContext, sizeof(kContext));
    assert(PatchScanner::findUniquePattern(img.data() + textOff, textSize, kContext, sizeof(kContext), off) == 1);
    assert(off == 0x120);

    memcpy(img.data() + textOff + 0x280, kContext, sizeof(kContext));
    assert(PatchScanner::findUniquePattern(img.data() + textOff, textSize, kContext, sizeof(kContext), off) == 2);

    // 2. Truncated or malformed Mach-O headers must fail safely.
    assert(!PatchScanner::findTextSection(img.data(), 16, textOff, textSize));
    assert(!PatchScanner::findTextSection(img.data(), textOff + textSize - 1, textOff, textSize));
    img[0] = 0;
    assert(!PatchScanner::findTextSection(img.data(), img.size(), textOff, textSize));

    puts("PASS: PatchScanner Mach-O parsing, bounds, and uniqueness tests");
    return 0;
}
