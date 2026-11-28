#include "AudioEngine.hpp"

#define STB_VORBIS_HEADER_ONLY
#include "third_party/stb_vorbis.c"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace audio {

// ---------------------------------------------------------------------------
// CAEStreamTransformer (0x4F1750 / 0x4F17D0)
// ---------------------------------------------------------------------------
void StreamTransformer::Initialise() {
    static const uint8_t t[16] = { 0xEA, 0x3A, 0xC4, 0xA1, 0x9A, 0xA8, 0x14, 0xF3,
                                   0x48, 0xB0, 0xD7, 0x23, 0x9D, 0xE8, 0xFF, 0xF1 };
    std::memcpy(table, t, sizeof(t));
}

void StreamTransformer::TransformBuffer(void* buffer, size_t size, uint32_t position) {
    auto* buf = static_cast<uint8_t*>(buffer);
    for (size_t i = 0; i < size; i++) {
        buf[i] ^= table[(position + i) & 0xF];
    }
}

// ---------------------------------------------------------------------------
// CAETrackLoader - AUDIO/CONFIG/StrmPaks.dat (StreamPack[16]) and TrakLkup.dat
// (tTrackLookup { uint8 packId; uint32 offset; uint32 size; }).
// ---------------------------------------------------------------------------
namespace {
constexpr size_t kStreamPackSize = 0x10;
constexpr size_t kTrackLookupSize = 0xC;
}

bool TrackLoader::Load(const uint8_t* packs, size_t packsBytes,
                       const uint8_t* lookups, size_t lookupBytes) {
    if (!packs || !lookups || packsBytes < kStreamPackSize || lookupBytes < kTrackLookupSize) {
        return false;
    }
    m_Packs = packs;
    m_Lookups = lookups;
    m_PackCount = uint32_t(packsBytes / kStreamPackSize);
    m_TrackCount = uint32_t(lookupBytes / kTrackLookupSize);
    m_Loaded = true;
    return true;
}

bool TrackLoader::Get(uint32_t trackId, TrackLookup& out) const {
    if (!m_Loaded || trackId >= m_TrackCount) return false;
    const uint8_t* p = m_Lookups + size_t(trackId) * kTrackLookupSize;
    out.packId = p[0];
    std::memcpy(&out.offset, p + 4, 4);
    std::memcpy(&out.size, p + 8, 4);
    return out.packId < m_PackCount;
}

const char* TrackLoader::PackName(uint32_t packId) const {
    if (!m_Loaded || packId >= m_PackCount) return "";
    // StreamPack::m_szName is char[16] and is not necessarily terminated.
    static char name[17];
    std::memcpy(name, m_Packs + size_t(packId) * kStreamPackSize, 16);
    name[16] = '\0';
    return name;
}

