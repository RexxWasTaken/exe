#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <stdio.h>
#include <string.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdlib.h>
#include "vst2_min.h"
#include "bridge_protocol.h"

#pragma comment(lib, "user32.lib")
#pragma comment(lib, "kernel32.lib")

static void log_line(const char* fmt, ...) {
    char path[MAX_PATH];
    GetTempPathA(MAX_PATH, path);
    char file[MAX_PATH];
    _snprintf_s(file, MAX_PATH, _TRUNCATE, "%sVSTBridgeProxy.log", path);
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

struct ProxyState {
    AEffect effect;
    audioMasterCallback hostCb;

    // IPC
    HANDLE hMap;
    HANDLE hReq;
    HANDLE hResp;
    HANDLE hHostReady;
    VstBridgeShared* shm;
    HANDLE hostProcess;

    char instanceName[128];
    char targetVst[VSTBRIDGE_NAME_LEN];
    char hostExePath[MAX_PATH];
    char iniPath[MAX_PATH];

    bool connected;
    bool hostStartedByUs;
    uint32_t lastSeq;
    CRITICAL_SECTION cs;
};

static void get_module_dir(HMODULE mod, char* out, size_t outsz) {
    char path[MAX_PATH] = {0};
    GetModuleFileNameA(mod, path, MAX_PATH);
    char* slash = strrchr(path, '\\');
    if (slash) *(slash + 1) = 0;
    _snprintf_s(out, outsz, _TRUNCATE, "%s", path);
}

static void trim(char* s) {
    if (!s) return;
    char* p = s;
    while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') p++;
    if (p != s) memmove(s, p, strlen(p) + 1);
    size_t n = strlen(s);
    while (n > 0 && (s[n-1] == ' ' || s[n-1] == '\t' || s[n-1] == '\r' || s[n-1] == '\n')) { s[n-1] = 0; n--; }
}

static void ini_get(const char* ini, const char* section, const char* key, const char* def, char* out, size_t outsz) {
    GetPrivateProfileStringA(section, key, def, out, (DWORD)outsz, ini);
    trim(out);
}

static HMODULE g_selfModule = NULL;

static void default_paths(ProxyState* st) {
    // defaults
    _snprintf_s(st->instanceName, sizeof(st->instanceName), _TRUNCATE, "basiQ");
    _snprintf_s(st->targetVst, sizeof(st->targetVst), _TRUNCATE, "C:\\Program Files\\EqualizerAPO\\VSTPlugins\\basiQ.dll");
    _snprintf_s(st->hostExePath, MAX_PATH, _TRUNCATE, "C:\\VSTBridge\\VstBridgeHost_x64.exe");

    char moddir[MAX_PATH] = {0};
    get_module_dir(g_selfModule, moddir, sizeof(moddir));

    // Prefer ini named after the DLL (allows multiple proxy copies), then bridge.ini next to DLL, then C:\VSTBridge\bridge.ini
    char dllpath[MAX_PATH] = {0};
    GetModuleFileNameA(g_selfModule, dllpath, MAX_PATH);
    char iniByName[MAX_PATH] = {0};
    _snprintf_s(iniByName, MAX_PATH, _TRUNCATE, "%s", dllpath);
    char* dot = strrchr(iniByName, '.');
    if (dot) { _snprintf_s(dot, (size_t)(MAX_PATH - (dot - iniByName)), _TRUNCATE, ".ini"); }

    char ini1[MAX_PATH]; _snprintf_s(ini1, MAX_PATH, _TRUNCATE, "%sbridge.ini", moddir);
    char ini2[MAX_PATH]; _snprintf_s(ini2, MAX_PATH, _TRUNCATE, "C:\\VSTBridge\\bridge.ini");
    const char* use = ini2;
    if (GetFileAttributesA(iniByName) != INVALID_FILE_ATTRIBUTES) use = iniByName;
    else if (GetFileAttributesA(ini1) != INVALID_FILE_ATTRIBUTES) use = ini1;
    else if (GetFileAttributesA(ini2) != INVALID_FILE_ATTRIBUTES) use = ini2;
    else use = iniByName;

    _snprintf_s(st->iniPath, MAX_PATH, _TRUNCATE, "%s", use);

    char tmp[VSTBRIDGE_NAME_LEN];
    ini_get(use, "Bridge", "InstanceName", st->instanceName, tmp, sizeof(tmp));
    if (tmp[0]) _snprintf_s(st->instanceName, sizeof(st->instanceName), _TRUNCATE, "%s", tmp);
    ini_get(use, "Bridge", "TargetVst", st->targetVst, tmp, sizeof(tmp));
    if (tmp[0]) _snprintf_s(st->targetVst, sizeof(st->targetVst), _TRUNCATE, "%s", tmp);
    ini_get(use, "Bridge", "HostExe", st->hostExePath, tmp, sizeof(tmp));
    if (tmp[0]) _snprintf_s(st->hostExePath, MAX_PATH, _TRUNCATE, "%s", tmp);
}

static bool create_or_open_ipc(ProxyState* st) {
    char mapName[256], reqName[256], respName[256], readyName[256];
    vstbridge_map_name(st->instanceName, mapName, sizeof(mapName));
    vstbridge_event_names(st->instanceName, reqName, sizeof(reqName), respName, sizeof(respName), readyName, sizeof(readyName));

    // Try Global, then Local
    auto try_open = [&](const char* prefixGlobal) -> bool {
        char mn[256], rn[256], rsn[256], hn[256];
        _snprintf_s(mn, sizeof(mn), _TRUNCATE, "%sVSTBridgeMap_%s", prefixGlobal, st->instanceName);
        _snprintf_s(rn, sizeof(rn), _TRUNCATE, "%sVSTBridge_%s_Request", prefixGlobal, st->instanceName);
        _snprintf_s(rsn, sizeof(rsn), _TRUNCATE, "%sVSTBridge_%s_Response", prefixGlobal, st->instanceName);
        _snprintf_s(hn, sizeof(hn), _TRUNCATE, "%sVSTBridge_%s_HostReady", prefixGlobal, st->instanceName);

        st->hMap = CreateFileMappingA(INVALID_HANDLE_VALUE, NULL, PAGE_READWRITE, 0, (DWORD)sizeof(VstBridgeShared), mn);
        if (!st->hMap) return false;
        bool existed = (GetLastError() == ERROR_ALREADY_EXISTS);
        st->shm = (VstBridgeShared*)MapViewOfFile(st->hMap, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(VstBridgeShared));
        if (!st->shm) { CloseHandle(st->hMap); st->hMap = NULL; return false; }
        if (!existed) {
            memset(st->shm, 0, sizeof(VstBridgeShared));
            st->shm->magic = VSTBRIDGE_MAGIC;
            st->shm->version = VSTBRIDGE_VERSION;
        }
        // manual-reset events? no, auto-reset is fine for request/response. hostReady manual.
        st->hReq = CreateEventA(NULL, FALSE, FALSE, rn);
        st->hResp = CreateEventA(NULL, FALSE, FALSE, rsn);
        st->hHostReady = CreateEventA(NULL, TRUE, FALSE, hn);
        if (!st->hReq || !st->hResp || !st->hHostReady) return false;
        log_line("IPC created/opened with prefix %s (existed=%d)", prefixGlobal, (int)existed);
        return true;
    };

    if (try_open("Global\\")) return true;
    log_line("Global namespace failed (err=%lu), trying Local\\", GetLastError());
    // cleanup partial
    if (st->shm) { UnmapViewOfFile(st->shm); st->shm=NULL; }
    if (st->hMap) { CloseHandle(st->hMap); st->hMap=NULL; }
    if (st->hReq) { CloseHandle(st->hReq); st->hReq=NULL; }
    if (st->hResp){ CloseHandle(st->hResp); st->hResp=NULL; }
    if (st->hHostReady){ CloseHandle(st->hHostReady); st->hHostReady=NULL; }
    return try_open("Local\\");
}

static bool host_alive_check(ProxyState* st) {
    if (!st->hHostReady) return false;
    // HostReady event is manual-reset and set by host while running.
    DWORD r = WaitForSingleObject(st->hHostReady, 0);
    return (r == WAIT_OBJECT_0);
}

static bool start_host(ProxyState* st) {
    if (host_alive_check(st)) return true;

    char cmd[1024];
    _snprintf_s(cmd, sizeof(cmd), _TRUNCATE, "\"%s\" --instance \"%s\" --target \"%s\"",
                st->hostExePath, st->instanceName, st->targetVst);

    STARTUPINFOA si; ZeroMemory(&si, sizeof(si)); si.cb = sizeof(si);
    PROCESS_INFORMATION pi; ZeroMemory(&pi, sizeof(pi));

    // Create the host. No window.
    BOOL ok = CreateProcessA(
        st->hostExePath,
        cmd,
        NULL, NULL, FALSE,
        CREATE_NO_WINDOW | NORMAL_PRIORITY_CLASS,
        NULL,
        "C:\\VSTBridge\\",
        &si, &pi);
    if (!ok) {
        log_line("CreateProcess failed for '%s' err=%lu", st->hostExePath, GetLastError());
        // try without explicit app name
        char cmd2[1024];
        _snprintf_s(cmd2, sizeof(cmd2), _TRUNCATE, "\"%s\" --instance \"%s\" --target \"%s\"",
                    st->hostExePath, st->instanceName, st->targetVst);
        ok = CreateProcessA(NULL, cmd2, NULL, NULL, FALSE, CREATE_NO_WINDOW | NORMAL_PRIORITY_CLASS,
                            NULL, "C:\\VSTBridge\\", &si, &pi);
    }
    if (!ok) {
        log_line("CreateProcess fallback failed err=%lu", GetLastError());
        return false;
    }
    CloseHandle(pi.hThread);
    st->hostProcess = pi.hProcess;
    st->hostStartedByUs = true;
    log_line("Host started pid=%lu", pi.dwProcessId);

    // Wait for host to be ready
    DWORD w = WaitForSingleObject(st->hHostReady, 10000);
    if (w != WAIT_OBJECT_0) {
        log_line("Host not ready after 10s (wait=%lu err=%lu)", w, GetLastError());
        return false;
    }
    log_line("Host ready signal received");
    return true;
}

static bool ensure_connected(ProxyState* st) {
    if (st->connected && host_alive_check(st)) return true;
    if (!st->shm) {
        if (!create_or_open_ipc(st)) return false;
    }
    if (!host_alive_check(st)) {
        if (!start_host(st)) return false;
    }
    st->connected = true;
    return true;
}

static int send_command(ProxyState* st, VstBridgeCommand cmd, DWORD timeoutMs) {
    if (!st->shm) return -1;
    if (!ensure_connected(st)) return -2;

    EnterCriticalSection(&st->cs);
    st->shm->command = (uint32_t)cmd;
    st->shm->status = ST_REQUEST;
    st->shm->seq = st->shm->seq + 1;
    uint32_t seq = st->shm->seq;
    ResetEvent(st->hResp);
    SetEvent(st->hReq);

    DWORD w = WaitForSingleObject(st->hResp, timeoutMs);
    if (w != WAIT_OBJECT_0) {
        // timeout or error
        st->connected = false; // force recheck
        LeaveCriticalSection(&st->cs);
        log_line("Command %u timeout (wait=%lu err=%lu)", (unsigned)cmd, w, GetLastError());
        return -3;
    }
    // response received
    int res = (st->shm->status == ST_RESPONSE) ? 0 : -4;
    LeaveCriticalSection(&st->cs);
    return res;
}

// ---------- VST2 callbacks ----------

static intptr_t VSTCALLBACK dispatcher(AEffect* effect, int32_t opcode, int32_t index,
                                       intptr_t value, void* ptr, float opt);

static void VSTCALLBACK processReplacing(AEffect* effect, float** inputs, float** outputs, int32_t sampleFrames) {
    ProxyState* st = (ProxyState*)effect->object;
    if (!st) return;
    if (sampleFrames <= 0) return;
    if (sampleFrames > VSTBRIDGE_MAX_FRAMES) sampleFrames = VSTBRIDGE_MAX_FRAMES;

    // Passthrough default: copy input to output
    int nch = (effect->numInputs < effect->numOutputs) ? effect->numInputs : effect->numOutputs;
    if (nch < 1) nch = 1;
    if (nch > VSTBRIDGE_MAX_CHANNELS) nch = VSTBRIDGE_MAX_CHANNELS;

    if (!st->shm || !ensure_connected(st)) {
        for (int c = 0; c < effect->numOutputs; c++) {
            float* out = outputs[c];
            float* in = (c < effect->numInputs) ? inputs[c] : NULL;
            if (!out) continue;
            if (in) memcpy(out, in, sizeof(float) * sampleFrames);
            else memset(out, 0, sizeof(float) * sampleFrames);
        }
        return;
    }

    // Copy inputs to shared memory
    st->shm->blockSize = sampleFrames;
    st->shm->numInputs = effect->numInputs;
    st->shm->numOutputs = effect->numOutputs;
    for (int c = 0; c < VSTBRIDGE_MAX_CHANNELS; c++) {
        if (c < effect->numInputs && inputs[c]) {
            memcpy(st->shm->input[c], inputs[c], sizeof(float) * sampleFrames);
        } else {
            memset(st->shm->input[c], 0, sizeof(float) * sampleFrames);
        }
    }

    int rc = send_command(st, CMD_PROCESS_REPLACING, 100); // 100ms timeout
    if (rc != 0) {
        // passthrough on failure
        for (int c = 0; c < effect->numOutputs; c++) {
            float* out = outputs[c];
            float* in = (c < effect->numInputs) ? inputs[c] : NULL;
            if (!out) continue;
            if (in) memcpy(out, in, sizeof(float) * sampleFrames);
            else memset(out, 0, sizeof(float) * sampleFrames);
        }
        return;
    }

    // Copy outputs back
    for (int c = 0; c < effect->numOutputs; c++) {
        float* out = outputs[c];
        if (!out) continue;
        if (c < VSTBRIDGE_MAX_CHANNELS) {
            memcpy(out, st->shm->output[c], sizeof(float) * sampleFrames);
        } else {
            float* in = (c < effect->numInputs) ? inputs[c] : NULL;
            if (in) memcpy(out, in, sizeof(float) * sampleFrames);
            else memset(out, 0, sizeof(float) * sampleFrames);
        }
    }
}

static void VSTCALLBACK processDummy(AEffect*, float**, float**, int32_t) { /* not used */ }

static void VSTCALLBACK setParameter(AEffect* effect, int32_t index, float parameter) {
    ProxyState* st = (ProxyState*)effect->object;
    if (!st || !st->shm) return;
    st->shm->paramIndex = index;
    st->shm->paramValue = parameter;
    send_command(st, CMD_SET_PARAMETER, 1000);
}

static float VSTCALLBACK getParameter(AEffect* effect, int32_t index) {
    ProxyState* st = (ProxyState*)effect->object;
    if (!st || !st->shm) return 0.0f;
    st->shm->paramIndex = index;
    if (send_command(st, CMD_GET_PARAMETER, 1000) == 0) return st->shm->resultFloat;
    return 0.0f;
}

static intptr_t VSTCALLBACK dispatcher(AEffect* effect, int32_t opcode, int32_t index,
                                       intptr_t value, void* ptr, float opt) {
    ProxyState* st = (ProxyState*)effect->object;
    if (!st) return 0;

    switch (opcode) {
    case effOpen:
        log_line("effOpen");
        default_paths(st);
        log_line("ini=%s instance=%s target=%s host=%s", st->iniPath, st->instanceName, st->targetVst, st->hostExePath);
        if (ensure_connected(st)) {
            // send init/open
            st->shm->sampleRate = (int32_t)44100;
            st->shm->blockSize = 512;
            _snprintf_s(st->shm->targetVstPath, sizeof(st->shm->targetVstPath), _TRUNCATE, "%s", st->targetVst);
            send_command(st, CMD_OPEN, 5000);
            // sync basic info back
            if (st->shm->numParams > 0) effect->numParams = st->shm->numParams;
            if (st->shm->numPrograms > 0) effect->numPrograms = st->shm->numPrograms;
            if (st->shm->uniqueId != 0) effect->uniqueID = st->shm->uniqueId;
            if (st->shm->vstVersion != 0) effect->version = st->shm->vstVersion;
        } else {
            log_line("Host not connected on open; running in passthrough mode");
        }
        return 0;

    case effClose:
        log_line("effClose");
        if (st->shm && st->connected) {
            send_command(st, CMD_CLOSE, 2000);
            // don't shutdown host by default; it can serve future opens
        }
        // cleanup
        if (st->shm) { UnmapViewOfFile(st->shm); st->shm = NULL; }
        if (st->hReq) { CloseHandle(st->hReq); st->hReq = NULL; }
        if (st->hResp){ CloseHandle(st->hResp); st->hResp = NULL; }
        if (st->hHostReady){ CloseHandle(st->hHostReady); st->hHostReady = NULL; }
        if (st->hMap) { CloseHandle(st->hMap); st->hMap = NULL; }
        if (st->hostProcess) { CloseHandle(st->hostProcess); st->hostProcess = NULL; }
        DeleteCriticalSection(&st->cs);
        // delete effect
        // we were allocated with new
        {
            ProxyState* tmp = st;
            // can't use effect after this
            // operator delete
            // but we are in C++ runtime context; safe
            // Zero out to be safe
            // free below
            // Note: dispatcher may be called in weird contexts; be conservative.
        }
        // Self-delete: E-APO called effClose, we can free
        // but we must not return a value that matters
        // delete st;
        // We'll leak on close in worst case? No, better free.
        // Use GlobalFree-like approach: delete via heap
        // We'll store a flag and delete after.
        // For simplicity:
        // delete st; (done by caller pattern not existing) - do it.
        // But we need to be careful.
        delete st;
        return 0;

    case effSetProgram:
        if (st->shm) { st->shm->curProgram = (int32_t)value; send_command(st, CMD_SET_PROGRAM, 1000); }
        return 0;
    case effGetProgram:
        if (st->shm) { send_command(st, CMD_GET_PROGRAM, 1000); return st->shm->curProgram; }
        return 0;

    case effGetParamLabel:
        if (st->shm && ptr) { st->shm->paramIndex = index; if (send_command(st, CMD_GET_PARAM_LABEL, 1000)==0) { vst_strncpy((char*)ptr, st->shm->paramLabel, 64); return 1; } }
        return 0;
    case effGetParamDisplay:
        if (st->shm && ptr) { st->shm->paramIndex = index; if (send_command(st, CMD_GET_PARAM_DISPLAY, 1000)==0) { vst_strncpy((char*)ptr, st->shm->paramDisplay, 64); return 1; } }
        return 0;
    case effGetParamName:
        if (st->shm && ptr) { st->shm->paramIndex = index; if (send_command(st, CMD_GET_PARAM_NAME, 1000)==0) { vst_strncpy((char*)ptr, st->shm->paramName, 64); return 1; } }
        if (ptr) vst_strncpy((char*)ptr, "Param", 64);
        return 0;

    case effSetSampleRate:
        if (st->shm) { st->shm->sampleRate = (int32_t)opt; send_command(st, CMD_SET_SAMPLE_RATE, 2000); }
        return 0;
    case effSetBlockSize:
        if (st->shm) { st->shm->blockSize = (int32_t)value; send_command(st, CMD_SET_BLOCK_SIZE, 2000); }
        return 0;
    case effMainsChanged:
        if (st->shm) { st->shm->mainsState = (int32_t)value; send_command(st, CMD_MAINS_CHANGED, 5000); }
        return 0;

    case effGetEffectName:
        if (ptr) {
            if (st->shm && st->connected) { send_command(st, CMD_PING, 1000); vst_strncpy((char*)ptr, st->shm->effectName[0] ? st->shm->effectName : "VSTBridge", 64); }
            else vst_strncpy((char*)ptr, "VSTBridge Proxy", 64);
            return 1;
        }
        return 0;
    case effGetVendorString:
        if (ptr) { vst_strncpy((char*)ptr, "PocketNT VSTBridge", 64); return 1; }
        return 0;
    case effGetProductString:
        if (ptr) { vst_strncpy((char*)ptr, "VSTBridge x64->ARM64", 64); return 1; }
        return 0;
    case effGetVendorVersion:
        return 1000; // 1.0.0.0

    case effGetVstVersion:
        return 2400;

    case effCanDo:
        if (ptr) {
            const char* s = (const char*)ptr;
            if (strcmp(s, "receiveVstEvents") == 0) return 0;
            if (strcmp(s, "receiveVstMidiEvent") == 0) return 0;
            if (strcmp(s, "midiProgramNames") == 0) return 0;
            // We support plain replacing
            return 0;
        }
        return 0;

    case effGetChunk: {
        if (!st->shm || !ptr) return 0;
        if (send_command(st, CMD_GET_CHUNK, 5000) != 0) return 0;
        int sz = st->shm->chunkSize;
        if (sz <= 0 || sz > VSTBRIDGE_MAX_CHUNK) return 0;
        // We need to return a pointer that remains valid until next call.
        // Store a static-ish buffer in proxy state.
        // For simplicity, allocate a copy.
        static thread_local uint8_t* chunkBuf = NULL;
        static thread_local int chunkBufSize = 0;
        if (chunkBufSize < sz) {
            if (chunkBuf) free(chunkBuf);
            chunkBuf = (uint8_t*)malloc(sz);
            chunkBufSize = sz;
        }
        if (!chunkBuf) return 0;
        memcpy(chunkBuf, st->shm->chunk, sz);
        *(void**)ptr = chunkBuf;
        return sz;
    }
    case effSetChunk:
        if (!st->shm || !ptr || value <= 0) return 0;
        {
            int sz = (int)value;
            if (sz > VSTBRIDGE_MAX_CHUNK) sz = VSTBRIDGE_MAX_CHUNK;
            memcpy(st->shm->chunk, ptr, sz);
            st->shm->chunkSize = sz;
            return send_command(st, CMD_SET_CHUNK, 5000) == 0 ? 1 : 0;
        }

    case effGetTailSize:
        return 0;

    default:
        break;
    }
    return 0;
}

extern "C" {

__declspec(dllexport) AEffect* VSTPluginMain(audioMasterCallback audioMaster) {
    // Some hosts call with null; E-APO provides one.
    ProxyState* st = new ProxyState();
    memset(st, 0, sizeof(ProxyState));
    st->hostCb = audioMaster;
    InitializeCriticalSection(&st->cs);

    AEffect* e = &st->effect;
    e->magic = kEffectMagic;
    e->dispatcher = dispatcher;
    e->process = processDummy;
    e->setParameter = setParameter;
    e->getParameter = getParameter;
    e->numPrograms = 0;
    e->numParams = 0;
    e->numInputs = 2;
    e->numOutputs = 2;
    e->flags = effFlagsCanReplacing;
    e->resvd1 = 0;
    e->resvd2 = 0;
    e->initialDelay = 0;
    e->object = st;
    e->user = NULL;
    e->uniqueID = 0x56534250; // 'VSBP'
    e->version = 1000;
    e->processReplacing = processReplacing;

    log_line("VSTPluginMain called, proxy created");
    return e;
}

// Note: do NOT define a function named 'main' here.
// MSVC treats 'main' as the program entry point (C3874).
// We export 'main' as an alias to VSTPluginMain via proxy.def for VST2 host compatibility.

} // extern C

BOOL WINAPI DllMain(HINSTANCE hinst, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        g_selfModule = (HMODULE)hinst;
        DisableThreadLibraryCalls(hinst);
    }
    return TRUE;
}
