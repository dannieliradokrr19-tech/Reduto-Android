# Reduto Android libGTASA.so — symbol inspection

This report is based on the exact user-supplied `libGTASA.so` inspected on 2026-11-29.

## ELF identity

- ELF class: ELF32
- Endianness: little-endian
- Machine: ARM
- ABI: EABI5, soft-float
- SONAME: `libGTASA.so`
- File size: 7,025,288 bytes
- Dynamic symbol table: 22,025 entries
- A GNU Build ID note was not present in the inspected file.

The file is an ARM32 library. Do not use ARM64 offsets or signatures for it.

## Confirmed exported dynamic symbols

The following names and ELF symbol values were read from this exact binary. Function values are Thumb addresses (the low bit is set). Prefer resolving exported names with the existing `CHook::getSym` / `CHook::CallFunction` / `CHook::Redirect` helpers rather than copying raw values into code.

| Purpose | Exported symbol | ELF value | Size |
|---|---|---:|---:|
| GTA DFF reader | `_Z20RpClumpGtaStreamReadP8RwStream` | `0x005D0569` | 484 |
| GTA DFF reader stage 1 | `_Z21RpClumpGtaStreamRead1P8RwStream` | `0x005D07ED` | 352 |
| GTA DFF reader stage 2 | `_Z21RpClumpGtaStreamRead2P8RwStream` | `0x005D094D` | 604 |
| Generic clump reader | `_Z17RpClumpStreamReadP8RwStream` | `0x00215109` | 1,168 |
| GTA TXD reader | `_Z28RwTexDictionaryGtaStreamReadP8RwStream` | `0x005D3515` | 120 |
| Generic TXD reader | `_Z25RwTexDictionaryStreamReadP8RwStream` | `0x001D5731` | 384 |
| Stream open | `_Z12RwStreamOpen12RwStreamType18RwStreamAccessTypePKv` | `0x001E59F1` | 108 |
| Stream read | `_Z12RwStreamReadP8RwStreamPvj` | `0x001E56D5` | 224 |
| Stream close | `_Z13RwStreamCloseP8RwStreamPv` | `0x001E5959` | 152 |
| Find RenderWare chunk | `_Z17RwStreamFindChunkP8RwStreamjPjS1_` | `0x001E1FBB` | 208 |
| Add TXD slot | `_ZN9CTxdStore10AddTxdSlotEPKcS1_b` | `0x005D3B85` | 176 |
| Create TXD slot | `_ZN9CTxdStore6CreateEi` | `0x005D406D` | 48 |
| Set clump on ped model info | `_ZN13CPedModelInfo8SetClumpEP7RpClump` | `0x003866C5` | 76 |
| Set clump on clump model info | `_ZN15CClumpModelInfo8SetClumpEP7RpClump` | `0x00385295` | 396 |
| Add ped model | `_ZN10CModelInfo11AddPedModelEi` | `0x00386115` | 56 |

## Model-table constraint

The same binary exports `_ZN10CModelInfo16ms_modelInfoPtrsE` at `0x0091DCB8`, size 80,000 bytes. At four bytes per pointer, this is a 20,000-entry model-info pointer table.

The Android client source defines `TOTAL_DFF_MODEL_IDS = 20000` and its `CModelInfo::ms_modelInfoPtrs` array has that same fixed bound. The custom skin ID in the test metadata is 20001. Therefore **20001 must not be used as an index into this table or passed blindly to vanilla model-info/streaming APIs**.

The client source also reimplements `CModelInfo::AddPedModel` using its own `CStore<CPedModelInfo, 315>` and installs that store into GTA memory. The available store capacity and the number of already allocated ped entries must be checked before considering any allocation. The generic `CStore::AddItem()` implementation has no capacity check.

## What this proves — and what it does not

This binary exports the RenderWare readers and model/TXD functions needed to continue the loader investigation. It confirms that symbol-based resolution is available for many relevant functions.

It does **not** by itself prove:
- the correct calling convention and stream/plugin state for every reader;
- that an arbitrary DFF/TXD can safely be read from a filesystem stream in the same way as game assets;
- that a spare ped-model-info slot exists;
- how to make a custom ID above 20000 resolve per-player without indexing the fixed model table;
- that a custom clump can be safely released during disconnect or model replacement.

The next implementation stage must build a bounded loader around these verified symbols and a separate custom-ID-to-model mapping. It must never enlarge or write beyond the engine model table. Before wiring custom IDs into player rendering, inspect the exact model lookup/render path and verify ownership/lifetime of the RenderWare objects.

## Player-skin path audit

The current client source confirms why the custom ID is not yet visible in-game:

