// 2026-12-25, safe Mach-O __TEXT,__text parser and unique pattern matcher
// for Sequoia (Darwin 24.x) adaptive X6000VRAMFix.
#pragma once

#include <mach-o/loader.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

namespace PatchScanner {

static inline bool findTextSection(const uint8_t *base, size_t imageSize,
                                   size_t &outOffset, size_t &outSize) {
    if (!base || imageSize < sizeof(mach_header_64))
        return false;
    const auto *header = reinterpret_cast<const mach_header_64 *>(base);
    if (header->magic != MH_MAGIC_64)
        return false;
    if (header->sizeofcmds > imageSize - sizeof(mach_header_64))
        return false;

    const size_t cmdEnd = sizeof(mach_header_64) + header->sizeofcmds;
    size_t offset = sizeof(mach_header_64);
    for (uint32_t i = 0; i < header->ncmds; ++i) {
        if (offset + sizeof(load_command) > cmdEnd)
            return false;
        const auto *lc = reinterpret_cast<const load_command *>(base + offset);
        if (lc->cmdsize < sizeof(load_command) || lc->cmdsize > cmdEnd - offset)
            return false;
        if (lc->cmd == LC_SEGMENT_64 && lc->cmdsize >= sizeof(segment_command_64)) {
            const auto *seg = reinterpret_cast<const segment_command_64 *>(base + offset);
            if (strncmp(seg->segname, "__TEXT", sizeof(seg->segname)) == 0) {
                const size_t sectSpace = lc->cmdsize - sizeof(segment_command_64);
                const size_t maxSects = sectSpace / sizeof(section_64);
                if (seg->nsects > maxSects)
                    return false;
                const auto *sects = reinterpret_cast<const section_64 *>(
                    base + offset + sizeof(segment_command_64));
                for (uint32_t s = 0; s < seg->nsects; ++s) {
                    if (strncmp(sects[s].sectname, "__text", sizeof(sects[s].sectname)) == 0) {
                        if (sects[s].addr < seg->vmaddr)
                            return false;
                        const uint64_t rel = sects[s].addr - seg->vmaddr;
                        if (rel >= imageSize || sects[s].size > imageSize - rel)
                            return false;
                        outOffset = static_cast<size_t>(rel);
                        outSize = static_cast<size_t>(sects[s].size);
                        return true;
                    }
                }
            }
        }
        offset += lc->cmdsize;
    }
    return false;
}

// Returns 0 (not found), 1 (unique match, written to outOffset), or 2 (ambiguous).
static inline unsigned findUniquePattern(const uint8_t *buf, size_t len,
                                         const uint8_t *pattern, size_t patLen,
                                         size_t &outOffset) {
    if (!buf || !pattern || patLen == 0 || len < patLen)
        return 0;
    unsigned matches = 0;
    const size_t limit = len - patLen;
    for (size_t i = 0; i <= limit; ++i) {
        if (buf[i] == pattern[0] && memcmp(buf + i, pattern, patLen) == 0) {
            if (++matches == 1)
                outOffset = i;
            else
                return 2;
        }
    }
    return matches;
}

} // namespace PatchScanner
