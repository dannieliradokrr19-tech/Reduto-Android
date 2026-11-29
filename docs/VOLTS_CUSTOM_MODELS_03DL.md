# Volts RP — Custom character models (0.3.DL)

## First test asset

| Field | Value |
|---|---|
| Model | Turquia |
| Base ped | 305 |
| Custom skin ID | 20001 |
| DFF | `turquia.dff` |
| TXD | `turquia.txd` |
| DFF size | 1,033,288 bytes |
| TXD size | 7,340,968 bytes |
| DFF CRC-32/IEEE | `7BBB060E` |
| TXD CRC-32/IEEE | `D4F03408` |

The CRC values above were calculated over the exact uploaded file bytes using CRC-32/IEEE (polynomial `0xEDB88320`, initial/final XOR `0xFFFFFFFF`).

### Asset integrity inspection

The DFF top-level RenderWare chunk length matches the physical file size (`file_size - 12`). The TXD top-level chunk declares 7,340,968 bytes after its 12-byte header, while the physical file contains only 7,340,956 bytes after that header: a 12-byte overrun in the declared chunk length. The TXD has **not** been modified in the repository; the mismatch must be resolved and validated with a RenderWare-aware parser or in-game test before distribution. CRC values above refer to the original uploaded bytes.

## Compatibility facts

The Android feature branch now identifies itself as SA-MP 0.3.DL-R1 (version `4062`) and sends the matching challenge token (`challenge ^ 4062`) and version string. This branch is now intended for an open.mp server with 0.3.DL support; do not expect compatibility with legacy SA-MP 0.3.7-only servers. The client also parses the DL-specific packet layouts described below; changing the version number alone is not compatible.

The artwork flow required for a skin includes:

1. Receive model metadata (RPC 179): model type, base/new IDs, DFF/TXD CRCs and sizes.
2. Request missing files by CRC (RPC 181 for DFF, RPC 182 for TXD).
3. Receive the download URL (RPC 183), download using the expected user-agent, and verify the file CRC.
4. Notify the server when all requested files are present (RPC 184); process server completion (RPC 185).
5. Register the downloaded DFF/TXD with the GTA RenderWare/model streaming system and map custom skin ID 20001 to base ped 305.
6. Consume the DL-specific extra model fields in skin/player/actor RPCs before using the custom skin ID.

## Current implementation status

This file is a test-asset record and protocol checklist. The branch now contains DL transport and verified file-download groundwork, but it still does **not** render custom models. Do not increase model-array limits or pass custom IDs into vanilla GTA model APIs: the engine model-info and streaming tables are fixed-size and use engine-owned memory layouts.


## Safe TXD header repair candidate

The repository now includes `tools/repair_rw_chunk_length.py`. It writes a separate output copy, refuses to overwrite the source or an existing destination, checks the expected DFF/TXD top-level chunk type, and changes only the outer chunk-length field. It does not rewrite the uploaded asset or prove that inner RenderWare structures are valid.

For the uploaded test TXD, changing the outer length from 7,340,968 to 7,340,956 makes the top-level declared payload equal the physical payload size. The candidate output CRC-32 is `0A1B4A2C`; the original uploaded file remains unchanged and retains CRC-32 `D4F03408`. This is only a structural-header candidate and still requires a RenderWare-aware parser and in-game validation before use.

Example (run from the repository root):

```bash
python tools/repair_rw_chunk_length.py /path/to/turquia.txd /path/to/turquia_corrigido_candidato.txd
python tools/validate_rw_model.py /path/to/turquia_corrigido_candidato.txd
```

Unit tests are in `tools/tests/test_repair_rw_chunk_length.py` and can be run with:

```bash
python -m unittest discover -s tools/tests -v
```


## Android client implementation — metadata and download groundwork

The Android branch now declares and registers the open.mp 0.3.DL RPCs used by the initial artwork exchange:

