# Proposal: PipeWire as the shared texture transport on Linux

The transport is decided and nothing is built. This document records what was found about replacing Spout2 on Linux, the options that follow, the decision taken, and what the transport spike has to measure. Nothing here was run on a Linux machine. The sources are project READMEs, wikis, forum threads, and this repo's code. The port this serves is planned in [linux-port.md](./linux-port.md).

## Goal

A Linux port needs a replacement for Spout2, which carries every rendered frame between a client and the editor and from the editor to its consumers. The research covered three paths:

- a native Linux client writing its color, depth, and shadow buffers to the editor
- a Windows client running under Proton (VNyan, Warudo, and most Unity hosts) that keeps writing Spout senders
- the editor's composited output reaching OBS

The port commits to the first and the third. The Proton path is deferred.

## What exists today

- **The transport.** `MikanSharedTexture` is Spout2 over DirectX shared handles. All four writers (OpenGL, D3D11, D3D12, Vulkan) funnel through a D3D11 texture, and `SharedTextureReadAccessor` opens the senders by name and receives into a GL texture ([wire-protocol.md](../reference/wire-protocol.md)).

- **The contract.** The editor opens `<clientId>_camera<N>_color`, `<clientId>_camera<N>_depth`, and `<clientId>_camera<N>_shadow` after `AllocateCameraRenderTargetTextures`. Color and shadow are 8-bit RGBA or BGRA, or half float where Spout allows it. Depth is packed into RGBA8. `PublishCameraRenderTargetTextures` with the frame index pairs the senders' contents with a video frame.

- **The editor's GL context.** `SdlWindowContextManager::startup` calls `SDL_Init` and requests GL 3.0 with the core profile mask and GLSL `#version 130` outside Apple. No `SDL_SetHint` call exists under `src`, so the video driver and GL backend are SDL's defaults. `SdlWindowContext::startup` creates the context with `SDL_GL_CreateContext`, and secondary windows attach to the current context. `GlGraphicsContext` loads GL through `glewInit()`. The pinned versions are SDL 2.30.10 and GLEW 2.2.0, both as prebuilt Windows binaries.

## Findings

### PipeWire

PipeWire is the Linux counterpart of the Spout transport. A sender publishes a video node, a receiver links to it, and frames cross as DMA-BUF file descriptors with no CPU copy. It differs from Spout in ways that touch the contract:

- **Naming.** A stream is a node with a `node.name`, so the sender names map over. The link is made through the session manager (WirePlumber), not by opening a named kernel object.

- **A stream, not a texture.** The sender cycles a negotiated buffer pool and the receiver gets a queue of buffers, where Spout exposes one shared texture holding the latest frame. Buffers carry header metadata (a presentation timestamp and a sequence number), so a frame index could travel with the pixels.

- **Three streams per camera.** Color, depth, and shadow become three streams that PipeWire does not synchronize with each other. The publish message still does the pairing.

- **Formats.** RGBA8 and half float both exist as DRM formats. The sRGB encoding of 8-bit color and the `PACK_DEPTH_RGBA` packing are byte conventions and stay what the contract says.

- **Alpha.** libfunnel and obs-pwvideo both assume premultiplied alpha. That matters for the editor's output to OBS, not for the client-to-editor path, where both ends are ours.

### spout2pw

