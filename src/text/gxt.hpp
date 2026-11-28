// Port of CText / CKeyArray / CData (source/game_sa/Text/Text.cpp).
//
// GTA San Andreas' GXT files are what every on-screen string comes from - the
// menu is not hardcoded English. Format (verified against text/american.gxt):
//
//   uint16 version; uint16 encoding;      // bits per character: 8 or 16
//   chunk { char magic[4]; uint32 size; uint8 data[size]; }   // TABL, TKEY, TDAT
//
//   TKEY is an array of CKeyEntry { uint32 offset; uint32 hash; } sorted by
//   hash, and the hash is CKeyGen::GetUppercaseKey = the JAMCRC variant of
//   CRC32 over the upper-cased key (polynomial 0xEDB88320, no final inversion).
//   A key's offset is relative to the start of TDAT.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace text {

// CKeyGen::GetUppercaseKey (0x53CF30) - JAMCRC of the upper-cased string.
uint32_t UppercaseKey(const char* str);

class GxtDictionary {
public:
    bool Load(const uint8_t* data, size_t size);

    // CText::Get - returns the string for `key`, or an empty string if absent.
    std::u16string Get(const char* key) const;

    int  KeyCount() const { return int(m_Keys.size()); }
    bool Loaded()  const { return m_bLoaded; }
    bool Wide()    const { return m_bWide; } // GXT stored 16-bit characters

private:
    struct KeyEntry {
        uint32_t offset;
        uint32_t hash;
    };

    const KeyEntry* BinarySearch(uint32_t hash) const;

    std::vector<KeyEntry>   m_Keys;   // sorted by hash, like the file
    std::vector<uint8_t>    m_Text;   // TDAT
    bool                    m_bWide = false;
    bool                    m_bLoaded = false;
};

} // namespace text
