#pragma once
// VSTBridge shared protocol (ARM64 proxy <-> x64 host)
// Works across architectures via fixed-size POD types only.

#ifdef _WIN32
  #ifndef NOMINMAX
  #define NOMINMAX
  #endif
  #include <windows.h>
#else
  // For static analysis only; this project targets Windows.
  #include <stdint.h>
  typedef uint32_t DWORD;
  typedef int32_t  LONG;
  typedef uint8_t  BYTE;
#endif

#include <stdint.h>

#define VSTBRIDGE_MAGIC 0x56534252u /* 'VSBR' */
#define VSTBRIDGE_VERSION 1
#define VSTBRIDGE_MAX_CHANNELS 2
#define VSTBRIDGE_MAX_FRAMES 8192
#define VSTBRIDGE_MAX_CHUNK (1024 * 1024) /* 1MB for plugin state */
#define VSTBRIDGE_NAME_LEN 260
#define VSTBRIDGE_PARAM_MAX 4096

enum VstBridgeCommand : uint32_t {
    CMD_NONE = 0,
    CMD_INIT = 1,
    CMD_PROCESS = 2,
    CMD_PROCESS_REPLACING = 3,
    CMD_SET_SAMPLE_RATE = 4,
    CMD_SET_BLOCK_SIZE = 5,
    CMD_MAINS_CHANGED = 6,
    CMD_OPEN = 7,
    CMD_CLOSE = 8,
    CMD_GET_CHUNK = 9,
    CMD_SET_CHUNK = 10,
    CMD_SET_PARAMETER = 11,
    CMD_GET_PARAMETER = 12,
    CMD_GET_PARAM_NAME = 13,
    CMD_GET_PARAM_LABEL = 14,
    CMD_GET_PARAM_DISPLAY = 15,
    CMD_GET_PROGRAM = 16,
    CMD_SET_PROGRAM = 17,
    CMD_GET_NUM_PARAMS = 18,
    CMD_GET_NUM_PROGRAMS = 19,
    CMD_EDITOR_IDLE = 20,
    CMD_PING = 21,
    CMD_SHUTDOWN = 255
};

enum VstBridgeStatus : uint32_t {
    ST_IDLE = 0,
    ST_REQUEST = 1,
    ST_RESPONSE = 2,
    ST_ERROR = 3,
    ST_HOST_READY = 4
};

#pragma pack(push, 8)
struct VstBridgeShared {
    uint32_t magic;
    uint32_t version;
    volatile uint32_t status;      // VstBridgeStatus
    volatile uint32_t command;     // VstBridgeCommand
    volatile uint32_t seq;         // request sequence
    volatile uint32_t host_alive;  // heartbeat counter
    volatile uint32_t shutdown;    // proxy requests shutdown

    // Audio format
    int32_t sampleRate;
    int32_t blockSize;   // frames per block
    int32_t numInputs;
    int32_t numOutputs;
    int32_t numParams;
    int32_t numPrograms;
    int32_t curProgram;

    // Command payload
    int32_t paramIndex;
    float   paramValue;
    int32_t chunkSize;
    int32_t mainsState;  // 0/1
    int32_t resultInt;   // generic int return
    float   resultFloat; // generic float return
    int32_t vstVersion;
    int32_t uniqueId;

    // Names / strings (fixed)
    char targetVstPath[VSTBRIDGE_NAME_LEN];
    char instanceName[128];
    char paramName[128];
    char paramLabel[128];
    char paramDisplay[128];
    char productName[128];
    char vendorName[128];
    char effectName[128];

    // Audio buffers (interleaved per channel)
    float input[VSTBRIDGE_MAX_CHANNELS][VSTBRIDGE_MAX_FRAMES];
    float output[VSTBRIDGE_MAX_CHANNELS][VSTBRIDGE_MAX_FRAMES];

    // Chunk/state buffer
    uint8_t chunk[VSTBRIDGE_MAX_CHUNK];
};
#pragma pack(pop)

static inline void vstbridge_event_names(const char* instance, char* req, size_t reqsz,
                                         char* resp, size_t respsz,
                                         char* hostReady, size_t hrsz) {
#ifdef _WIN32
    // Global namespace so audio service and user session can communicate.
    // Fallback to Local if Global fails is handled at runtime.
    _snprintf_s(req, reqsz, _TRUNCATE, "Global\\VSTBridge_%s_Request", instance);
    _snprintf_s(resp, respsz, _TRUNCATE, "Global\\VSTBridge_%s_Response", instance);
    _snprintf_s(hostReady, hrsz, _TRUNCATE, "Global\\VSTBridge_%s_HostReady", instance);
#else
    (void)instance; (void)req; (void)reqsz; (void)resp; (void)respsz; (void)hostReady; (void)hrsz;
#endif
}

static inline void vstbridge_map_name(const char* instance, char* out, size_t outsz) {
#ifdef _WIN32
    _snprintf_s(out, outsz, _TRUNCATE, "Global\\VSTBridgeMap_%s", instance);
#else
    (void)instance; (void)out; (void)outsz;
#endif
}