[spout2pw](https://github.com/hoshinolina/spout2pw) wraps a Proton launch (`spout2pw.sh %command%`) and republishes each Spout2 sender inside the Windows app as a PipeWire video stream on the Linux side. It is a bridge for Windows apps under Proton, not a library for native apps.

- **Direction.** Spout sender to PipeWire source only.

- **Consumer.** OBS through the obs-pwvideo plugin, which pulls frames on demand, so the bridge runs at the consumer's frame rate.

- **Requirements.** Proton Experimental 10 or GE-Proton 10-29 and newer. Wine 11 is not supported.

- **Stated limits.** Premultiplied alpha is required from the sender. Resizing or restarting a stream is unreliable. Synchronization is not exact, and frames may be skipped or duplicated. Hybrid graphics is not fully supported.

- **Status.** The repository was archived on 2026-04-23. Its wiki points native Linux developers at libfunnel.

### libfunnel

[libfunnel](https://github.com/hoshinolina/libfunnel) is an MIT library by the same author for publishing PipeWire video streams with DMA-BUF sharing.

- **Sending only.** Receiving is in scope and not implemented. obs-pwvideo carries its own PipeWire receive code and is the reference consumer.

- **Graphics APIs.** EGL, Vulkan, GLX, and raw GBM.

- **Sync.** Implicit, hybrid, and explicit sync, with asynchronous, single buffered, double buffered, and synchronous modes.

- **Status.** The API is not stable, and maintenance is described as best effort.

- **GPU.** Sharing across GPUs has caveats with the NVIDIA proprietary driver. Sender and receiver on one GPU is the supported case.

### The editor's GL context on Linux

- **X11 gives GLX.** SDL2's X11 backend uses GLX for a desktop GL profile unless `SDL_HINT_VIDEO_X11_FORCE_EGL` is set. SDL 2.30 picks X11 by default on a Wayland session, so the default path is GLX through XWayland.

- **DMA-BUF import needs EGL.** The import goes through `EGL_EXT_image_dma_buf_import` to an `EGLImage`, then `glEGLImageTargetTexStorageEXT` or `glEGLImageTargetTexture2DOES` to bind it to a texture. GLX has no equivalent.

- **The context change is one hint.** Setting `SDL_HINT_VIDEO_X11_FORCE_EGL` to `1` before `SDL_Init` makes the same `SDL_GL_CreateContext` call return an EGL context. SDL's Wayland backend also gives EGL.

- **GLEW picks GLX or EGL at compile time.** A GLX build, which is what distributions ship, fails `glewInit()` on an EGL context. The Linux build needs GLEW compiled with `GLEW_EGL`, or a different loader.

### NVIDIA proprietary driver

No official NVIDIA document on DMA-BUF import was found. These come from the NVIDIA developer forum and other projects' bug reports.

- **Extension presence.** NVIDIA staff state that `EGL_EXT_image_dma_buf_import` is supported by the 470 driver and several versions before it. A user saw it advertised on 455.45.01. Later reports also list `EGL_EXT_image_dma_buf_import_modifiers` and `EGL_MESA_image_dma_buf_export`.

- **Same GPU, driver-native layout works.** Staff describe this as the path Xwayland uses to import client buffers. A sender on the same NVIDIA GPU allocates block-linear buffers by default.

- **Kernel modesetting.** One report saw export fail with `EGL_BAD_MATCH` when `nvidia-drm` had `modeset=0`.

- **Linear buffers are external-only.** The driver reports `DRM_FORMAT_MOD_LINEAR` as external-only. `glEGLImageTargetTexture2DOES` with `GL_TEXTURE_2D` fails with `GL_INVALID_OPERATION`, and only a `GL_TEXTURE_EXTERNAL_OES` bind reads the buffer correctly.

- **Linear buffers through the storage call read the wrong pitch.** `glEGLImageTargetTexStorageEXT` succeeds but ignores the supplied pitch and reads rows at `align(width * 4, 32)`, so the image skews unless the sender's stride already matches. Reported on 595.45.04 and on 615.71.09, in GL 4.6 core and GLES 3.2, with no fixed version named.

- **Cross-vendor buffers.** A 2022 discussion quotes an NVIDIA engineer saying dma-bufs created by other drivers are not supported. Hybrid Intel plus NVIDIA machines fail in OBS for this reason, since only the linear and implicit modifiers are offered.

## Options

- **libfunnel for the writers, our own receiver in the editor.** libfunnel covers the client graphics APIs the writers already serve. The editor's receiver is written against libpipewire, with obs-pwvideo as the reference. The cost is a dependency whose API is not stable.

- **libpipewire on both sides.** No dependency on libfunnel. The format and modifier negotiation and the DMA-BUF export are written here for each graphics API.

- **DMA-BUF descriptors over a Unix socket, no PipeWire.** The least code for the client-to-editor path. It gives no interop with OBS or with Proton-hosted clients.

## Decision

libpipewire on both sides. The sender and receiver code is owned here, and libfunnel's unstable API stays out of the dependency set. PipeWire is kept over a private socket because the editor's output has to reach OBS, and a native client stream then stays readable by a Proton bridge if one is taken up later.

The swap sits behind `SharedTextureWriter.h` and `SharedTextureReadAccessor`, so sender names, formats, and the publish message stay as they are on the wire.

- **Client paths.** Native Linux clients and the editor's output to OBS. Proton clients are deferred.

- **Writers.** OpenGL and Vulkan. Each exports its buffers as DMA-BUFs and negotiates format and modifier itself.

- **Streams.** A client's color, depth, and shadow buffers stay three streams.

- **Frame pairing.** Each stream's buffer metadata carries the frame index. The receiver matches the three streams by index before the compositor consumes them. `PublishCameraRenderTargetTextures` stays unchanged as the commit signal.

- **Editor output.** A PipeWire video node with premultiplied alpha, matching obs-pwvideo. The Windows Spout output keeps its current alpha convention.

- **GL context and loader.** The editor creates its context through EGL on every path, with `SDL_HINT_VIDEO_X11_FORCE_EGL` set on X11. glad replaces GLEW on all platforms.

The receiver:

- calls `eglQueryDmaBufModifiersEXT`, drops the modifiers flagged external-only, and offers the rest in the PipeWire format negotiation
- falls back to PipeWire memory buffers when the import fails, as OBS and Sunshine do, for hybrid and cross-vendor machines

## The transport spike

A standalone prototype runs before any editor integration, and this document is revised from what it measures. It runs on one hybrid laptop (Intel HD 630 and GTX 1060 Mobile), which covers three cases:

- Mesa on the Intel GPU, sender and receiver together
- the NVIDIA proprietary driver, sender and receiver together
- sender and receiver on different GPUs, through the memory-buffer fallback

It has to settle:

- [ ] Whether the NVIDIA driver imports a same-GPU buffer as `GL_TEXTURE_2D` through the modifiers it advertises, and which modifiers survive the external-only filter.
- [ ] Whether the frame index survives in buffer metadata on every buffer type, including the memory-buffer fallback.
- [ ] What matching three streams by index costs in latency when one stream's buffer arrives late.
- [ ] Whether the packed depth and half float formats negotiate on both drivers.
- [ ] Whether obs-pwvideo reads the editor's output node as it stands.

## Deferred: Proton clients

- [ ] Whether the Proton path depends on spout2pw as it stands, given the repository is archived, or on a bridge maintained here.

Not verified, and outside the spike:

- A Proton client through spout2pw against the frame index pairing, given the bridge may skip or duplicate frames and carries no frame index of ours.
- The packed depth sender surviving the bridge byte for byte.
- DXVK under Proton producing NVIDIA-native buffers that the editor imports as `GL_TEXTURE_2D`.

## Sources

- [spout2pw](https://github.com/hoshinolina/spout2pw) and its [wiki](https://github.com/hoshinolina/spout2pw/wiki)
- [libfunnel](https://github.com/hoshinolina/libfunnel)
- [EGL_EXT_image_dma_buf_import broken, NVIDIA developer forum](https://forums.developer.nvidia.com/t/egl-ext-image-dma-buf-import-broken-egl-bad-alloc-with-tons-of-free-ram/165552)
- [EGL import ignores explicit stride, NVIDIA developer forum](https://forums.developer.nvidia.com/t/egl-import-via-egl-ext-image-dma-buf-import-modifiers-ignores-explicit-stride-causes-image-distortion-in-virtio-gpu-venus/364360)
- [True DMABUF support, open-gpu-kernel-modules discussion 243](https://github.com/NVIDIA/open-gpu-kernel-modules/discussions/243)
- [egl-dmabuf-probe](https://github.com/nuketownada/egl-dmabuf-probe)
- [wgpu issue 2320, texture memory import](https://github.com/gfx-rs/wgpu/issues/2320)
- [wsh-pve pull request 480, NVIDIA block-linear dmabufs](https://github.com/hwinther/wsh-pve/pull/480)
- [OBS PipeWire with NVIDIA and Intel graphics on niri](https://andrew-mccall.com/blog/2026/01/obs-studio-fix-pipewire-with-nvidia-and-intel-graphics-on-niri-and-wayland/)
- [obs-studio pull request 5131, DMA-BUF capability negotiation](https://github.com/obsproject/obs-studio/pull/5131)
- [Sunshine pull request 6011, memory buffer fallback](https://github.com/LizardByte/Sunshine/pull/6011)