- RPC 179: parses the model metadata in wire order and stores validated records in `CCustomModelRegistry`.
- RPC 181 and RPC 182: sends DFF/TXD file requests using the checksums from the metadata.
- RPC 183: parses the fixed prefix, file type, checksum, and length-prefixed URL. It rejects unsupported URL schemes and checks that the checksum belongs to a previously received model.
- Android bridge: downloads the requested file on a two-thread executor into the app-private `SAMP/models` directory. It uses the `SAMP/0.3` User-Agent required by the open.mp built-in artwork web server, enforces the declared size limit, and verifies both exact byte count and CRC-32 before moving the temporary file into the cache.
- Download completion: Java reports verified files to the native registry; once all DFF/TXD files for the declared model count are ready, the game thread sends RPC 184. The client also registers RPC 185 and records the server's completion reply.

The connection handshake now advertises `0.3.DL-R1` (version `4062`) and computes the challenge token using the same version value. DL packet compatibility was added for the extra custom-model field in SetPlayerSkin, PlayerStreamIn, SetSpawnInfo, RequestClass response, ShowActor, and CreateObject. The player handlers now retain the custom ID on the corresponding `CPlayerPed`: SetSpawnInfo and RequestClass preserve it for the local player, while SetPlayerSkin stores it for local and remote peds. The base GTA model is still applied as the safe fallback; retaining the ID is routing/state groundwork, not model rendering.

Files added/changed for this stage:
- `app/src/main/cpp/samp/game/Models/CustomModelRegistry.h`
- `app/src/main/cpp/samp/game/Models/CustomModelRegistry.cpp`
- `app/src/main/cpp/samp/vendor/raknet/SAMP/SAMPRPC.h`
- `app/src/main/cpp/samp/vendor/raknet/SAMP/SAMPRPC.cpp`
- `app/src/main/cpp/samp/net/scriptrpc.cpp`
- `app/src/main/cpp/samp/net/netrpc.cpp`
- `app/src/main/cpp/samp/game/playerped.h`
- `app/src/main/cpp/samp/game/playerped.cpp`
- `app/src/main/cpp/samp/main.cpp`
- `app/src/main/cpp/samp/java/jniutil.h`
- `app/src/main/cpp/samp/java/jniutil.cpp`
- `app/src/main/java/com/lurion/rp/SAMP.java`
- `app/src/main/cpp/samp/net/netgame.cpp`

**Still incomplete:** custom skins still do not render. The branch sends the 0.3.DL-R1 handshake (`4062`) and consumes the extra DL custom-model fields in the listed player, spawn, actor, and object RPCs. The downloader stores verified files, notifies native code after each download, waits for the metadata-declared files, sends RPC 184, and records RPC 185. Cache entries are reused only after size and CRC-32 checks; concurrent requests for the same file are deduplicated. The Java callback now also passes the verified absolute cache path into the native registry, which exposes a thread-safe checksum/type-to-path lookup for the forthcoming loader. The registry now also exposes `GetReadyModelFiles(modelId, info, dffPath, txdPath)`, which returns one atomic snapshot only when both files for that custom model are registered as ready; this avoids returning a pointer into a mutex-protected map after its lock has been released. The files are **not** loaded into RenderWare yet, and custom IDs are not yet rendered. The current player path stores the custom ID on each local/remote `CPlayerPed`, but continues to display the base ped until a safe per-player RenderWare clump attachment is implemented. Actor custom-model rendering is also incomplete.

### Engine model-table constraint discovered during implementation

The current Android client defines `TOTAL_DFF_MODEL_IDS = 20000`; `CModelInfo::ms_modelInfoPtrs` therefore has valid indexes `0..19999`. The vanilla ped lookup (`IsPedModel`) previously allowed index `20000`, which was one past the end. That off-by-one guard has now been corrected to reject every index greater than or equal to `CModelInfo::NUM_MODEL_INFOS`. Custom open.mp IDs such as `20001` must remain protocol/registry IDs and must never be used as direct indexes into this vanilla table.

A real renderer stage needs an explicit custom-ID-to-runtime-slot allocator, safe DFF/TXD registration and lifetime management, and a verified RenderWare loading path.

### RenderWare loading-path inspection

