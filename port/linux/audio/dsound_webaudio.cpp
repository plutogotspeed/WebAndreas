// The DirectSound 8 subset PC's audio device units call (include/prerelease/dsound.h), for the browser
// (docs/web-port.md#audio), so that AEAudioHardwarePC, AEAudioChannel, AEStaticChannel_PC, AEStreamingChannel and
// AESmoothFadeThread run as PC's code, exactly as they do on OpenAL on Linux (audio/dsound_openal.cpp).
//
// The web's reason for a backend of its own: Emscripten's OpenAL needs a Web Audio context, and a worker has none
// (measured in Chrome 156: `typeof AudioContext` is "undefined" in a worker, "function" in the page), so it cannot
// open a device where this module runs. The page owns the AudioContext instead, with an AudioWorklet that copies a
// shared ring to the speakers, and this file mixes into that ring:
//
//   game threads ── Lock/Unlock (its own memory) ──▶ Buffer (a ring, as DirectSound's secondary buffer)
//   Service() ── mixes every playing Buffer ──▶ SharedArrayBuffer ring ──▶ audio-worklet.js ──▶ AudioContext
//
// DirectSound mixed in software too (no free hardware 3D buffers, so CAEAudioHardware::Initialise makes PC's 48
// software channels), so this is the same arrangement with the port's mixer in place of KsUser's: 48 kHz stereo
// 16-bit (InitialisePrimaryBuffer(2, 48000, 16)), a hundredth-of-a-decibel volume made a gain, a source that isn't
// looped stopping at its end with the cursor back at the start, and a 3D buffer panned across the listener's right
// vector. EAX (IKsPropertySet) and the radio's bass EQ (SetFX) are refused, as in the OpenAL backend (#4455).
#include <prerelease/dsound.h>

#include <emscripten.h>

#include <math.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// the port's tracing (platform.h), which the page sets with --trace: a page has no environment
bool PortTraceOn();

// The GUIDs the units name (the SDK's values: dsound.h, and eax.h's for EAX 4.0)
extern "C" {
extern const GUID GUID_NULL = {0, 0, 0, {0, 0, 0, 0, 0, 0, 0, 0}};
extern const GUID IID_IDirectSound3DListener = {0x279AFA84, 0x4981, 0x11CE, {0xA5, 0x21, 0x00, 0x20, 0xAF, 0x0B, 0xE5, 0x60}};
extern const GUID IID_IDirectSound3DBuffer = {0x279AFA86, 0x4981, 0x11CE, {0xA5, 0x21, 0x00, 0x20, 0xAF, 0x0B, 0xE5, 0x60}};
extern const GUID IID_IKsPropertySet = {0x31efac30, 0x515c, 0x11d0, {0xa9, 0xaa, 0x00, 0xaa, 0x00, 0x61, 0xbe, 0x93}};
extern const GUID IID_IDirectSoundFXParamEq = {0xc03ca9fe, 0xfe90, 0x4204, {0x80, 0x78, 0x82, 0x33, 0x4c, 0xd1, 0x77, 0xda}};
extern const GUID GUID_DSFX_STANDARD_PARAMEQ = {0x120ced89, 0x3bf4, 0x4173, {0xa1, 0x32, 0x3c, 0xb4, 0x06, 0xcf, 0x32, 0x31}};
extern const GUID GUID_All_Objects = {0xaa114de5, 0xc262, 0x4169, {0xa1, 0xc8, 0x23, 0xd6, 0x98, 0xcc, 0x73, 0xb5}};
extern const GUID EAXPROPERTYID_EAX40_Context = {0x1d4870ad, 0x0def, 0x43c0, {0xa4, 0x0c, 0x52, 0x36, 0x32, 0x29, 0x63, 0x42}};
extern const GUID EAXPROPERTYID_EAX40_FXSlot0 = {0xc4d79f1e, 0xf1ac, 0x436b, {0xa8, 0x1d, 0xa7, 0x38, 0xe7, 0x04, 0x54, 0x69}};
extern const GUID EAXPROPERTYID_EAX40_Source = {0x1b86b823, 0x22df, 0x4eae, {0x8b, 0x3c, 0x12, 0x78, 0xce, 0x54, 0x42, 0x27}};
}

