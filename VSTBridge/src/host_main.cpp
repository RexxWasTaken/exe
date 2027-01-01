#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <stdlib.h>
#include <stdarg.h>
#include "vst2_min.h"
#include "bridge_protocol.h"

#if __has_include("build_id.h")
#include "build_id.h"
#endif
#ifndef VSTBRIDGE_BUILD_ID
#define VSTBRIDGE_BUILD_ID "local"
#endif
static const char kBuildId[] = "VSTBRIDGE_BUILD_ID=" VSTBRIDGE_BUILD_ID;

static void log_line(const char* fmt, ...) {
    char path[MAX_PATH];
    GetTempPathA(MAX_PATH, path);
    char file[MAX_PATH];
    _snprintf_s(file, MAX_PATH, _TRUNCATE, "%sVSTBridgeHost.log", path);
    FILE* f = NULL;
    fopen_s(&f, file, "a");
    if (!f) return;
    SYSTEMTIME st; GetLocalTime(&st);
    fprintf(f, "[%04u-%02u-%02u %02u:%02u:%02u.%03u] ",
            st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond, st.wMilliseconds);
    va_list ap; va_start(ap, fmt); vfprintf(f, fmt, ap); va_end(ap);
    fprintf(f, "\n");
    fclose(f);
}

struct HostState {
    VstBridgeShared* shm;
    HANDLE hMap;
    HANDLE hReq;
    HANDLE hResp;
    HANDLE hHostReady;

    HMODULE vstModule;
    AEffect* effect;

    char instanceName[128];
    char targetVst[VSTBRIDGE_NAME_LEN];

    int32_t sampleRate;
    int32_t blockSize;
    bool initializing;
};

static HostState* g_hostState = NULL;

static intptr_t VSTCALLBACK hostCallback(AEffect* effect, int32_t opcode, int32_t index,
                                         intptr_t value, void* ptr, float opt) {
    // The bridge hosts one plugin instance per process.
    (void)effect;

    intptr_t result = 0;
    switch (opcode) {
    case 0: // audioMasterAutomate
        break;
    case 1: // audioMasterVersion
        result = 2400;
        break;
    case 2: // audioMasterCurrentId
        break;
    case 3: // audioMasterIdle
        break;
    case 7: // audioMasterGetTime
        break; // no VstTimeInfo; some plugins can cope
    case 8: // audioMasterProcessEvents
        break;
    case 16: // audioMasterGetSampleRate
        result = g_hostState ? g_hostState->sampleRate : 0;
        break;
    case 17: // audioMasterGetBlockSize
        result = g_hostState ? g_hostState->blockSize : 0;
        break;
    case 32: // audioMasterGetVendorString
        if (ptr) { vst_strncpy((char*)ptr, "PocketNT VSTBridge", 64); result = 1; }
        break;
    case 33: // audioMasterGetProductString
        if (ptr) { vst_strncpy((char*)ptr, "VSTBridgeHost", 64); result = 1; }
        break;
    case 34: // audioMasterGetVendorVersion
        result = 1000;
        break;
    case 35: // audioMasterVendorSpecific
        break;
    case 37: // audioMasterCanDo
        break;
    case 38: // audioMasterGetLanguage
        result = 1; // english
        break;
    default:
        log_line("Unsupported VST audioMaster opcode=%d index=%d value=%lld",
                 opcode, index, (long long)value);
        break;
    }
    if (g_hostState && g_hostState->initializing) {
        log_line("VST initialization callback opcode=%d index=%d value=%lld ptr=%p opt=%g return=%lld",
                 opcode, index, (long long)value, ptr, (double)opt, (long long)result);
    }
    return result;
}

typedef AEffect* (VSTCALLBACK *VstEntry)(audioMasterCallback);

static int log_entry_exception(EXCEPTION_POINTERS* exception) {
    DWORD code = exception && exception->ExceptionRecord
        ? exception->ExceptionRecord->ExceptionCode : 0;
    void* address = exception && exception->ExceptionRecord
        ? exception->ExceptionRecord->ExceptionAddress : NULL;
    log_line("VST entry point raised structured exception code=0x%08lx address=%p",
             (unsigned long)code, address);
    return EXCEPTION_EXECUTE_HANDLER;
}

static bool invoke_vst_entry(VstEntry entry, audioMasterCallback callback, AEffect** effect) {
    __try {
        *effect = entry(callback);
        return true;
    } __except(log_entry_exception(GetExceptionInformation())) {
        return false;
    }
}

