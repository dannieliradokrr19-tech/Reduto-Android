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

This Android client currently identifies itself as SA-MP 0.3.7 (version `4057`) during the connection handshake. The open.mp artwork/custom-model flow is gated on 0.3.DL (version `4062`). A client that advertises 0.3.DL must also parse the DL-specific RPCs and packet-layout differences; changing the version number alone is not compatible.

The artwork flow required for a skin includes:

1. Receive model metadata (RPC 179): model type, base/new IDs, DFF/TXD CRCs and sizes.
2. Request missing files by CRC (RPC 181 for DFF, RPC 182 for TXD).
3. Receive the download URL (RPC 183), download using the expected user-agent, and verify the file CRC.
4. Notify the server when all requested files are present (RPC 184); process server completion (RPC 185).
5. Register the downloaded DFF/TXD with the GTA RenderWare/model streaming system and map custom skin ID 20001 to base ped 305.
6. Consume the DL-specific extra model fields in skin/player/actor RPCs before using the custom skin ID.

## Current implementation status

This file is a test-asset record and protocol checklist only. It does **not** claim that the Android client already downloads or renders custom models. The current client still has the 0.3.7 handshake and fixed GTA model tables; the complete DL transport, cache, RenderWare registration, and remote-player skin mapping still need to be implemented and tested before this model can be enabled safely.

Do not increase model-array limits or send custom IDs to `SetPlayerSkin` until those parts are in place: the existing model-info and streaming tables are fixed-size and use engine memory layouts.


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

Files added/changed for this stage:
- `app/src/main/cpp/samp/game/Models/CustomModelRegistry.h`
- `app/src/main/cpp/samp/game/Models/CustomModelRegistry.cpp`
- `app/src/main/cpp/samp/vendor/raknet/SAMP/SAMPRPC.h`
- `app/src/main/cpp/samp/vendor/raknet/SAMP/SAMPRPC.cpp`
- `app/src/main/cpp/samp/net/scriptrpc.cpp`
- `app/src/main/cpp/samp/java/jniutil.h`
- `app/src/main/cpp/samp/java/jniutil.cpp`
- `app/src/main/java/com/lurion/rp/SAMP.java`
- `app/src/main/cpp/samp/net/netgame.cpp`

**Still incomplete:** this does not yet make custom skins render. The client still sends the 0.3.7 handshake version `4057`; it has not been converted to the 0.3.DL handshake `4062` or the associated packet-layout changes. The downloader currently stores verified files but does not yet skip already-cached files, notify native code when a download finishes, send RPC 184, process RPC 185, register DFF/TXD with RenderWare, or apply custom models to local/remote players and actors. The existing 0.3.7 skin handler and fixed engine model tables remain unchanged.

Do not advertise the client as 0.3.DL-compatible or test this against a production server yet. No Android build has been run for this branch.