// ---------------------------------------------------------------------------------------------------------------
// The ring the page's AudioWorklet plays: a header (Int32Array: read frames, write frames, capacity frames, rate,
// underruns, pushes, the last block's peak) and interleaved stereo int16 after it. The page makes it and shares it
// with this worker; the worklet advances the read count, this side the write count. No AudioContext exists until the
// player clicks, so nothing drains the ring before then and Pump finds it full: that is the browser's gesture gate,
// and it needs no word passed to the game
// ---------------------------------------------------------------------------------------------------------------

namespace {

const int kRingHeader = 8;          // Int32 words before the samples
const int kRingSampleRate = 48000;  // PC's primary format
const int kTargetFrames = 16384;     // what Service tries to keep buffered (~340 ms)
const int kMixSlice = 4096;         // one mix call's most, so a frame never mixes for long

// The ring's state, as the worklet keeps it: how many frames are buffered and its capacity (0: no ring). The page's
// worklet is what advances the read count, so before the player's click nothing drains the ring and it stays full:
// the mixer's clock is the page's, not a gesture the game would have to be told about
EM_JS(int, gtasa_audio_ring_state, (int *capacity), {
    const ring = Module['audioRing'];
    if (!ring) {
        setValue(capacity, 0, 'i32');
        return 0;
    }
    const header = new Int32Array(ring, 0, 8);
    setValue(capacity, Atomics.load(header, 2), 'i32');
    return Atomics.load(header, 1) - Atomics.load(header, 0);
});

// The mixed frames go in at the write count, wrapping at the capacity. JS does the copy: the samples are in wasm's
// memory, which is not the ring's
EM_JS(int, gtasa_audio_ring_push, (int frames, intptr_t samples), {
    const ring = Module['audioRing'];
    if (!ring) return 0;
    const header = new Int32Array(ring, 0, 8);
    const data = new Int16Array(ring, 32);
    const capacity = Atomics.load(header, 2);
    const write = Atomics.load(header, 1);
    const free = capacity - (write - Atomics.load(header, 0));
    if (frames > free) frames = free;
    if (frames <= 0) return 0;
    const src = HEAP16.subarray(samples >> 1, (samples >> 1) + frames * 2);
    const at = write % capacity;
    const first = Math.min(frames, capacity - at);
    data.set(src.subarray(0, first * 2), at * 2);
    if (frames > first) data.set(src.subarray(first * 2), 0);
    Atomics.store(header, 1, write + frames);
    Atomics.add(header, 5, 1);
    Atomics.notify(header, 1);
    return frames;
});

bool traceAudio;

// DirectSound is left-handed and the listener's right vector comes from its front: z changes sign on the way in, as
// the OpenAL backend's does, so a position means the same to both
inline void ToListenerSpace(float &z) { z = -z; }

// hundredths of a decibel (DSBVOLUME_MIN is silence) as a linear gain
float GainFromVolume(LONG volume)
{
    if (volume <= DSBVOLUME_MIN)
        return 0.0f;
    if (volume >= DSBVOLUME_MAX)
        return 1.0f;
    return powf(10.0f, (float)volume / 2000.0f);
}

class Listener : public IDirectSound3DListener
{
    volatile LONG refs;

public:
    Listener() : refs(1) {}
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID, void **object)
    {
        *object = NULL;
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() { return __atomic_add_fetch(&refs, 1, __ATOMIC_ACQ_REL); }
    ULONG STDMETHODCALLTYPE Release()
    {
        ULONG left = __atomic_sub_fetch(&refs, 1, __ATOMIC_ACQ_REL);
        if (left == 0)
            delete this;
        return left;
    }
    // the mixer's own listener: every 3D buffer pans against it
    HRESULT STDMETHODCALLTYPE SetPosition(D3DVALUE x, D3DVALUE y, D3DVALUE z, DWORD);
    HRESULT STDMETHODCALLTYPE SetOrientation(D3DVALUE frontX, D3DVALUE frontY, D3DVALUE frontZ, D3DVALUE topX,
                                             D3DVALUE topY, D3DVALUE topZ, DWORD);
    HRESULT STDMETHODCALLTYPE SetRolloffFactor(D3DVALUE, DWORD) { return DS_OK; }
    HRESULT STDMETHODCALLTYPE SetDopplerFactor(D3DVALUE, DWORD) { return DS_OK; }
    HRESULT STDMETHODCALLTYPE CommitDeferredSettings() { return DS_OK; }
};

class Buffer;

// the 3D side of a buffer (QueryInterface's IID_IDirectSound3DBuffer): its references are the buffer's
class Buffer3D : public IDirectSound3DBuffer
{
public:
    Buffer *owner;
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void **object);
    ULONG STDMETHODCALLTYPE AddRef();
    ULONG STDMETHODCALLTYPE Release();
    HRESULT STDMETHODCALLTYPE SetPosition(D3DVALUE x, D3DVALUE y, D3DVALUE z, DWORD apply);
};

