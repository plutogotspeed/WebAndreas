/* libvorbisfile as the web port's build sees it (docs/web-port.md, phase 1). Not the library: the calls PC's decoder
   makes, declared so Audio/AEVorbisDecoder.cpp and the units that include its header compile, with
   port/linux/stubs/vorbis_null.c answering them — every stream fails to open, as a damaged file would, so no Vorbis
   track plays, which is what the Linux port does without an i386 libvorbisfile. The real library is Ogg Vorbis 1.0.1's
   (deps/oggvorbis-win32sdk-1.0.1 for the matching build): its sources are in neither deps/ nor thirdparty/, so a wasm32
   build of it is its own step — until then the radio's and the user's Vorbis streams are silent, not broken.

   The declarations are the SDK's, in the order and with the types the game's callbacks use
   (AEVorbisDecoder.cpp's vorbisReadCB and the rest), so a real build of the library and this header meet the same
   way. */
#ifndef GTASA_WEB_VORBISFILE_H
#define GTASA_WEB_VORBISFILE_H

#include <stddef.h>

typedef long long ogg_int64_t;

/* the decoder's stream info: the game reads rate and channels (m_pInfo's, AEVorbisDecoder.cpp) */
typedef struct
{
    int version;
    int channels;
    long rate;
    long bitrate_upper;
    long bitrate_nominal;
    long bitrate_lower;
    long bitrate_window;
    void *codec_setup;
} vorbis_info;

/* opaquely as PC has it: the SDK's is 0x2d0 bytes, and the game only ever points at one (new OggVorbis_File) */
typedef struct
{
    unsigned char opaque[0x2d0];
} OggVorbis_File;

typedef size_t (*ov_read_func)(void *ptr, size_t size, size_t nmemb, void *datasource);
typedef int (*ov_seek_func)(void *datasource, ogg_int64_t offset, int whence);
typedef int (*ov_close_func)(void *datasource);
typedef long (*ov_tell_func)(void *datasource);

typedef struct
{
    ov_read_func read_func;
    ov_seek_func seek_func;
    ov_close_func close_func;
    ov_tell_func tell_func;
} ov_callbacks;

/* vorbisfile.h's error values, as the SDK defines them */
#define OV_FALSE -1
#define OV_EOF -2
#define OV_HOLE -3
#define OV_EREAD -128
#define OV_EFAULT -129
#define OV_EIMPL -130
#define OV_EINVAL -131
#define OV_ENOTVORBIS -132
#define OV_EBADHEADER -133
#define OV_EVERSION -134
#define OV_ENOTAUDIO -135
#define OV_EBADPACKET -136
#define OV_EBADLINK -137
#define OV_ENOSEEK -138

#ifdef __cplusplus
extern "C" {
#endif

int ov_open_callbacks(void *datasource, OggVorbis_File *vf, const char *initial, long ibytes, ov_callbacks callbacks);
int ov_clear(OggVorbis_File *vf);
vorbis_info *ov_info(OggVorbis_File *vf, int link);
long ov_read(OggVorbis_File *vf, char *buffer, int length, int bigendianp, int word, int sgned, int *bitstream);
int ov_time_seek(OggVorbis_File *vf, double pos);
double ov_time_tell(OggVorbis_File *vf);
double ov_time_total(OggVorbis_File *vf, int i);

#ifdef __cplusplus
}
#endif

#endif