// ---------------------------------------------------------------------------
// Audio/Config/RadioStreamsPC.h - gRadioNumMusicTracksPerStation and
// gRadioMusicTracks, copied verbatim.
// ---------------------------------------------------------------------------
namespace {

const int kNumMusicTracksPerStation[] = {
     2,  // Emergency
    12,  // Playback FM
    15,  // K Rose
    17,  // K-DST
    17,  // Bounce FM
    16,  // SF-UR
    16,  // Radio Los Santos
    15,  // Radio X
    13,  // CSR 103.9
    16,  // K-Jah West
    18,  // Master Sounds 98.3
    31,  // WCTR
};

const int kMusicTracks[][31] = {
    { // Emergency
        60, 63,
    },
    { // Playback FM
        231, 238, 245, 252, 259, 266, 273, 280, 287, 294, 301, 308,
    },
    { // K Rose
        365, 372, 379, 386, 393, 400, 407, 414, 421, 428, 435, 442, 449, 456, 463,
    },
    { // K-DST
        513, 520, 527, 534, 541, 547, 554, 561, 564, 570, 577, 584, 591, 598, 605, 612, 619,
    },
    { // Bounce FM
        827, 834, 841, 848, 855, 862, 869, 876, 883, 890, 897, 904, 911, 918, 925, 932, 939,
    },
    { // SF-UR
        981, 986, 991, 996, 1001, 1006, 1011, 1016, 1021, 1026, 1031, 1036, 1041, 1046, 1051, 1056,
    },
    { // Radio Los Santos
        1111, 1118, 1125, 1132, 1139, 1146, 1152, 1158, 1164, 1169, 1176, 1183, 1190, 1195, 1202, 1208,
    },
    { // Radio X
        1259, 1266, 1273, 1280, 1287, 1294, 1301, 1308, 1315, 1322, 1329, 1336, 1343, 1350, 1357,
    },
    { // CSR 103.9
        1399, 1406, 1413, 1420, 1427, 1434, 1441, 1448, 1455, 1462, 1469, 1476, 1483,
    },
    { // K-Jah West
        1542, 1549, 1556, 1563, 1570, 1577, 1584, 1591, 1598, 1605, 1612, 1619, 1625, 1632, 1639, 1645,
    },
    { // Master Sounds 98.3
        1706, 1713, 1720, 1727, 1734, 1741, 1748, 1754, 1761, 1768, 1775, 1782, 1787, 1790, 1796, 1803,
        1809, 1814,
    },
    { // WCTR
        1829, 1832, 1835, 1838, 1841, 1844, 1847, 1850, 1853, 1856, 1859, 1862, 1865, 1868, 1871, 1874,
        1877, 1880, 1883, 1886, 1889, 1892, 1895, 1898, 1901, 1904, 1907, 1910, 1913, 1916, 1919,
    },
};

constexpr int kStationCount = int(sizeof(kNumMusicTracksPerStation) / sizeof(int));

} // namespace

int StationMusicTrackCount(int station) {
    if (station < 0 || station >= kStationCount) return 0;
    return kNumMusicTracksPerStation[station];
}

int StationMusicTrack(int station, int index) {
    if (station < 0 || station >= kStationCount) return NOTRACK;
    if (index < 0 || index >= kNumMusicTracksPerStation[station]) return NOTRACK;
    return kMusicTracks[station][index];
}

// ---------------------------------------------------------------------------
// CAEVorbisDecoder
// ---------------------------------------------------------------------------
bool VorbisDecoder::Open(const uint8_t* data, size_t size) {
    Close();
    if (!data || size < 4) return false;

    int error = 0;
    stb_vorbis* v = stb_vorbis_open_memory(const_cast<unsigned char*>(data),
                                           int(size), &error, nullptr);
    if (!v) return false;

    stb_vorbis_info info = stb_vorbis_get_info(v);
    if (info.channels < 1 || info.channels > 2) { // "Not support channels > 2"
        stb_vorbis_close(v);
        return false;
    }

    m_Stream = v;
    m_Channels = int(info.channels);
    m_SampleRate = int(info.sample_rate);
    return true;
}

void VorbisDecoder::Close() {
    if (m_Stream) {
        stb_vorbis_close(static_cast<stb_vorbis*>(m_Stream));
        m_Stream = nullptr;
    }
    m_Channels = 0;
    m_SampleRate = 0;
}

long VorbisDecoder::LengthMs() const {
    if (!m_Stream) return -1;
    const stb_vorbis* v = static_cast<const stb_vorbis*>(m_Stream);
    const unsigned samples = stb_vorbis_stream_length_in_samples(const_cast<stb_vorbis*>(v));
    if (!samples || !m_SampleRate) return -1;
    return long(double(samples) * 1000.0 / double(m_SampleRate));
}