const int kMaxBuffers = 256;

// The mixer: DirectSound's software mixing, over the buffers that exist. Its own lock, since the stream thread and
// the main thread both call in (Lock/Unlock and the polls)
pthread_mutex_t mixLock = PTHREAD_MUTEX_INITIALIZER;
Buffer *mixBuffers[kMaxBuffers];
int mixBufferCount;
short mixOut[kMixSlice * 2];  // one slice of stereo
float listenerX, listenerY, listenerZ;
float listenerRightX = 1.0f, listenerRightY;  // the right vector, from the front and top the listener was given
bool mixedOnce;
long mixCalls, mixVoices;

void Pump();  // mixes into the page's ring, below (a Buffer's methods need it)

class Buffer : public IDirectSoundBuffer8
{
    volatile LONG refs;
    bool primary;
    DWORD caps;
    unsigned char *data;
    DWORD size;
    DWORD sampleRate;
    WORD blockAlign;
    WORD channels;
    WORD bits;
    LONG volume;
    DWORD cursor;      // the play position in bytes, which the mixer moves and the units read and set
    double position;   // the same in sample frames, which may sit between two of them (a pitched buffer)
    double pitch;
    bool looping;
    bool playing;
    bool threeD;
    float posX, posY, posZ;
    Buffer3D facet;

public:
    Buffer()
        : refs(1), primary(false), caps(0), data(NULL), size(0), sampleRate(0), blockAlign(1), channels(1), bits(16),
          volume(DSBVOLUME_MAX), cursor(0), position(0), pitch(1.0), looping(false), playing(false), threeD(false),
          posX(0.0f), posY(0.0f), posZ(0.0f)
    {
        facet.owner = this;
    }

    ~Buffer()
    {
        pthread_mutex_lock(&mixLock);
        for (int i = 0; i < mixBufferCount; i++)
            if (mixBuffers[i] == this) {
                mixBuffers[i] = mixBuffers[--mixBufferCount];
                break;
            }
        pthread_mutex_unlock(&mixLock);
        free(data);
    }

