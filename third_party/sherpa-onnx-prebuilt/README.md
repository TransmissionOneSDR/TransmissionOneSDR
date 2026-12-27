# sherpa-onnx (prebuilt, Windows x64)

Prebuilt shared libraries of **sherpa-onnx v1.13.8** (k2-fsa, Apache-2.0) and the **ONNX Runtime** it loads (Microsoft,
MIT), used for the natural-sounding voice (Kokoro) in View > Live Translation.

- Downloaded from https://github.com/k2-fsa/sherpa-onnx/releases/tag/v1.13.8, asset
  `sherpa-onnx-v1.13.8-win-x64-shared-MD-Release-lib.tar.bz2` (MSVC /MD, Release).
- `include/sherpa-onnx/c-api/c-api.h` is the C API header from the same tag.
- Only the C API is used (`SherpaOnnxCreateOfflineTts`, `SherpaOnnxOfflineTtsGenerateWithConfig`, ...).
- The voice model itself (Kokoro-82M, Apache-2.0) is **not** included: it is downloaded by the program on request.
- Licences: `LICENSE-sherpa-onnx.txt` (Apache-2.0), `LICENSE-onnxruntime.txt` (MIT), `LICENSE-kokoro-model.txt`.

To update: download the newer release asset, replace `lib/`, `bin/` and the header, and re-run the tests.

On Linux, `linux/lib/` holds `libsherpa-onnx-c-api.so` and `libonnxruntime.so` from the same release, asset
`sherpa-onnx-v1.13.8-linux-x64-shared-lib.tar.bz2` (SHA-256 `3892d184be41027e18165e67f549cd4e4cdd8dcd73ac5579e97afd55e14e30b6`, as published).
