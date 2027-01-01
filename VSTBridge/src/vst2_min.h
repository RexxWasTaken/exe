#ifndef VSTCALLBACK
#if defined(_WIN32)
#define VSTCALLBACK __cdecl
#else
#define VSTCALLBACK
#endif
#endif
#pragma once
// Minimal VST2 ABI definitions (public ABI). No Steinberg SDK required.
#include <stddef.h>
#include <stdint.h>

#define VST_MAGIC 0x56737450
#define kEffectMagic VST_MAGIC

enum AEffectOpcodes {
    effOpen = 0,
    effClose = 1,
    effSetProgram = 2,
    effGetProgram = 3,
    effSetProgramName = 4,
    effGetProgramName = 5,
    effGetParamLabel = 6,
    effGetParamDisplay = 7,
    effGetParamName = 8,
    effSetSampleRate = 10,
    effSetBlockSize = 11,
    effMainsChanged = 12,
    effEditGetRect = 13,
    effEditOpen = 14,
    effEditClose = 15,
    effEditIdle = 19,
    effGetChunk = 23,
    effSetChunk = 24,
    effProcessEvents = 25,
    effCanBeAutomated = 26,
    effString2Parameter = 27,
    effGetNumMidiInputChannels = 36,
    effGetNumMidiOutputChannels = 37,
    effGetEffectName = 45,
    effGetParameterProperties = 56,
    effGetVendorString = 47,
    effGetProductString = 48,
    effGetVendorVersion = 49,
    effVendorSpecific = 50,
    effCanDo = 51,
    effGetTailSize = 52,
    effGetInputProperties = 33,
    effGetOutputProperties = 34,
    effGetPlugCategory = 35,
    effSetBypass = 44,
    effGetVstVersion = 58
};

enum AEffectFlags {
    effFlagsHasEditor = 1 << 0,
    effFlagsCanReplacing = 1 << 4,
    effFlagsProgramChunks = 1 << 5,
    effFlagsIsSynth = 1 << 8,
    effFlagsCanDoubleReplacing = 1 << 12
};

struct AEffect;

typedef intptr_t (VSTCALLBACK *audioMasterCallback)(struct AEffect* effect, int32_t opcode, int32_t index,
                                                    intptr_t value, void* ptr, float opt);
typedef intptr_t (VSTCALLBACK *dispatcherProc)(struct AEffect* effect, int32_t opcode, int32_t index,
                                               intptr_t value, void* ptr, float opt);
typedef void (VSTCALLBACK *processProc)(struct AEffect* effect, float** inputs, float** outputs, int32_t sampleFrames);
typedef void (VSTCALLBACK *processReplacingProc)(struct AEffect* effect, float** inputs, float** outputs, int32_t sampleFrames);
typedef void (VSTCALLBACK *setParameterProc)(struct AEffect* effect, int32_t index, float parameter);
typedef float (VSTCALLBACK *getParameterProc)(struct AEffect* effect, int32_t index);

#pragma pack(push, 8)
struct AEffect {
    int32_t magic;
    dispatcherProc dispatcher;
    processProc process; // deprecated
    setParameterProc setParameter;
    getParameterProc getParameter;
    int32_t numPrograms;
    int32_t numParams;
    int32_t numInputs;
    int32_t numOutputs;
    int32_t flags;
    intptr_t resvd1;
    intptr_t resvd2;
    int32_t initialDelay;
    int32_t realQualities; // deprecated
    int32_t offQualities;  // deprecated
    float ioRatio;         // deprecated
    void* object;
    void* user;
    int32_t uniqueID;
    int32_t version;
    processReplacingProc processReplacing;
    void (VSTCALLBACK *processDoubleReplacing)(struct AEffect* effect, double** inputs, double** outputs, int32_t sampleFrames);
    char future[56];
};
#pragma pack(pop)

static_assert(kEffectMagic == 0x56737450, "VST2 AEffect magic must be 'VstP'");
static_assert(offsetof(AEffect, dispatcher) == (sizeof(void*) == 8 ? 8 : 4),
              "Unexpected VST2 AEffect dispatcher offset");
static_assert(offsetof(AEffect, uniqueID) == (sizeof(void*) == 8 ? 112 : 72),
              "Unexpected VST2 AEffect uniqueID offset");
static_assert(sizeof(AEffect) == (sizeof(void*) == 8 ? 192 : 144),
              "Unexpected VST2 AEffect size");

static inline void vst_strncpy(char* dst, const char* src, int maxlen) {
    if (!dst || maxlen <= 0) return;
    if (!src) { dst[0] = 0; return; }
    int i = 0;
    for (; i < maxlen - 1 && src[i]; ++i) dst[i] = src[i];
    dst[i] = 0;
}
