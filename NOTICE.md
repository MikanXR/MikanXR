<!--
SPDX-AI-Disclosure: ai-generated
SPDX-AI-Provider: Anthropic
-->

# Third-party and borrowed code

This file records code copied in from sibling projects and binary dependencies
fetched by `InitialSetup_x64.bat`. Libraries vendored under `thirdparty/` are
git submodules that carry their own upstream license files; they are not
re-inventoried here.

## Code copied from MikanTrack

MikanTrack (https://github.com/BrendanWalker/MikanTrack, same author) originally
copied a large amount of source *from* this project — see its `NOTICE.md`. The
following flowed back the other way.

| File(s) here | MikanTrack origin |
|---|---|
| `src/Libraries/MikanOnnx/Public/OnnxSession.h`, `Private/OnnxSession.cpp` | `src/Vision/OnnxSession.{h,cpp}` (ONNX Runtime env name changed to `MikanXR`; `isDirectMLAvailable()` added) |

## Binary dependencies fetched by InitialSetup_x64.bat

Only the entries relevant to in-process ML inference and to remote clients are listed; the rest of
`deps/` predates this file.

- **ONNX Runtime (DirectML)** 1.20.1 — MIT — NuGet package extracted to `deps/onnxruntime`
- **DirectML** 1.15.4 — Microsoft binary license — NuGet package extracted to `deps/directml`.
  The package ships every architecture (~350MB); `InitialSetup_x64.bat` keeps only
  `bin/x64-win` and deletes the rest.
- **libdatachannel** 0.25.0 (MPL-2.0): the official prebuilt Windows x64 package, extracted to `deps/libdatachannel`. A release carries its `datachannel.dll`, which has OpenSSL (Apache-2.0), libjuice (MPL-2.0), libsrtp (BSD-3-Clause) and usrsctp (BSD-3-Clause) linked inside it. The package keeps its own license in `LICENSE` and theirs under `share/licenses`. Its source is at https://github.com/paullouisageneau/libdatachannel.

## Source dependencies fetched at configure time

Only the entry for remote clients is listed.

- **MikanTap** (MIT): the transport and codec libraries of https://github.com/MikanXR/MikanTap, fetched at the commit `cmake/ThirdParty.cmake` pins and compiled into `MikanRemoteClient.dll`, which a Windows release carries.

## Binary dependencies on Linux

Only the entries relevant to in-process ML inference and to the bundled JPEG decoder are listed.

- **ONNX Runtime (GPU)** 1.20.1, MIT, the NuGet package `microsoft.ml.onnxruntime.gpu.linux` extracted to `deps/onnxruntime` by `InitialSetup.sh`. The release archive carries its runtime library and leaves its CUDA provider library out.
- **NVIDIA CUDA runtime, NVRTC, cuBLAS, cuFFT and cuRAND** 12.4, and **cuDNN** 9.5.1, under the NVIDIA license each redistributable archive carries. No release archive carries them. `InitialSetup.sh --cuda` places them beside the ONNX Runtime library for a run from the install tree, and the release archive's `fetch-nvidia.sh` downloads them, with the ONNX Runtime CUDA provider library, on the machine it is run on, from NVIDIA's own site and nuget.org, and leaves NVIDIA's license texts in `nvidia-licenses`.
- **libjpeg-turbo**, the IJG license and the BSD 3-Clause license, the `libjpeg.so.62` of the Steam Linux Runtime 4.0 SDK, which a release build bundles into the install tree.

## Source dependencies under thirdparty/

Only the entry for the profiler is listed. The rest of `thirdparty/` predates this file.

- **Tracy** 0.15.0 (BSD-3-Clause): the profiler client, a git submodule at `thirdparty/tracy`, compiled only into builds configured with `MIKAN_TRACY`. Release builds do not carry it.
