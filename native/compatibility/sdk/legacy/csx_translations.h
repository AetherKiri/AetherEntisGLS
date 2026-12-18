#pragma once
#include <algorithm>
#include <cstdint>
#include <cstddef>
#include <vector>

namespace entis::cotopha {
// A kengtext record is an optional table of image-literal offsets and
// record-relative offsets into a pool of length-prefixed UTF-16LE strings.
// Keep the original image and instruction addresses intact for saves.
class Translations {
    struct Entry { uint32_t source, target; };
    std::vector<uint8_t> bytes_;
    std::vector<Entry> entries_;
    static uint32_t Word(const uint8_t* p) {
        return uint32_t(p[0]) | uint32_t(p[1])<<8 | uint32_t(p[2])<<16 | uint32_t(p[3])<<24;
    }
public:
    static constexpr size_t MaxBytes = 64 * 1024 * 1024;
    void Reset() { entries_.clear(); bytes_.clear(); }
    template<class File>
    bool Read(File& file) {
        Reset();
        const auto length = file.GetLength();
        if (length < 16 || length > MaxBytes) return false;
        bytes_.resize(length);
        if (file.Read(bytes_.data(), length) != length) { Reset(); return false; }
        const auto count = Word(bytes_.data()), pool = Word(bytes_.data()+4);
        if (count > 1000000 || pool != 16 + 8 * count || pool > length) return false;
        // The first pair is a null sentinel, followed by count live pairs.
        if (Word(bytes_.data()+8) || Word(bytes_.data()+12)) return false;
        entries_.reserve(count);
        for (uint32_t i=0; i<count; ++i) {
            const auto* pair = bytes_.data()+16+i*8;
            const auto source = Word(pair), target = Word(pair+4);
            if (target < pool || target > length-4 || (target & 1) ||
                Word(bytes_.data()+target) > (length-target-4)/2) continue;
            entries_.push_back({source,target});
        }
        // Later corrections in the table supersede earlier translations.
        std::stable_sort(entries_.begin(), entries_.end(),
            [](Entry a, Entry b){return a.source < b.source;});
        return true;
    }
    const uint8_t* Find(uint32_t ip, uint32_t& units) const {
        auto it = std::upper_bound(entries_.begin(), entries_.end(), ip,
            [](uint32_t at, Entry e){return at < e.source;});
        if (it == entries_.begin()) return nullptr;
        --it;
        if (it->source != ip) return nullptr;
        const auto* literal = bytes_.data()+it->target;
        units = Word(literal);
        const auto* text = literal + 4;
        if (units && text[0]==0xff && text[1]==0xfe) { text+=2; --units; }
        return text;
    }
};
} // namespace entis::cotopha