The Android source does expose the generic RenderWare memory-stream API (RwStreamOpen, RwStreamRead, and RwStreamClose) and GTA's CStreaming::ConvertBufferToObject(fileBuffer, modelId). However, the latter is an engine streaming conversion routine: its implementation is an address-based call into libGTASA and is designed around the engine's CStreaming resource IDs, load-state bookkeeping, and model-info/TXD stores. It is not a standalone DFF/TXD file loader, and passing an open.mp custom ID (for example, 20001) to it would index outside the vanilla DFF range.

The existing TXD wrapper exposes store-slot creation/removal (CTxdStore::AddTxdSlot, RemoveTxdSlot) but no source-level API that reads a TXD file from the verified Java cache path. The checked-in RenderWare headers declare generic stream operations, but the searched headers do not declare a matching clump/TXD stream-read entry point for this Android build. Therefore this stage does not guess mangled symbols, libGTASA offsets, model-table slots, or TXD pool internals. The next implementation must first identify and verify the exact Android GTA functions and their expected stream format, then test them against the supplied DFF and a structurally repaired TXD candidate.
 Simply increasing `TOTAL_DFF_MODEL_IDS` is unsafe because the game library owns fixed-size arrays and code expects their original memory layout. Until that allocator/loader exists, player and actor handlers deliberately retain their base-GTA fallback.

### Optional RenderWare loader symbol probe

`RenderWare.cpp` now performs non-fatal `dlsym` diagnostics during RenderWare initialization for the candidate DFF readers, TXD readers, generic stream functions, TXD slot functions, and model-info clump attachment functions. The probe includes:

- `RpClumpGtaStreamRead(RwStream*)`, its numbered variants, and `RpClumpStreamRead(RwStream*)`.
- `RwTexDictionaryGtaStreamRead(RwStream*)` and `RwTexDictionaryStreamRead(RwStream*)`.
- `RwStreamOpen`, `RwStreamRead`, `RwStreamClose`, and `RwStreamFindChunk`.
- `CTxdStore::AddTxdSlot`, `CTxdStore::Create`, `CPedModelInfo::SetClump`, and `CClumpModelInfo::SetClump`.

The probe logs `FOUND` or `NOT_FOUND` for the corresponding Itanium C++ symbol names. It deliberately uses `dlsym` directly rather than `CHook::getSym`, because the latter terminates the process when a symbol is missing. **No candidate function is called yet.** A symbol being present is not proof that its ABI, calling convention, stream expectations, or behavior match this client build; those must be verified before wiring a loader.

The stock GTA TXD loading pattern found in GTA source uses a filename stream, finds the `rwID_TEXDICTIONARY` chunk, calls `RwTexDictionaryGtaStreamRead`, and closes the stream. This is useful as a reference for the missing Android wrapper, not proof that the Android binary exports the same entry points. The DFF reader and the safe runtime model-slot lifecycle remain unresolved.

Although the handshake and selected packet layouts now speak 0.3.DL-R1, do not treat the artwork feature as complete or test against a production server yet. GitHub Actions Release builds have been triggered for the latest player-ID state changes; their result must be checked before distributing an APK.


### Exact Android binary disassembly — DFF/TXD reader and clump attachment

The supplied `libGTASA.so` was inspected as ELF32 little-endian ARM (EABI5). The following exported symbols were confirmed in its dynamic symbol table and disassembled in Thumb mode; the addresses below are the symbol entry addresses with the Thumb bit cleared:

