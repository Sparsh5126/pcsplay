AMD FidelityFX SDK v2.4.0 (github.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK, tag v2.4.0)

- `api/include`, `framegeneration/include`: API headers, MIT licence (see the header comments and the
  list of MIT files in LICENSE-FidelityFX-SDK.md).
- Runtime: `amd_fidelityfx_loader_vk.dll` + `amd_fidelityfx_framegeneration_vk.dll` from the SDK's
  `Kits/FidelityFX/signedbin`. These are under AMD's binary-only licence (redistribution allowed,
  no reverse engineering) and are NOT part of this repository; the build script copies them from
  ../chiaki-ng-ui-deps/fidelityfx next to pcsplay.exe. pcsplay loads them at runtime only when
  "AMD FSR 3.1 frame generation" is selected and runs without them.