static bool load_vst(HostState* hs) {
    if (hs->effect) return true;
    const char* path = hs->targetVst[0] ? hs->targetVst : (hs->shm ? hs->shm->targetVstPath : "");
    if (!path || !path[0]) { log_line("No target VST path"); return false; }

    log_line("Loading VST: %s", path);
    hs->initializing = true;
    hs->vstModule = LoadLibraryA(path);
    if (!hs->vstModule) {
        log_line("LoadLibrary failed err=%lu for %s", GetLastError(), path);
        hs->initializing = false;
        return false;
    }

    const char* entryName = "VSTPluginMain";
    VstEntry entry = (VstEntry)GetProcAddress(hs->vstModule, "VSTPluginMain");
    if (!entry) {
        entryName = "main";
        entry = (VstEntry)GetProcAddress(hs->vstModule, entryName);
    }
    if (!entry) {
        entryName = "VstPluginMain";
        entry = (VstEntry)GetProcAddress(hs->vstModule, entryName);
    }
    if (!entry) {
        log_line("No VST entry point found");
        hs->initializing = false;
        FreeLibrary(hs->vstModule); hs->vstModule = NULL;
        return false;
    }

    log_line("Selected VST entry point export=%s address=%p", entryName, (void*)entry);
    AEffect* eff = NULL;
    if (!invoke_vst_entry(entry, hostCallback, &eff)) {
        hs->initializing = false;
        FreeLibrary(hs->vstModule); hs->vstModule = NULL;
        return false;
    }
    if (!eff) {
        log_line("VST entry returned NULL");
        hs->initializing = false;
        FreeLibrary(hs->vstModule); hs->vstModule = NULL;
        return false;
    }
    if (eff->magic != kEffectMagic) {
        log_line("Bad VST magic 0x%08x (expected 0x%08x)",
                 (unsigned)eff->magic, (unsigned)kEffectMagic);
        hs->initializing = false;
        FreeLibrary(hs->vstModule); hs->vstModule=NULL; return false;
    }

    hs->effect = eff;
    log_line("VST loaded: magic ok, numParams=%d numPrograms=%d numIn=%d numOut=%d flags=0x%x",
             eff->numParams, eff->numPrograms, eff->numInputs, eff->numOutputs, eff->flags);

    // open
    eff->dispatcher(eff, effOpen, 0, 0, NULL, 0.0f);
    if (hs->sampleRate > 0) eff->dispatcher(eff, effSetSampleRate, 0, 0, NULL, (float)hs->sampleRate);
    if (hs->blockSize > 0)  eff->dispatcher(eff, effSetBlockSize, 0, hs->blockSize, NULL, 0.0f);
    eff->dispatcher(eff, effMainsChanged, 0, 1, NULL, 0.0f);

    // publish info to shm
    if (hs->shm) {
        hs->shm->numParams = eff->numParams;
        hs->shm->numPrograms = eff->numPrograms;
        hs->shm->numInputs = eff->numInputs;
        hs->shm->numOutputs = eff->numOutputs;
        hs->shm->uniqueId = eff->uniqueID;
        hs->shm->vstVersion = eff->version;
        char buf[128] = {0};
        buf[0] = 0;
        eff->dispatcher(eff, effGetEffectName, 0, 0, buf, 0.0f);
        _snprintf_s(hs->shm->effectName, sizeof(hs->shm->effectName), _TRUNCATE, "%s", buf);
        buf[0] = 0;
        eff->dispatcher(eff, effGetProductString, 0, 0, buf, 0.0f);
        _snprintf_s(hs->shm->productName, sizeof(hs->shm->productName), _TRUNCATE, "%s", buf);
        buf[0] = 0;
        eff->dispatcher(eff, effGetVendorString, 0, 0, buf, 0.0f);
        _snprintf_s(hs->shm->vendorName, sizeof(hs->shm->vendorName), _TRUNCATE, "%s", buf);
    }
    hs->initializing = false;
    return true;
}

static void unload_vst(HostState* hs) {
    if (hs->effect) {
        hs->effect->dispatcher(hs->effect, effMainsChanged, 0, 0, NULL, 0.0f);
        hs->effect->dispatcher(hs->effect, effClose, 0, 0, NULL, 0.0f);
        hs->effect = NULL;
    }
    if (hs->vstModule) {
        FreeLibrary(hs->vstModule);
        hs->vstModule = NULL;
    }
}

