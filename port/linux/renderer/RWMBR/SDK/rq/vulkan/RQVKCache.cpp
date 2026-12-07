// PC: the Vulkan backend's caches on disk (#4717), in the port's cache folder (platform.h's PortCacheDirectory:
// $XDG_CACHE_HOME/gtasa-pc or ~/.cache/gtasa-pc), under vulkan/:
//
// - spirv/<key>.spv: each shader's SPIR-V, keyed by a hash of its GLSL source, its stage and kCacheVersion
//   (RQVKGLSL.cpp's SPIRVKey), as ES2's ImplShaderCache keeps GL's (scache.txt). A second start compiles nothing with
//   shaderc. SPIR-V doesn't depend on the device, so it's shared by all of them.
// - pipelines-<vendor>-<device>-<uuid>.bin: the VkPipelineCache's data, for that device and driver build (the
//   pipelineCacheUUID changes with the driver); loaded at the start if its header is the device's, saved when new
//   pipelines were made (at most every 300 frames, and at the end).
//
// Files are written to a temporary name and renamed, so a crash never leaves half a file under the real one.
// $GTASA_PORT_VULKAN_CACHE=0 turns both off.
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#if defined(_WIN32)
// the Windows exe (#4724): the C runtime's names for them
#include <direct.h>
#include <process.h>
#include <io.h>
#define mkdir(path, mode) _mkdir(path)
#define getpid _getpid
#define unlink _unlink
#else
#include <unistd.h>
#endif

#include "RQVK.h"
#include "../../../../../platform/platform.h"

namespace vk {

VkPipelineCache pipelineCache;

namespace {

bool enabled;
std::string folder, spirvFolder, pipelinePath;
size_t savedSize;
bool pipelinesDirty;
int lastSaveFrame;

bool ReadFile(const std::string &path, std::vector<unsigned char> &data)
{
    FILE *file = fopen(path.c_str(), "rb");
    if (!file)
        return false;
    fseek(file, 0, SEEK_END);
    long size = ftell(file);
    fseek(file, 0, SEEK_SET);
    bool ok = size > 0;
    if (ok)
    {
        data.resize(size);
        ok = fread(Data(data), 1, size, file) == (size_t)size;
    }
    fclose(file);
    return ok;
}

void WriteFile(const std::string &path, const void *data, size_t size)
{
    char temporary[64];
    snprintf(temporary, sizeof(temporary), ".tmp-%d", (int)getpid());
    std::string partial = path + temporary;
    FILE *file = fopen(partial.c_str(), "wb");
    if (!file)
        return;
    bool ok = fwrite(data, 1, size, file) == size;
    ok = fclose(file) == 0 && ok;
    if (!ok || rename(partial.c_str(), path.c_str()) != 0)
        unlink(partial.c_str());
}

}  // namespace

void CacheInit()
{
    const char *setting = getenv("GTASA_PORT_VULKAN_CACHE");
    enabled = !setting || atoi(setting) != 0;
    std::vector<unsigned char> data;
    if (enabled)
    {
        folder = std::string(PortCacheDirectory()) + "/vulkan";
        spirvFolder = folder + "/spirv";
        mkdir(folder.c_str(), 0755);
        mkdir(spirvFolder.c_str(), 0755);
        char name[128];
        snprintf(name, sizeof(name), "/pipelines-%04x-%04x-", properties.vendorID, properties.deviceID);
        pipelinePath = folder + name;
        for (int i = 0; i < VK_UUID_SIZE; i++)
        {
            snprintf(name, sizeof(name), "%02x", properties.pipelineCacheUUID[i]);
            pipelinePath += name;
        }
        pipelinePath += ".bin";
        // VkPipelineCacheHeaderVersionOne: its length, version, vendor, device and UUID must be this device's, or the
        // data is dropped (a driver should, but needn't, check them itself)
        if (ReadFile(pipelinePath, data))
        {
            VkPipelineCacheHeaderVersionOne header;
            bool ok = data.size() >= sizeof(header);
            if (ok)
            {
                memcpy(&header, Data(data), sizeof(header));
                ok = header.headerSize >= sizeof(header) && header.headerVersion == VK_PIPELINE_CACHE_HEADER_VERSION_ONE &&
                     header.vendorID == properties.vendorID && header.deviceID == properties.deviceID &&
                     !memcmp(header.pipelineCacheUUID, properties.pipelineCacheUUID, VK_UUID_SIZE);
            }
            if (!ok)
                data.clear();
        }
    }
    VkPipelineCacheCreateInfo info = {VK_STRUCTURE_TYPE_PIPELINE_CACHE_CREATE_INFO};
    info.initialDataSize = data.size();
    info.pInitialData = data.empty() ? NULL : Data(data);
    if (vkCreatePipelineCache(device, &info, NULL, &pipelineCache) != VK_SUCCESS)
    {
        info.initialDataSize = 0;
        info.pInitialData = NULL;
        if (vkCreatePipelineCache(device, &info, NULL, &pipelineCache) != VK_SUCCESS)
            pipelineCache = VK_NULL_HANDLE;
    }
    savedSize = data.size();
    if (enabled)
        fprintf(stderr, "renderer: Vulkan caches in %s (pipeline cache %lu bytes)\n", folder.c_str(),
                (unsigned long)data.size());
}

void CachePipelineMade() { pipelinesDirty = true; }

void CacheSave(int frame, bool force)
{
    if (!enabled || !pipelineCache || !pipelinesDirty || (!force && frame - lastSaveFrame < 300))
        return;
    size_t size = 0;
    if (vkGetPipelineCacheData(device, pipelineCache, &size, NULL) != VK_SUCCESS || !size)
        return;
    std::vector<unsigned char> data(size);
    if (vkGetPipelineCacheData(device, pipelineCache, &size, Data(data)) != VK_SUCCESS)
        return;
    WriteFile(pipelinePath, Data(data), size);
    pipelinesDirty = false;
    lastSaveFrame = frame;
    if (statsEnabled)
        fprintf(stderr, "vkstats: pipeline cache saved, %lu bytes (was %lu)\n", (unsigned long)size,
                (unsigned long)savedSize);
    savedSize = size;
}

static std::string SPIRVPath(uint64_t key)
{
    char name[32];
    snprintf(name, sizeof(name), "/%08x%08x.spv", (unsigned)(key >> 32), (unsigned)key);
    return spirvFolder + name;
}

bool CacheLoadSPIRV(uint64_t key, std::vector<uint32_t> &code)
{
    std::vector<unsigned char> data;
    if (!enabled || !ReadFile(SPIRVPath(key), data) || data.size() % 4 || data.size() < 20)
        return false;
    code.resize(data.size() / 4);
    memcpy(Data(code), Data(data), data.size());
    return code[0] == 0x07230203;  // SPIR-V's magic number
}

void CacheStoreSPIRV(uint64_t key, const void *code, size_t size)
{
    if (enabled)
        WriteFile(SPIRVPath(key), code, size);
}

void CacheNoteMissingShader(unsigned flags)
{
    if (!enabled)
        return;
    FILE *file = fopen((folder + "/missing-shaders.txt").c_str(), "a");
    if (!file)
        return;
    fprintf(file, "%08x\n", flags);
    fclose(file);
}

}  // namespace vk
