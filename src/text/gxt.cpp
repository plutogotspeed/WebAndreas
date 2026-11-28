#include "gxt.hpp"

#include <cstdio>
#include <cstring>

namespace text {

namespace {

uint32_t ReadU32(const uint8_t* p) {
    return uint32_t(p[0]) | uint32_t(p[1]) << 8 | uint32_t(p[2]) << 16 | uint32_t(p[3]) << 24;
}
uint16_t ReadU16(const uint8_t* p) {
    return uint16_t(uint16_t(p[0]) | uint16_t(p[1]) << 8);
}

} // namespace

// CKeyGen::GetUppercaseKey - JAMCRC (CRC32 without the final inversion) of the
// upper-cased string. This is what GXT keys are stored hashed as.
uint32_t UppercaseKey(const char* str) {
    uint32_t crc = 0xFFFFFFFFu;
    for (const unsigned char* p = reinterpret_cast<const unsigned char*>(str); *p; p++) {
        unsigned char c = *p;
        if (c >= 'a' && c <= 'z') {
            c = uint8_t(c - 32);
        }
        crc ^= c;
        for (int bit = 0; bit < 8; bit++) {
            crc = (crc & 1u) ? ((crc >> 1) ^ 0xEDB88320u) : (crc >> 1);
        }
    }
    return crc; // JAMCRC: no ~
}

// CText::Load (0x6A01A0)
bool GxtDictionary::Load(const uint8_t* data, size_t size) {
    m_Keys.clear();
    m_Text.clear();
    m_bLoaded = false;

    if (!data || size < 8) return false;

    const uint16_t encoding = ReadU16(data + 2); // bits per char
    if (encoding != 8 && encoding != 16) {
        printf("[gxt] unsupported encoding %u\n", encoding);
        return false;
    }
    m_bWide = encoding == 16;

    size_t p = 4;
    const uint8_t* keyData = nullptr;
    size_t keySize = 0;

    while (p + 8 <= size) {
        char magic[5] = {};
        memcpy(magic, data + p, 4);
        const uint32_t csize = ReadU32(data + p + 4);
        const size_t body = p + 8;
        if (csize == 0 || body + csize > size) break;

        if (!strncmp(magic, "TKEY", 4)) {
            keyData = data + body;
            keySize = csize;
        } else if (!strncmp(magic, "TDAT", 4)) {
            m_Text.assign(data + body, data + body + csize);
        }
        // TABL (mission text offsets) and per-mission tables are not needed yet.
        p = body + csize;
    }

    if (!keyData || m_Text.empty()) {
        printf("[gxt] missing TKEY/TDAT\n");
        return false;
    }

    const size_t count = keySize / 8;
    m_Keys.resize(count);
    for (size_t i = 0; i < count; i++) {
        const uint8_t* e = keyData + i * 8;
        m_Keys[i].offset = ReadU32(e);
        m_Keys[i].hash   = ReadU32(e + 4);
    }

    m_bLoaded = true;
    return true;
}

// CKeyArray::BinarySearch (0x69F570)
const GxtDictionary::KeyEntry* GxtDictionary::BinarySearch(uint32_t hash) const {
    if (m_Keys.empty()) return nullptr;

    int32_t lo = 0;
    int32_t hi = int32_t(m_Keys.size()) - 1;
    while (lo <= hi) {
        const int32_t mid = (lo + hi) >> 1;
        if (m_Keys[size_t(mid)].hash == hash) return &m_Keys[size_t(mid)];
        if (hash > m_Keys[size_t(mid)].hash) lo = mid + 1; else hi = mid - 1;
    }
    return nullptr;
}

// CText::Get (0x6A0050)
std::u16string GxtDictionary::Get(const char* key) const {
    std::u16string out;
    if (!m_bLoaded || !key) return out;

    const KeyEntry* entry = BinarySearch(UppercaseKey(key));
    if (!entry || entry->offset >= m_Text.size()) return out;

    size_t i = entry->offset;
    if (m_bWide) {
        for (; i + 1 < m_Text.size(); i += 2) {
            const uint16_t c = uint16_t(m_Text[i] | m_Text[i + 1] << 8);
            if (!c) break;
            out.push_back(char16_t(c));
        }
    } else {
        for (; i < m_Text.size(); i++) {
            if (!m_Text[i]) break;
            out.push_back(char16_t(m_Text[i]));
        }
    }
    return out;
}

} // namespace text