static void handle_command(HostState* hs, uint32_t cmd) {
    VstBridgeShared* shm = hs->shm;
    AEffect* eff = hs->effect;

    switch (cmd) {
    case CMD_OPEN:
    case CMD_INIT: {
        if (shm->sampleRate > 0) hs->sampleRate = shm->sampleRate;
        if (shm->blockSize > 0) hs->blockSize = shm->blockSize;
        if (shm->targetVstPath[0]) _snprintf_s(hs->targetVst, sizeof(hs->targetVst), _TRUNCATE, "%s", shm->targetVstPath);
        shm->resultInt = 0;
        bool ok = load_vst(hs);
        shm->resultInt = ok ? 1 : 0;
        break;
    }
    case CMD_PING:
        shm->resultInt = eff ? 1 : 0;
        break;
    case CMD_SET_SAMPLE_RATE:
        hs->sampleRate = shm->sampleRate;
        if (eff) eff->dispatcher(eff, effSetSampleRate, 0, 0, NULL, (float)hs->sampleRate);
        break;
    case CMD_SET_BLOCK_SIZE:
        hs->blockSize = shm->blockSize;
        if (eff) eff->dispatcher(eff, effSetBlockSize, 0, hs->blockSize, NULL, 0.0f);
        break;
    case CMD_MAINS_CHANGED:
        if (eff) eff->dispatcher(eff, effMainsChanged, 0, shm->mainsState, NULL, 0.0f);
        break;
    case CMD_SET_PARAMETER:
        if (eff) eff->setParameter(eff, shm->paramIndex, shm->paramValue);
        break;
    case CMD_GET_PARAMETER:
        if (eff) shm->resultFloat = eff->getParameter(eff, shm->paramIndex);
        else shm->resultFloat = 0.0f;
        break;
    case CMD_GET_PARAM_NAME:
        if (eff) { shm->paramName[0] = 0; eff->dispatcher(eff, effGetParamName, shm->paramIndex, 0, shm->paramName, 0.0f); }
        break;
    case CMD_GET_PARAM_LABEL:
        if (eff) { shm->paramLabel[0] = 0; eff->dispatcher(eff, effGetParamLabel, shm->paramIndex, 0, shm->paramLabel, 0.0f); }
        break;
    case CMD_GET_PARAM_DISPLAY:
        if (eff) { shm->paramDisplay[0] = 0; eff->dispatcher(eff, effGetParamDisplay, shm->paramIndex, 0, shm->paramDisplay, 0.0f); }
        break;
    case CMD_GET_NUM_PARAMS:
        shm->resultInt = eff ? eff->numParams : 0;
        break;
    case CMD_GET_NUM_PROGRAMS:
        shm->resultInt = eff ? eff->numPrograms : 0;
        break;
    case CMD_SET_PROGRAM:
        if (eff) eff->dispatcher(eff, effSetProgram, 0, shm->curProgram, NULL, 0.0f);
        break;
    case CMD_GET_PROGRAM:
        if (eff) shm->curProgram = (int32_t)eff->dispatcher(eff, effGetProgram, 0, 0, NULL, 0.0f);
        break;
    case CMD_GET_CHUNK: {
        shm->chunkSize = 0;
        if (eff) {
            void* data = NULL;
            int sz = (int)eff->dispatcher(eff, effGetChunk, 0, 0, &data, 0.0f);
            // some plugins return size and write pointer to data
            if (sz > 0 && data) {
                if (sz > VSTBRIDGE_MAX_CHUNK) sz = VSTBRIDGE_MAX_CHUNK;
                memcpy(shm->chunk, data, sz);
                shm->chunkSize = sz;
            } else if (sz > 0 && !data) {
                // unusual; nothing to copy
                shm->chunkSize = 0;
            }
        }
        break;
    }
    case CMD_SET_CHUNK:
        if (eff && shm->chunkSize > 0 && shm->chunkSize <= VSTBRIDGE_MAX_CHUNK) {
            eff->dispatcher(eff, effSetChunk, 0, shm->chunkSize, shm->chunk, 0.0f);
            shm->resultInt = 1;
        } else {
            shm->resultInt = 0;
        }
        break;
    case CMD_PROCESS_REPLACING: {
        int nframes = shm->blockSize;
        if (nframes <= 0) nframes = 0;
        if (nframes > VSTBRIDGE_MAX_FRAMES) nframes = VSTBRIDGE_MAX_FRAMES;
        int nIn = shm->numInputs;
        int nOut = shm->numOutputs;
        if (nIn < 1) nIn = 2;
        if (nOut < 1) nOut = 2;
        if (nIn > VSTBRIDGE_MAX_CHANNELS) nIn = VSTBRIDGE_MAX_CHANNELS;
        if (nOut > VSTBRIDGE_MAX_CHANNELS) nOut = VSTBRIDGE_MAX_CHANNELS;

        if (!eff || nframes == 0) {
            // passthrough
            for (int c = 0; c < nOut && c < VSTBRIDGE_MAX_CHANNELS; c++) {
                memcpy(shm->output[c], shm->input[c], sizeof(float) * nframes);
            }
            break;
        }

        float* inPtrs[VSTBRIDGE_MAX_CHANNELS];
        float* outPtrs[VSTBRIDGE_MAX_CHANNELS];
        // Some plugins expect exactly their declared channel count; be safe.
        int effIn = eff->numInputs; if (effIn < 1) effIn = nIn; if (effIn > VSTBRIDGE_MAX_CHANNELS) effIn = VSTBRIDGE_MAX_CHANNELS;
        int effOut = eff->numOutputs; if (effOut < 1) effOut = nOut; if (effOut > VSTBRIDGE_MAX_CHANNELS) effOut = VSTBRIDGE_MAX_CHANNELS;

        // Ensure output buffers are zeroed
        for (int c = 0; c < VSTBRIDGE_MAX_CHANNELS; c++) {
            inPtrs[c] = shm->input[c];
            outPtrs[c] = shm->output[c];
            if (c >= effOut) continue;
            // zero output
            memset(outPtrs[c], 0, sizeof(float) * nframes);
        }

        if (eff->processReplacing) {
            eff->processReplacing(eff, inPtrs, outPtrs, nframes);
        } else if (eff->process) {
            // old accumulate-style process; zero outputs then call
            eff->process(eff, inPtrs, outPtrs, nframes);
        } else {
            // no processing function, passthrough
            for (int c = 0; c < effOut; c++) memcpy(outPtrs[c], inPtrs[c], sizeof(float) * nframes);
        }

        // If plugin produced mono but we need stereo, duplicate
        if (effOut == 1 && nOut >= 2) {
            memcpy(shm->output[1], shm->output[0], sizeof(float) * nframes);
        }
        break;
    }
    case CMD_CLOSE:
        unload_vst(hs);
        break;
    case CMD_SHUTDOWN:
        hs->shm->shutdown = 1;
        break;
    default:
        break;
    }
}

