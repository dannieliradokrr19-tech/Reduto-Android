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
