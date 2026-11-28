// Audio subsystem, ported from source/game_sa/Audio:
//
//   AEStreamTransformer  CAEStreamTransformer (0x4F1750 / 0x4F17D0)
//   TrackLoader          CAETrackLoader        (0x4E0D20)
//   VorbisDecoder        CAEVorbisDecoder      (0x5023F0 .. 0x502670)
//   Radio                CAERadioTrackManager  (0x4E8290 .. 0x4EB3C0), subset
//
// Retail radio music lives in the stream packs under AUDIO/STREAMS: each track
// is Ogg Vorbis, XOR-"encrypted" with a fixed 16-byte table indexed by the
// absolute file offset. Track offsets/sizes come from AUDIO/CONFIG/TrakLkup.dat,
// pack names from AUDIO/CONFIG/StrmPaks.dat, and the station -> track mapping
// from Audio/Config/RadioStreamsPC.h.
#pragma once

#include <cstddef>
#include <cstdint>

namespace audio {

// RadioStreamsPC.h: tracks that do not exist in a station's slot.
constexpr int NOTRACK = 1922;

// ---------------------------------------------------------------------------
// CAEStreamTransformer
// ---------------------------------------------------------------------------
struct StreamTransformer {
    uint8_t table[16]{};

    void Initialise();
    // buf[i] ^= table[(position + i) & 0xF]
    void TransformBuffer(void* buffer, size_t size, uint32_t position);
};

// ---------------------------------------------------------------------------
// CAETrackLoader
// ---------------------------------------------------------------------------
struct TrackLookup {
    uint8_t  packId = 0;
    uint32_t offset = 0;
    uint32_t size = 0;
};

class TrackLoader {
public:
    bool Load(const uint8_t* packs, size_t packsBytes,
              const uint8_t* lookups, size_t lookupBytes);

    bool     Loaded() const { return m_Loaded; }
    uint32_t TrackCount() const { return m_TrackCount; }
    uint32_t PackCount() const { return m_PackCount; }

    bool Get(uint32_t trackId, TrackLookup& out) const;
    const char* PackName(uint32_t packId) const;

private:
    bool     m_Loaded = false;
    uint32_t m_TrackCount = 0;
    uint32_t m_PackCount = 0;
    const uint8_t* m_Lookups = nullptr;
    const uint8_t* m_Packs = nullptr;
};

// ---------------------------------------------------------------------------
// RadioStreamsPC.h tables
// ---------------------------------------------------------------------------
int StationMusicTrackCount(int station);           // gRadioNumMusicTracksPerStation
int StationMusicTrack(int station, int index);     // gRadioMusicTracks (NOTRACK = empty)

// ---------------------------------------------------------------------------
// CAEVorbisDecoder (stb_vorbis in place of libvorbisfile)
// ---------------------------------------------------------------------------
class VorbisDecoder {
public:
    ~VorbisDecoder() { Close(); }

    bool Open(const uint8_t* data, size_t size);
    void Close();
    bool IsOpen() const { return m_Stream != nullptr; }

    int  Channels() const { return m_Channels; }
    int  SampleRate() const { return m_SampleRate; }
    long LengthMs() const;

    // Fills `frames` stereo frames (interleaved). Mono streams are duplicated,
    // exactly like CAEVorbisDecoder::FillBuffer. Returns the frames produced.
    size_t Read(int16_t* out, size_t frames);

private:
    void* m_Stream = nullptr; // stb_vorbis*
    int   m_Channels = 0;
    int   m_SampleRate = 0;
};

// ---------------------------------------------------------------------------
// CAERadioTrackManager (subset: station selection + playback + volume/bass)
// ---------------------------------------------------------------------------
class Radio {
public:
    // -1 stops playback (menu left the audio page), 13 = RADIO_OFF, 12 = user
    // tracks, 1..11 = music stations (eRadioID).
    void SetRequestedStation(int station);
    int  RequestedStation() const { return m_Station; }

    // Track id the page must load next, or -1 when nothing is wanted.
    int  WantedTrack();
    // Called once the page has fetched the (still encrypted) track bytes; the
    // transformer runs on them and the decoder opens in place.
    bool LoadTrack(int trackId, uint8_t* data, size_t size, uint32_t filePosition);

    int  SampleRate() const { return m_Owned.SampleRate(); }
    long LengthMs() const { return m_Owned.LengthMs(); }

    void SetVolume(int volume);  // CMenuManager::m_nRadioVolume, 0..64
    void SetBass(bool on);       // CMenuManager::m_bRadioEq

    int  CurrentTrack() const { return m_LoadedTrack; }
    bool IsPlaying() const { return m_Decoder != nullptr; }

    // Stereo interleaved PCM with the radio volume (and bass enhancer) applied.
    size_t Read(int16_t* out, size_t frames);

private:
    int ChooseNextTrack(int station);

    StreamTransformer m_Transformer;
    VorbisDecoder     m_Owned;
    VorbisDecoder*    m_Decoder = nullptr;

    int  m_Station = -1;
    int  m_PendingTrack = -1;
    int  m_LoadedTrack = -1;
    int  m_NextIndex[15] = {};

    int  m_Volume = 40;
    bool m_Bass = false;
    float m_LowL = 0.0f, m_LowR = 0.0f;
};

} // namespace audio