    HRESULT Create(LPCDSBUFFERDESC desc)
    {
        caps = desc->dwFlags;
        if (caps & DSBCAPS_PRIMARYBUFFER) {
            primary = true;
            return DS_OK;
        }
        const WAVEFORMATEX *format = desc->lpwfxFormat;
        if (!format || format->wFormatTag != WAVE_FORMAT_PCM || !desc->dwBufferBytes || format->nChannels < 1 ||
            format->nChannels > 2 || (format->wBitsPerSample != 8 && format->wBitsPerSample != 16))
            return DSERR_INVALIDPARAM;

        channels = (WORD)format->nChannels;
        bits = (WORD)format->wBitsPerSample;
        sampleRate = format->nSamplesPerSec;
        blockAlign = format->nBlockAlign ? format->nBlockAlign : (WORD)(channels * bits / 8);
        size = desc->dwBufferBytes / blockAlign * blockAlign;
        data = (unsigned char *)calloc(1, size);
        if (!data)
            return DSERR_GENERIC;
        threeD = (caps & DSBCAPS_CTRL3D) != 0;

        pthread_mutex_lock(&mixLock);
        if (mixBufferCount < kMaxBuffers)
            mixBuffers[mixBufferCount++] = this;
        pthread_mutex_unlock(&mixLock);
        return DS_OK;
    }

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void **object)
    {
        *object = NULL;
        if (primary && iid == IID_IDirectSound3DListener) {
            *object = static_cast<IDirectSound3DListener *>(new Listener);
            return DS_OK;
        }
        if (!primary && threeD && iid == IID_IDirectSound3DBuffer) {
            AddRef();
            *object = static_cast<IDirectSound3DBuffer *>(&facet);
            return DS_OK;
        }
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() { return __atomic_add_fetch(&refs, 1, __ATOMIC_ACQ_REL); }
    ULONG STDMETHODCALLTYPE Release()
    {
        ULONG left = __atomic_sub_fetch(&refs, 1, __ATOMIC_ACQ_REL);
        if (left == 0)
            delete this;
        return left;
    }

    HRESULT STDMETHODCALLTYPE GetCurrentPosition(LPDWORD play, LPDWORD write)
    {
        Pump();  // the units' own poll: the mixer is kept fed here
        pthread_mutex_lock(&mixLock);
        DWORD here = cursor;
        pthread_mutex_unlock(&mixLock);
        if (play)
            *play = here;
        if (write)
            *write = here;
        return DS_OK;
    }
    HRESULT STDMETHODCALLTYPE GetVolume(LPLONG out)
    {
        *out = volume;
        return DS_OK;
    }
    HRESULT STDMETHODCALLTYPE GetStatus(LPDWORD status)
    {
        *status = 0;
        pthread_mutex_lock(&mixLock);
        bool on = playing;
        bool loop = looping;
        pthread_mutex_unlock(&mixLock);
        if (on) {
            *status = DSBSTATUS_PLAYING | DSBSTATUS_LOCSOFTWARE;
            if (loop)
                *status |= DSBSTATUS_LOOPING;
        }
        return DS_OK;
    }
    HRESULT STDMETHODCALLTYPE Lock(DWORD offset, DWORD bytes, LPVOID *audio1, LPDWORD bytes1, LPVOID *audio2,
                                   LPDWORD bytes2, DWORD flags)
    {
        if (!data)
            return DSERR_INVALIDPARAM;
        if (flags & DSBLOCK_ENTIREBUFFER) {
            offset = 0;
            bytes = size;
        }
        if (offset >= size || bytes > size)
            return DSERR_INVALIDPARAM;
        DWORD first = size - offset < bytes ? size - offset : bytes;
        *audio1 = data + offset;
        *bytes1 = first;
        if (audio2) {
            *audio2 = first < bytes ? data : NULL;
            if (bytes2)
                *bytes2 = bytes - first;
        }
        return DS_OK;
    }
    HRESULT STDMETHODCALLTYPE Unlock(LPVOID, DWORD, LPVOID, DWORD) { return DS_OK; }
    // plays on from the cursor (a stopped buffer keeps its place, as DirectSound's does)
    HRESULT STDMETHODCALLTYPE Play(DWORD, DWORD, DWORD flags)
    {
        if (!data)
            return DSERR_INVALIDPARAM;
        pthread_mutex_lock(&mixLock);
        looping = (flags & DSBPLAY_LOOPING) != 0;
        playing = true;
        pthread_mutex_unlock(&mixLock);
        Pump();
        return DS_OK;
    }
    HRESULT STDMETHODCALLTYPE SetCurrentPosition(DWORD where)
    {
        pthread_mutex_lock(&mixLock);
        cursor = where < size ? where / blockAlign * blockAlign : 0;
        position = (double)(cursor / blockAlign);
        pthread_mutex_unlock(&mixLock);
        return DS_OK;
    }
    // the primary buffer's format: the device mixes at InitialisePrimaryBuffer's 48000 Hz from the start
    HRESULT STDMETHODCALLTYPE SetFormat(LPCWAVEFORMATEX) { return primary ? DS_OK : DSERR_INVALIDPARAM; }
    HRESULT STDMETHODCALLTYPE SetVolume(LONG value)
    {
        if (value < DSBVOLUME_MIN)
            value = DSBVOLUME_MIN;
        if (value > DSBVOLUME_MAX)
            value = DSBVOLUME_MAX;
        pthread_mutex_lock(&mixLock);
        volume = value;
        pthread_mutex_unlock(&mixLock);
        return DS_OK;
    }
    HRESULT STDMETHODCALLTYPE SetFrequency(DWORD frequency)
    {
        pthread_mutex_lock(&mixLock);
        pitch = frequency && sampleRate ? (double)frequency / (double)sampleRate : 1.0;
        pthread_mutex_unlock(&mixLock);
        return DS_OK;
    }
    // DirectSound's Stop keeps the cursor where it is: a pause
    HRESULT STDMETHODCALLTYPE Stop()
    {
        pthread_mutex_lock(&mixLock);
        playing = false;
        pthread_mutex_unlock(&mixLock);
        return DS_OK;
    }
    HRESULT STDMETHODCALLTYPE Restore() { return DS_OK; }
    HRESULT STDMETHODCALLTYPE SetFX(DWORD count, LPDSEFFECTDESC, LPDWORD) { return count ? DSERR_UNSUPPORTED : DS_OK; }
    HRESULT STDMETHODCALLTYPE GetObjectInPath(REFGUID, DWORD, REFGUID, LPVOID *out)
    {
        *out = NULL;
        return DSERR_UNSUPPORTED;
    }

    void SetPosition3D(float x, float y, float z)
    {
        pthread_mutex_lock(&mixLock);
        posX = x;
        posY = y;
        posZ = z;
        pthread_mutex_unlock(&mixLock);
    }

    // One voice into the slice: DirectSound's, with the volume as a gain and a 3D buffer panned across the listener's
    // right vector. Called with the mixer's lock held
    void Mix(short *out, int frames)
    {
        if (!playing || !data || !size)
            return;
        const int sampleFrames = size / blockAlign;
        if (!sampleFrames)
            return;

        float gain = GainFromVolume(volume);
        if (gain <= 0.0f)
            return;
        float leftGain = gain * 0.70710678f, rightGain = gain * 0.70710678f;
        if (threeD) {
            float dx = posX - listenerX, dy = posY - listenerY, dz = posZ - listenerZ;
            float length = sqrtf(dx * dx + dy * dy + dz * dz);
            if (length > 0.0001f) {
                float pan = (dx * listenerRightX + dy * listenerRightY) / length;  // -1 left, +1 right
                if (pan < -1.0f)
                    pan = -1.0f;
                if (pan > 1.0f)
                    pan = 1.0f;
                leftGain = gain * sqrtf(0.5f * (1.0f - pan));
                rightGain = gain * sqrtf(0.5f * (1.0f + pan));
            }
        }

        double step = pitch * (double)sampleRate / (double)kRingSampleRate;
        if (step <= 0.0)
            return;
        mixVoices++;
        for (int i = 0; i < frames; i++) {
            if (!playing)
                break;
            if (position >= sampleFrames) {
                if (looping)
                    position -= sampleFrames;
                else {
                    ended();
                    break;
                }
            }
            int at = (int)position;
            float frac = (float)(position - at);
            int next = at + 1;
            if (next >= sampleFrames)
                next = looping ? 0 : at;

            float left, right;
            if (channels == 1) {
                left = right = Sample(at) * (1.0f - frac) + Sample(next) * frac;
            } else {
                left = Sample(at * 2) * (1.0f - frac) + Sample(next * 2) * frac;
                right = Sample(at * 2 + 1) * (1.0f - frac) + Sample(next * 2 + 1) * frac;
            }
            float l = out[i * 2] / 32768.0f + left * leftGain;
            float r = out[i * 2 + 1] / 32768.0f + right * rightGain;
            if (l > 1.0f) l = 1.0f;
            if (l < -1.0f) l = -1.0f;
            if (r > 1.0f) r = 1.0f;
            if (r < -1.0f) r = -1.0f;
            out[i * 2] = (short)(l * 32767.0f);
            out[i * 2 + 1] = (short)(r * 32767.0f);

            position += step;
            cursor = (DWORD)((int)position % sampleFrames) * blockAlign;
        }
    }

private:
    // a sample as -1..1, from the buffer's own format
    float Sample(int index)
    {
        if (bits == 8)
            return ((float)data[index] - 128.0f) / 128.0f;
        const short *samples = (const short *)data;
        return (float)samples[index] / 32768.0f;
    }

    // a sound that isn't looped has played to its end: DirectSound's cursor goes back to the start
    void ended()
    {
        playing = false;
        position = 0.0;
        cursor = 0;
    }
};

