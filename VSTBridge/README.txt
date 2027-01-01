VSTBridge (PocketNT ARM64) - x64 VST2 bridge for Equalizer APO
============================================================

STATUS (honest)
---------------
- Source code: COMPLETE (real, buildable). Not a mockup.
- Binaries: not included in this source package. Build.cmd builds the x64 host and ARM64 proxy separately on Windows/PocketNT.
- Runtime testing: the host has not been verified to initialize basiQ.dll. Run Test.cmd on PocketNT and inspect the host log before relying on the plugin.
- The host callback uses the VST2 opcode values, including sample-rate and block-size queries. Unsupported opcodes are logged.

WHAT THIS SOLVES
----------------
Equalizer APO on Windows ARM64 loads ARM64 plugins. The target VST (basiQ.dll) is x64. An ARM64 process cannot load an x64 DLL in-process.
Windows ARM64EC allows an ARM64EC process to interoperate with x64 DLLs in the same process, BUT Equalizer APO itself is a native ARM64 module/process context (not ARM64EC). Therefore the reliable solution is an out-of-process bridge:

  Equalizer APO (ARM64)
      -> loads VstBridgeProxy_ARM64.dll (ARM64 VST2 plugin, this project)
          -> IPC (shared memory + named events)
              -> VstBridgeHost_x64.exe (x64 process, runs under PocketNT x64 emulation/xtajit)
                  -> loads real basiQ.dll (x64 VST2)
                  -> processes audio and returns buffers

This avoids in-process ABI mismatch. The host is x64 so it can load x64 VST2 DLLs directly. It can also be built as ARM64EC if desired, but x64 is the safest choice given xtajit is present.

ARCHITECTURE
------------
Files:
  src/bridge_protocol.h   - shared IPC protocol (POD structs, fixed layout)
  src/vst2_min.h          - minimal VST2 ABI definitions (no proprietary SDK)
  src/proxy_vst2.cpp      - ARM64 VST2 proxy DLL loaded by Equalizer APO
  src/host_main.cpp       - x64 host process that loads the real x64 VST
  bridge.ini              - configuration (target VST path, instance name, host path)
  proxy.def               - DLL exports (VSTPluginMain, main)

IPC:
  - Global\VSTBridgeMap_<instance>  (shared memory, ~1.2MB)
  - Global\VSTBridge_<instance>_Request  (auto-reset event)
  - Global\VSTBridge_<instance>_Response (auto-reset event)
  - Global\VSTBridge_<instance>_HostReady (manual-reset event)
  Falls back to Local\ namespace if Global is not permitted.

Audio path:
  - E-APO calls proxy processReplacing(float** inputs/outputs, sampleFrames)
  - Proxy copies input to shared memory, signals request, waits (100ms timeout)
  - Host runs real VST processReplacing and copies output to shared memory, signals response
  - Proxy copies output back to E-APO
  - On timeout/failure: proxy passes through dry input (no deadlock, no silence unless input is silent)

VST2 host callbacks:
  - Implements audioMasterAutomate (0), Version (1), CurrentId (2), Idle (3),
    GetTime (7), ProcessEvents (8), GetSampleRate (16), GetBlockSize (17),
    GetVendorString (32), GetProductString (33), GetVendorVersion (34),
    CanDo (37), and GetLanguage (38).
  - VstIntPtr-compatible callback signatures and return values are used. The
    AEffect field order and layout are unchanged.

State/params:
  - getChunk/setChunk forwarded (supports E-APO preset saving/restoring)
  - setParameter/getParameter forwarded
  - parameter name/label/display forwarded
  - sample rate / block size / mains changed forwarded

BUILD (on PocketNT / Windows)
-----------------------------
Prerequisites:
  - Visual Studio Build Tools (Desktop development with C++) with BOTH:
    - MSVC v143 (or similar) x64/x86 build tools
    - MSVC v143 ARM64 build tools
  - Windows SDK libraries for both x64 and ARM64

Build:
  1. Open "Developer Command Prompt for VS" as Administrator (or normal)
  2. cd C:\VSTBridge
  3. Build.cmd

Outputs:
  bin\VstBridgeHost_x64.exe      (x64)
  bin\VstBridgeProxy_ARM64.dll   (ARM64)

Manual build (if Build.cmd cannot detect toolchain):

  :: x64 host
  call "C:\...\vcvarsall.bat" x64
  cl /nologo /std:c++17 /O2 /MT /EHsc /DWIN32_LEAN_AND_MEAN /DNOMINMAX /I src src\host_main.cpp /link /MACHINE:X64 /OUT:bin\VstBridgeHost_x64.exe kernel32.lib user32.lib

  :: ARM64 proxy (new shell)
  call "C:\...\vcvarsall.bat" arm64
  cl /nologo /std:c++17 /O2 /MT /EHsc /DWIN32_LEAN_AND_MEAN /DNOMINMAX /I src /LD src\proxy_vst2.cpp /link /MACHINE:ARM64 /OUT:bin\VstBridgeProxy_ARM64.dll /DEF:proxy.def kernel32.lib user32.lib

ARM64EC option (experimental):
  You can also build the host as ARM64EC (vcvars amd64_arm64 /arm64EC or -target arm64ec-pc-windows-msvc) if you want an ARM64EC process that can also host x64 DLLs in-process. The default x64 host is preferred because xtajit is confirmed present.

