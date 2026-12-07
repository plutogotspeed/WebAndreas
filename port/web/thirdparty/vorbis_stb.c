// The vorbisfile subset PC's audio decoder calls (src/Game/Audio/AEVorbisDecoder.cpp), on stb_vorbis: a wasm32 build
// of libvorbis would need sources the tree does not carry, and stb_vorbis is a single public-domain C file. The data
// comes from the game's CAEDataStream callbacks, which already apply AEStreamTransformer to the streams' pack data.
//
// OggVorbis_File is opaque in the web header and only ever allocated with `new`: this file's WebOgg fits in it.
#define STB_VORBIS_NO_STDIO
#include "stb_vorbis.c"

#include "vorbis/vorbisfile.h"

#include <stdlib.h>
#include <string.h>

typedef struct
{
    stb_vorbis *decoder;
    unsigned char *memory;
    int length;
    vorbis_info info;
    ov_callbacks callbacks;
    void *datasource;
} WebOgg;

int ov_open_callbacks(void *datasource, OggVorbis_File *vf, const char *initial, long ibytes, ov_callbacks callbacks)
{
    (void)initial;
    (void)ibytes;
    if (!vf || !callbacks.read_func)
        return OV_EINVAL;

    WebOgg *ogg = (WebOgg *)vf;
    memset(ogg, 0, sizeof(*ogg));
    ogg->callbacks = callbacks;
    ogg->datasource = datasource;

    if (callbacks.seek_func)
        callbacks.seek_func(datasource, 0, SEEK_SET);

    size_t capacity = 1 << 16, length = 0;
    unsigned char *memory = (unsigned char *)malloc(capacity);
    if (!memory)
        return OV_EFAULT;
    for (;;) {
        if (length == capacity) {
            size_t grown = capacity * 2;
            unsigned char *bigger = (unsigned char *)realloc(memory, grown);
            if (!bigger) {
                free(memory);
                return OV_EFAULT;
            }
            memory = bigger;
            capacity = grown;
        }
        size_t got = callbacks.read_func(memory + length, 1, capacity - length, datasource);
        if (!got)
            break;
        length += got;
        if (length > 256u << 20)  // a corrupt size should not exhaust the wasm heap
            break;
    }
    if (!length) {
        free(memory);
        return OV_EREAD;
    }

    int error = 0;
    ogg->decoder = stb_vorbis_open_memory(memory, (int)length, &error, NULL);
    if (!ogg->decoder) {
        free(memory);
        return OV_ENOTVORBIS;
    }
    ogg->memory = memory;
    ogg->length = (int)length;

    stb_vorbis_info info = stb_vorbis_get_info(ogg->decoder);
    ogg->info.version = 0;
    ogg->info.channels = info.channels;
    ogg->info.rate = info.sample_rate;
    ogg->info.bitrate_upper = 0;
    ogg->info.bitrate_nominal = 0;
    ogg->info.bitrate_lower = 0;
    ogg->info.bitrate_window = 0;
    ogg->info.codec_setup = NULL;
    return 0;
}

int ov_clear(OggVorbis_File *vf)
{
    if (!vf)
        return OV_EINVAL;
    WebOgg *ogg = (WebOgg *)vf;
    if (ogg->decoder)
        stb_vorbis_close(ogg->decoder);
    free(ogg->memory);
    memset(ogg, 0, sizeof(*ogg));
    return 0;
}

vorbis_info *ov_info(OggVorbis_File *vf, int link)
{
    (void)link;
    return vf ? &((WebOgg *)vf)->info : NULL;
}

long ov_read(OggVorbis_File *vf, char *buffer, int length, int bigendianp, int word, int sgned, int *bitstream)
{
    (void)bigendianp;
    if (bitstream)
        *bitstream = 0;
    if (!vf || !buffer || length <= 0 || word != 2 || !sgned)
        return 0;
    WebOgg *ogg = (WebOgg *)vf;
    if (!ogg->decoder)
        return 0;
    int channels = ogg->info.channels > 0 ? ogg->info.channels : 2;
    // stb takes the output's length in shorts (length bytes / 2), not in frames: passing frames made every read
    // return 1/channels of what was asked for, and the last 4-byte remainder could never be filled
    int frames = stb_vorbis_get_samples_short_interleaved(ogg->decoder, channels, (short *)buffer, length / 2);
    return frames * channels * 2;
}

int ov_time_seek(OggVorbis_File *vf, double pos)
{
    if (!vf || pos < 0.0)
        return OV_EINVAL;
    WebOgg *ogg = (WebOgg *)vf;
    if (!ogg->decoder)
        return OV_EFAULT;
    return stb_vorbis_seek(ogg->decoder, (unsigned int)(pos * (double)ogg->info.rate)) ? 0 : OV_ENOSEEK;
}

double ov_time_tell(OggVorbis_File *vf)
{
    if (!vf)
        return 0.0;
    WebOgg *ogg = (WebOgg *)vf;
    if (!ogg->decoder || ogg->info.rate <= 0)
        return 0.0;
    return (double)stb_vorbis_get_sample_offset(ogg->decoder) / (double)ogg->info.rate;
}

double ov_time_total(OggVorbis_File *vf, int i)
{
    (void)i;
    if (!vf)
        return 0.0;
    WebOgg *ogg = (WebOgg *)vf;
    if (!ogg->decoder)
        return 0.0;
    return (double)stb_vorbis_stream_length_in_seconds(ogg->decoder);
}