- `ScrSetPlayerSkin` parses the DL custom skin ID but previously applied only the base skin through `CPlayerPed::SetModelIndex`.
- `IsPedModel` explicitly returns false for IDs greater than or equal to `CModelInfo::NUM_MODEL_INFOS` (20,000).
- `CPlayerPed::SetModelIndex` replaces an invalid model with model 0, then calls the normal `CStreaming::TryLoadModel` path.
- `CEntityGTA::GetModelInfo()` directly indexes `CModelInfo::ms_modelInfoPtrs[m_nModelIndex]`. Passing 20001 into that accessor would read past the 20,000-entry table.
- `CPedModelInfo` and `CClumpModelInfo` are engine model-info objects, and `CClumpModelInfo::SetClump` is an engine method. Simply assigning a custom ID or overwriting the shared base ped's model info would not provide safe per-player custom skins.

A follow-up commit now makes `ScrSetPlayerSkin` check the custom ID range, match the registered metadata's base ped and model type, and confirm both files are registered as size/CRC-verified before logging that the assets are ready. Until the per-ped RenderWare attachment path is implemented, it deliberately keeps the vanilla base-skin fallback. This is diagnostic validation, **not** a claim that the custom skin renders.

## RenderWare reader signatures

Additional exported functions confirmed in the binary:

- `RpClumpGtaStreamRead(RwStream*)` — ELF value `0x005D0569`
- `RwTexDictionaryGtaStreamRead(RwStream*)` — ELF value `0x005D3515`
- `RwTexDictionaryGtaStreamRead1(RwStream*)` — ELF value `0x005D358D`
- `RwTexDictionaryGtaStreamRead2(RwStream*, RwTexDictionary*)` — ELF value `0x005D3645`

The repository's RenderWare headers define filename streams as `rwSTREAMFILENAME = 2`, read access as `rwSTREAMREAD = 1`, and memory streams as `rwSTREAMMEMORY = 3`. The existing wrappers for `RwStreamOpen` and `RwStreamClose` resolve to this binary's ARM32 addresses.

These signatures and enum values establish a possible route for a loader, but the remaining work is to prove TXD slot ownership/current-dictionary behavior and a per-ped clump replacement strategy. Do not call the readers from a worker thread or attach their return values to shared model-info slots without verifying those lifetimes.


## Source audit: TXD ownership and player instance

The Reduto source audit adds these constraints for the next loader step:

- `CTxdStore` exposes `AddTxdSlot(name, dbName, keepCPU)`, `RemoveTxdSlot(index)`, `RemoveTxd(index)`, `PushCurrentTxd()`, `SetCurrentTxd(index)`, and `PopCurrentTxd()`. `TxdDef` stores the RenderWare dictionary pointer, reference count, parent index, hash, names, and `keepCPU` flag. A loader must pair its TXD slot lifetime with the clump/model lifetime and must not remove a slot while any model or clump still references it.
- The repository's `RwStream.h` confirms `rwSTREAMFILENAME = 2`, `rwSTREAMREAD = 1`, and `rwSTREAMMEMORY = 3`. This confirms enum values only; it does not establish that the GTA-specific readers accept arbitrary downloaded file paths or that their returned objects can be retained after closing a stream.
- `CModelInfo::AddPedModel(index)` calls `ms_pedModelInfoStore.AddItem()` and then writes the pointer into the global model-info table. The store capacity is 315, and `CStore::AddItem()` increments `m_nCount` without checking capacity. Do not allocate another ped info until runtime free capacity is proven; otherwise the store write can overflow.
- `CPlayerPed::SetModelIndex()` validates against the vanilla model table, falls back to model 0 for an invalid ID, loads through normal streaming, then sets the entity's model index. The `CPlayerPed` wrapper has a concrete per-player ped pointer, but the underlying GTA entity's model-info lookup remains keyed by the vanilla model index.
- The current ped's `m_pRwClump` is also used by animation, bone lookup, attached objects, and head-matrix code. A per-player clump replacement must therefore preserve the expected skin/animation hierarchy and restore/release the previous clump correctly; replacing only a draw pointer is insufficient.

### Implementation decision

Do not use an unverified spare `CPedModelInfo` slot or map custom ID 20001 into `ms_modelInfoPtrs`. The safer candidate is a per-player runtime attachment that retains the vanilla base model index for engine lookups while supplying a custom RenderWare clump to that specific ped. Before implementing it, the code must establish (1) how the base ped's clump is created/destroyed, (2) whether the GTA DFF/TXD readers return owned objects after stream close, (3) how to bind the custom TXD during DFF load, and (4) how to restore the original clump on skin change/disconnect. Until those four points are verified, keep the existing verified-assets/base-skin fallback.