// The mixer's lock is held by Mix, so the units' calls take it, and this walks the list under it
void Pump()
{
    int capacity = 0;
    int used = gtasa_audio_ring_state(&capacity);
    if (capacity <= 0)
        return;  // no page ring: the page is not listening

    pthread_mutex_lock(&mixLock);
    int want = kTargetFrames - used;
    while (want > 0) {
        int frames = want > kMixSlice ? kMixSlice : want;
        memset(mixOut, 0, (size_t)frames * 2 * sizeof(short));
        for (int i = 0; i < mixBufferCount; i++)
            mixBuffers[i]->Mix(mixOut, frames);
        int pushed = gtasa_audio_ring_push(frames, (intptr_t)mixOut);
        mixCalls++;
        if (!mixedOnce) {
            mixedOnce = true;
            if (traceAudio)
                fprintf(stderr, "gta_sa: audio: the first mix, %d frames into a %d frame ring\n", frames, capacity);
        }
        if (pushed < frames)
            break;  // the ring filled up: the worklet has to catch up first
        want -= frames;
    }
    pthread_mutex_unlock(&mixLock);
}

}  // namespace

// The listener's: every 3D buffer pans against these. Positions are the game's (left-handed) z flipped, as the OpenAL
// backend sends them
HRESULT STDMETHODCALLTYPE Listener::SetPosition(D3DVALUE x, D3DVALUE y, D3DVALUE z, DWORD)
{
    ToListenerSpace(z);
    pthread_mutex_lock(&mixLock);
    listenerX = (float)x;
    listenerY = (float)y;
    listenerZ = (float)z;
    pthread_mutex_unlock(&mixLock);
    return DS_OK;
}