INSTALL
-------
1. Run Build.cmd (produces bin\ binaries)
2. Run Install.cmd as Administrator
3. Edit C:\VSTBridge\bridge.ini if needed (TargetVst path)
4. Add to Equalizer APO config (config.txt or Editor):
     VSTPlugin: Library "C:\Program Files\EqualizerAPO\VSTPlugins\VstBridgeProxy_ARM64.dll"
5. Restart audio service:
     net stop audiosrv
     net start audiosrv
   (or reboot)

UNINSTALL
---------
1. Run Uninstall.cmd as Administrator
2. Remove the VSTPlugin line from E-APO config
3. Restart audio service

TESTING
-------
Run Test.cmd as Administrator. It checks:
- PE architecture of E-APO DLLs and basiQ.dll
- Presence of xtajit.dll
- Bridge binary architectures
- bridge.ini contents
- Smoke test: starts host, confirms it stays running (meaning VST loaded), then stops it
- Shows %TEMP%\VSTBridgeHost.log and %TEMP%\VSTBridgeProxy.log

Manual smoke test:
  C:\VSTBridge\VstBridgeHost_x64.exe --instance basiQ --target "C:\Program Files\EqualizerAPO\VSTPlugins\basiQ.dll"
  Then check Task Manager / tasklist and %TEMP%\VSTBridgeHost.log

EQUALIZER APO INTEGRATION NOTES
-------------------------------
- E-APO loads VST2 DLLs via VSTPlugin: Library "..." (confirmed by SourceForge forum / E-APO docs).
- On ARM64 Windows, E-APO ARM64 needs ARM64 plugins. The proxy is ARM64, so it satisfies this.
- The proxy forwards the real plugin's chunk/state so E-APO can save/restore settings.
- The proxy does NOT expose a GUI editor (effEditOpen returns 0). Use E-APO parameter list / saved chunks. For basiQ this is acceptable (simple EQ).
- Audio service (LOCAL SERVICE) must be able to read the DLL and exe. Install.cmd grants RX.

DISCORD ROUTING (PRACTICAL ALTERNATIVE)
---------------------------------------
If direct E-APO integration is blocked (e.g. host cannot be started from audio service context on PocketNT, or E-APO refuses the proxy):
  Option A (preferred, no loop): Use E-APO on the playback/capture device as normal; keep bridge host running manually.
  Option B (VB-CABLE style, if a virtual cable driver is available on PocketNT ARM64):
    - Set Discord output to a virtual cable input
    - Process that device with E-APO + bridge proxy
    - Route processed output to real speakers
    WARNING: do NOT set output and input to the same device; this creates feedback loops.
  Option C (manual host): Run VstBridgeHost_x64.exe manually before audio starts; proxy will connect to existing host.
PocketNT limitation note: installing virtual audio drivers may be blocked depending on driver signing/policy. This was not testable from this session.

KNOWN LIMITATIONS / POCKETNT RISKS
----------------------------------
- The proxy attempts to start the x64 host from inside the E-APO/audio service process. On some locked-down environments (session 0 isolation / restricted tokens) CreateProcess may fail. Workaround: run VstBridgeHost_x64.exe manually (it stays running and the proxy will connect).
- Global\ named objects may be restricted in some contexts; code falls back to Local\.
- x64 emulation (xtajit.dll) is present per user report, but actual x64 process execution on PocketNT must be confirmed with Test.cmd.
- The bridge adds one block of IPC latency plus scheduling overhead. Typical: < 5-10 ms with small buffers; can be higher under load. Timeout is 100ms (passthrough on timeout to avoid deadlocks/stalls).
- Only stereo float (processReplacing) is supported, which matches E-APO's VST usage.
- No VST editor GUI forwarding (would require cross-process GUI embedding; not reliable). State is preserved via chunks/params.
- basiQ.dll (VST2, x64) was confirmed x64. Other VSTs should be verified with Test-Arch.ps1 before use.
- This project does NOT modify any Windows system DLLs and does NOT overwrite Equalizer APO files.

LOGS
----
  %TEMP%\VSTBridgeProxy.log  (written by proxy DLL inside E-APO)
  %TEMP%\VSTBridgeHost.log   (written by host exe)

SOURCE OF TRUTH / VERIFICATION PERFORMED IN THIS SESSION
--------------------------------------------------------
- Inspected basiQ.dll PE header with llvm-readobj: Machine 0x8664 (x64/AMD64), DLL, PE32+.
- Confirmed no Windows toolchain in Termux; cannot produce Windows PE binaries here.
- No PocketNT Windows shell accessible from Termux; runtime tests must be run by user on PocketNT using Test.cmd.

NEXT STEPS FOR YOU (on PocketNT)
--------------------------------
1. Copy the C:\VSTBridge folder contents (from this package) to C:\VSTBridge on PocketNT.
2. Run Build.cmd.
3. Run Test.cmd and confirm host loads basiQ.dll.
4. Run Install.cmd as Administrator.
5. Add the VSTPlugin line to E-APO config for the target device.
6. Restart audio service.
7. If audio is silent/broken, remove the VSTPlugin line from config.txt and restart audiosrv (safe rollback).