static bool open_ipc(HostState* hs) {
    auto try_open = [&](const char* prefix) -> bool {
        char mn[256], rn[256], rsn[256], hn[256];
        _snprintf_s(mn, sizeof(mn), _TRUNCATE, "%sVSTBridgeMap_%s", prefix, hs->instanceName);
        _snprintf_s(rn, sizeof(rn), _TRUNCATE, "%sVSTBridge_%s_Request", prefix, hs->instanceName);
        _snprintf_s(rsn, sizeof(rsn), _TRUNCATE, "%sVSTBridge_%s_Response", prefix, hs->instanceName);
        _snprintf_s(hn, sizeof(hn), _TRUNCATE, "%sVSTBridge_%s_HostReady", prefix, hs->instanceName);

        hs->hMap = OpenFileMappingA(FILE_MAP_ALL_ACCESS, FALSE, mn);
        if (!hs->hMap) {
            // maybe proxy hasn't created it yet; create
            hs->hMap = CreateFileMappingA(INVALID_HANDLE_VALUE, NULL, PAGE_READWRITE, 0, (DWORD)sizeof(VstBridgeShared), mn);
        }
        if (!hs->hMap) return false;
        bool existed = (GetLastError() == ERROR_ALREADY_EXISTS);
        hs->shm = (VstBridgeShared*)MapViewOfFile(hs->hMap, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(VstBridgeShared));
        if (!hs->shm) return false;
        if (!existed) {
            memset(hs->shm, 0, sizeof(VstBridgeShared));
            hs->shm->magic = VSTBRIDGE_MAGIC;
            hs->shm->version = VSTBRIDGE_VERSION;
        }
        hs->hReq = CreateEventA(NULL, FALSE, FALSE, rn);
        hs->hResp = CreateEventA(NULL, FALSE, FALSE, rsn);
        hs->hHostReady = CreateEventA(NULL, TRUE, FALSE, hn);
        if (!hs->hReq || !hs->hResp || !hs->hHostReady) return false;
        log_line("IPC opened with prefix %s", prefix);
        return true;
    };

    if (try_open("Global\\")) return true;
    log_line("Global failed err=%lu, trying Local", GetLastError());
    return try_open("Local\\");
}