HRESULT STDMETHODCALLTYPE Listener::SetOrientation(D3DVALUE frontX, D3DVALUE frontY, D3DVALUE frontZ, D3DVALUE topX,
                                                   D3DVALUE topY, D3DVALUE topZ, DWORD)
{
    ToListenerSpace(frontZ);
    ToListenerSpace(topZ);
    // right = front x top (DirectSound's left-handed cross product), normalised, for the pan
    float rx = frontY * topZ - frontZ * topY;
    float ry = frontZ * topX - frontX * topZ;
    float length = sqrtf(rx * rx + ry * ry);
    pthread_mutex_lock(&mixLock);
    if (length > 0.0001f) {
        listenerRightX = rx / length;
        listenerRightY = ry / length;
    } else {
        listenerRightX = 1.0f;
        listenerRightY = 0.0f;
    }
    pthread_mutex_unlock(&mixLock);
    return DS_OK;
}

// EAX's property sets (IKsPropertySet) are #4455's
HRESULT STDMETHODCALLTYPE Buffer3D::QueryInterface(REFIID, void **object)
{
    *object = NULL;
    return E_NOINTERFACE;
}
ULONG STDMETHODCALLTYPE Buffer3D::AddRef() { return owner->AddRef(); }
ULONG STDMETHODCALLTYPE Buffer3D::Release() { return owner->Release(); }
HRESULT STDMETHODCALLTYPE Buffer3D::SetPosition(D3DVALUE x, D3DVALUE y, D3DVALUE z, DWORD)
{
    ToListenerSpace(z);
    owner->SetPosition3D((float)x, (float)y, (float)z);
    return DS_OK;
}