| Function | Address | Size | Verified signature |
|---|---:|---:|---|
| `RpClumpGtaStreamRead` | `0x005D0568` | 484 bytes | `RpClump*(RwStream*)` candidate |
| `RpClumpGtaStreamRead1` | `0x005D07EC` | 352 bytes | `RpClump*(RwStream*)` candidate |
| `RpClumpGtaStreamRead2` | `0x005D094C` | 604 bytes | `RpClump*(RwStream*)` candidate |
| `RpClumpStreamRead` | `0x00215108` | 1,168 bytes | `RpClump*(RwStream*)` candidate |
| `RwTexDictionaryGtaStreamRead` | `0x005D3514` | 120 bytes | `RwTexDictionary*(RwStream*)` candidate |
| `RwTexDictionaryStreamRead` | `0x001D5730` | 384 bytes | `RwTexDictionary*(RwStream*)` candidate |
| `RwStreamOpen` | `0x001E59F0` | 108 bytes | `RwStream*(RwStreamType, RwStreamAccessType, const void*)` |
| `RwStreamRead` | `0x001E56D4` | 224 bytes | `RwUInt32(RwStream*, void*, RwUInt32)` |
| `RwStreamClose` | `0x001E5958` | 152 bytes | `RwBool(RwStream*, void*)` |
| `RwStreamFindChunk` | `0x001E1FBA` | 208 bytes | `RwBool(RwStream*, RwUInt32, RwUInt32*, RwUInt32*)` |
| `CTxdStore::AddTxdSlot` | `0x005D3B84` | 176 bytes | `int(const char*, const char*, bool)` |
| `CTxdStore::Create` | `0x005D406C` | 48 bytes | `bool(int)` candidate |
| `CPedModelInfo::SetClump` | `0x003866C4` | 76 bytes | `void(CPedModelInfo*, RpClump*)` |
| `CClumpModelInfo::SetClump` | `0x00385294` | 396 bytes | `void(CClumpModelInfo*, RpClump*)` |

The DFF reader disassembly shows that the GTA-specific reader parses the stream's chunk structure, allocates clump/atomic data, and cleans up partially allocated resources on failure. The TXD GTA reader first finds and reads the outer dictionary chunk, creates a dictionary, then iterates texture entries. This confirms that the functions are real code paths in this exact binary, but the candidate signatures and expected stream position still require a controlled runtime test before any call is enabled.

The source audit also confirms why a custom ID cannot simply be passed to the normal player setter. `CPlayerPed::SetModelIndex` first calls `CStreaming::TryLoadModel`, and that helper indexes the engine's streaming-info array. `CEntityGTA::GetModelInfo` then indexes `CModelInfo::ms_modelInfoPtrs` directly using the entity's model index. The valid DFF/model-info range remains `0..19999`; the streaming resource table is a separate fixed array with 26,316 entries and does not make custom IDs valid model-info indexes.

A potential runtime-slot approach must therefore reserve a free vanilla-range model-info index for each custom model, create a correctly initialized ped model-info object, attach the DFF/TXD, and ensure the streaming state/refcounts are coherent before a ped uses that runtime index. The custom network ID (20001+) must remain separate from that runtime slot. The current `CStore::AddItem()` increments `m_nCount` without checking capacity, while `CModelInfo::ms_pedModelInfoStore` has a fixed capacity of 315. Calling `AddPedModel` blindly could overrun this store; any allocator must first prove available capacity and a free model-info table slot, and must define cleanup for the allocated model info and TXD references.

The most important safety finding is the disassembly of `CClumpModelInfo::SetClump`: it does more than assign the clump pointer. It adjusts the model info's TXD reference accounting, stores the clump at offset `0x34`, calls model-info virtual methods, attaches RenderWare callbacks/plugins, and performs additional clump/hierarchy setup. It is therefore not safe to replace a live ped's clump pointer directly or to call this method on an arbitrary temporary object. Its `this` pointer must be a correctly constructed engine-owned model-info instance with a valid lifetime and TXD slot.

No runtime loader was added from this disassembly alone. In particular, the code does not yet know a safe, independently owned `CPedModelInfo` instance per player, nor how the game's ped render/animation path can consume one without changing shared model data. The next implementation must resolve that ownership and the TXD slot lifecycle before invoking these functions. The earlier non-fatal symbol probe remains diagnostic only.

### Next safe step — inspect the exact Android game binary

Before implementing the DFF/TXD reader, inspect the `libGTASA.so` shipped with the target Android client. The source tree alone does not prove that candidate GTA RenderWare functions are exported with the expected ABI, nor does it identify a safe runtime model-info slot.

A read-only inspection helper was added:

```bash
python3 tools/inspect_gtasa_model_symbols.py /path/to/libGTASA.so --output /path/to/gtasa-model-symbols.txt
```

The report records the ELF architecture, build ID, and matching RenderWare/model-management symbol-table entries. It does not load, call, or patch the game library. Use the report together with the exact client build before implementing any function binding or runtime-slot allocation.