size_t VorbisDecoder::Read(int16_t* out, size_t frames) {
    if (!m_Stream || !frames) return 0;
    auto* v = static_cast<stb_vorbis*>(m_Stream);

    // Decode with the stream's own channel count, then duplicate mono the way
    // CAEVorbisDecoder::FillBuffer does.
    const size_t need = frames * size_t(m_Channels);
    const int got = stb_vorbis_get_samples_short_interleaved(v, m_Channels, out, int(need));
    if (got <= 0) return 0;

    if (m_Channels == 1) {
        for (int i = got - 1; i >= 0; i--) {
            out[i * 2] = out[i * 2 + 1] = out[i];
        }
    }
    return size_t(got);
}

// ---------------------------------------------------------------------------
// CAERadioTrackManager subset
// ---------------------------------------------------------------------------
void Radio::SetRequestedStation(int station) {
    if (station == m_Station) return;
    m_Station = station;

    // RADIO_OFF / user tracks / no station: stop.
    if (station <= 0 || station >= 12) {
        m_PendingTrack = -1;
        m_LoadedTrack = -1;
        m_Owned.Close();
        m_Decoder = nullptr;
        return;
    }

    // A station change retunes: pick its next music track (the original picks a
    // random track with history; we walk the table so repeats never happen).
    m_PendingTrack = ChooseNextTrack(station);
}

int Radio::ChooseNextTrack(int station) {
    const int count = StationMusicTrackCount(station);
    for (int tries = 0; tries < count; tries++) {
        const int index = m_NextIndex[station] % count;
        m_NextIndex[station] = index + 1;
        const int id = StationMusicTrack(station, index);
        if (id != NOTRACK && id != m_LoadedTrack) return id;
    }
    return -1;
}

int Radio::WantedTrack() {
    if (m_PendingTrack < 0 || m_PendingTrack == m_LoadedTrack) return -1;
    return m_PendingTrack;
}

bool Radio::LoadTrack(int trackId, uint8_t* data, size_t size, uint32_t filePosition) {
    if (trackId != m_PendingTrack) return false; // stale request (station changed again)

    // CAEDataStream::FillBuffer: decrypt with the position-based XOR table.
    m_Transformer.TransformBuffer(data, size, filePosition);

    if (size < 4 || std::memcmp(data, "OggS", 4) != 0) return false;

    m_Owned.Close();
    if (!m_Owned.Open(data, size)) return false;

    m_Decoder = &m_Owned;
    m_LoadedTrack = trackId;
    m_PendingTrack = -1;
    m_LowL = m_LowR = 0.0f;
    return true;
}

void Radio::SetVolume(int volume) {
    m_Volume = std::clamp(volume, 0, 64);
}

void Radio::SetBass(bool on) {
    m_Bass = on;
}

size_t Radio::Read(int16_t* out, size_t frames) {
    if (!m_Decoder || !m_Decoder->IsOpen()) return 0;

    size_t got = m_Decoder->Read(out, frames);
    if (got == 0) {
        // Track ended: the original moves on to the next queued track.
        m_PendingTrack = ChooseNextTrack(m_Station);
        m_LoadedTrack = -1;
        m_Decoder = nullptr;
        return 0;
    }

    const float gain = float(m_Volume) / 64.0f;
    // CAERadioTrackManager::SetBassSetting drives a hardware EQ; with no DSP of
    // its own the port uses a one-pole low shelf (about 200 Hz at 32 kHz).
    constexpr float kBassCoeff = 0.08f;
    for (size_t i = 0; i < got; i++) {
        float l = float(out[i * 2]) * gain;
        float r = float(out[i * 2 + 1]) * gain;
        if (m_Bass) {
            m_LowL += (l - m_LowL) * kBassCoeff;
            m_LowR += (r - m_LowR) * kBassCoeff;
            l += m_LowL;
            r += m_LowR;
        }
        out[i * 2] = int16_t(std::clamp(l, -32768.0f, 32767.0f));
        out[i * 2 + 1] = int16_t(std::clamp(r, -32768.0f, 32767.0f));
    }
    return got;
}

} // namespace audio