namespace {

class Device : public IDirectSound8
{
    volatile LONG refs;

public:
    Device() : refs(1) {}

    bool Open()
    {
        traceAudio = PortTraceOn();
        int capacity = 0;
        gtasa_audio_ring_state(&capacity);
        if (traceAudio)
            fprintf(stderr, "gta_sa: audio: DirectSound's software mixing at %d Hz, 2 channels, 16 bit, into the "
                            "page's %d frame ring\n",
                    kRingSampleRate, capacity);
        return true;
    }

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID, void **object)
    {
        *object = NULL;
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() { return __atomic_add_fetch(&refs, 1, __ATOMIC_ACQ_REL); }
    ULONG STDMETHODCALLTYPE Release()
    {
        ULONG left = __atomic_sub_fetch(&refs, 1, __ATOMIC_ACQ_REL);
        if (left == 0)
            delete this;
        return left;
    }
    HRESULT STDMETHODCALLTYPE CreateSoundBuffer(LPCDSBUFFERDESC desc, IDirectSoundBuffer **out, LPUNKNOWN)
    {
        *out = NULL;
        Buffer *buffer = new Buffer;
        HRESULT result = buffer->Create(desc);
        if (FAILED(result)) {
            if (traceAudio)
                fprintf(stderr, "gta_sa: CreateSoundBuffer failed (0x%lx)\n", (unsigned long)result);
            buffer->Release();
            return result;
        }
        *out = buffer;
        return DS_OK;
    }
    // no free hardware 3D buffers: PC's software mixing (48 channels)
    HRESULT STDMETHODCALLTYPE GetCaps(LPDSCAPS caps)
    {
        DWORD size = caps->dwSize;
        memset(caps, 0, sizeof(*caps));
        caps->dwSize = size;
        caps->dwMinSecondarySampleRate = 100;
        caps->dwMaxSecondarySampleRate = 200000;
        caps->dwPrimaryBuffers = 1;
        return DS_OK;
    }
    HRESULT STDMETHODCALLTYPE SetCooperativeLevel(HWND, DWORD) { return DS_OK; }
    HRESULT STDMETHODCALLTYPE GetSpeakerConfig(LPDWORD config)
    {
        *config = 4;  // DSSPEAKER_STEREO
        return DS_OK;
    }
};

}  // namespace

// The frame's: the window's swap calls it (platform/window_webgl.cpp), so the ring is topped up once a frame and the
// sound doesn't depend on whether the game is polling a buffer
extern "C" void GtasaWebAudioPump(void)
{
    Pump();
}

// EAX.DLL's: the device CAEAudioHardware::Initialise makes. The browser's mixer is always there, as a sound card's
// DirectSound is on a machine with one
extern "C" HRESULT WINAPI EAXDirectSoundCreate8(GUID *, LPDIRECTSOUND8 *out, IUnknown *)
{
    Device *device = new Device;
    if (!device->Open()) {
        device->Release();
        *out = NULL;
        return DSERR_GENERIC;
    }
    *out = device;
    return DS_OK;
}

// DirectSound's: the same device, which the movies' sound renderer opens on a build that has movies
extern "C" HRESULT WINAPI DirectSoundCreate8(const GUID *, LPDIRECTSOUND8 *out, LPUNKNOWN)
{
    return EAXDirectSoundCreate8(NULL, out, NULL);
}