static void parse_args(HostState* hs, int argc, char** argv) {
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--instance") == 0 && i + 1 < argc) {
            _snprintf_s(hs->instanceName, sizeof(hs->instanceName), _TRUNCATE, "%s", argv[++i]);
        } else if (strcmp(argv[i], "--target") == 0 && i + 1 < argc) {
            _snprintf_s(hs->targetVst, sizeof(hs->targetVst), _TRUNCATE, "%s", argv[++i]);
        } else if (strcmp(argv[i], "--sr") == 0 && i + 1 < argc) {
            hs->sampleRate = atoi(argv[++i]);
        } else if (strcmp(argv[i], "--bs") == 0 && i + 1 < argc) {
            hs->blockSize = atoi(argv[++i]);
        }
    }
}

int main(int argc, char** argv) {
    HostState hs;
    memset(&hs, 0, sizeof(hs));
    g_hostState = &hs;
    _snprintf_s(hs.instanceName, sizeof(hs.instanceName), _TRUNCATE, "basiQ");
    hs.sampleRate = 48000;
    hs.blockSize = 512;
    parse_args(&hs, argc, argv);

    log_line("Host starting. build_id=%s instance=%s target=%s",
             kBuildId, hs.instanceName, hs.targetVst);

    if (!open_ipc(&hs)) {
        log_line("Failed to open IPC: err=%lu", GetLastError());
        return 1;
    }

    // If target was passed on command line, store it in shm for convenience
    if (hs.targetVst[0] && hs.shm) {
        _snprintf_s(hs.shm->targetVstPath, sizeof(hs.shm->targetVstPath), _TRUNCATE, "%s", hs.targetVst);
    } else if (hs.shm && hs.shm->targetVstPath[0]) {
        _snprintf_s(hs.targetVst, sizeof(hs.targetVst), _TRUNCATE, "%s", hs.shm->targetVstPath);
    }

    if (!hs.targetVst[0]) {
        log_line("Host startup aborted: no target VST path; host not ready.");
        ResetEvent(hs.hHostReady);
        return 1;
    }

    if (!load_vst(&hs)) {
        ResetEvent(hs.hHostReady);
        log_line("Host startup aborted: VST initialization failed; host not ready.");
        return 1;
    }

    // Signal ready
    SetEvent(hs.hHostReady);
    if (hs.shm) hs.shm->host_alive = 1;
    log_line("Host ready.");

    // Main loop
    DWORD lastHeartbeat = GetTickCount();
    bool running = true;
    int exitCode = 0;
    while (running) {
        DWORD w = WaitForSingleObject(hs.hReq, 1000);
        if (w == WAIT_OBJECT_0) {
            uint32_t cmd = hs.shm ? hs.shm->command : CMD_NONE;
            if (cmd == CMD_SHUTDOWN) {
                log_line("Shutdown requested");
                handle_command(&hs, cmd);
                if (hs.shm) { hs.shm->status = ST_RESPONSE; }
                SetEvent(hs.hResp);
                running = false;
                break;
            }
            __try {
                handle_command(&hs, cmd);
                if (hs.shm) hs.shm->status = ST_RESPONSE;
            } __except(EXCEPTION_EXECUTE_HANDLER) {
                log_line("Exception while handling command %u", (unsigned)cmd);
                if (hs.shm) hs.shm->status = ST_ERROR;
            }
            if (cmd == CMD_INIT && (!hs.shm || hs.shm->resultInt != 1)) {
                log_line("Plugin initialization failed; resetting HostReady and exiting.");
                ResetEvent(hs.hHostReady);
                if (hs.shm) hs.shm->status = ST_ERROR;
                SetEvent(hs.hResp);
                exitCode = 1;
                running = false;
                break;
            }
            SetEvent(hs.hResp);
        } else if (w == WAIT_TIMEOUT) {
            // heartbeat / idle
            if (hs.shm) {
                hs.shm->host_alive++;
                if (hs.shm->shutdown) { running = false; break; }
            }
        } else {
            // error
            log_line("WaitForSingleObject error %lu", GetLastError());
            Sleep(10);
        }

        // periodic heartbeat
        DWORD now = GetTickCount();
        if (now - lastHeartbeat > 2000) {
            lastHeartbeat = now;
            if (hs.shm) hs.shm->host_alive++;
        }
    }

    log_line("Host exiting");
    ResetEvent(hs.hHostReady);
    unload_vst(&hs);
    if (hs.shm) { UnmapViewOfFile(hs.shm); hs.shm = NULL; }
    if (hs.hReq) CloseHandle(hs.hReq);
    if (hs.hResp) CloseHandle(hs.hResp);
    if (hs.hHostReady) CloseHandle(hs.hHostReady);
    if (hs.hMap) CloseHandle(hs.hMap);
    return exitCode;
}
