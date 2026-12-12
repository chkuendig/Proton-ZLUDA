Proton-ZLUDA
============

**Proton-ZLUDA** is Valve's Proton 11.0 with [ZLUDA][zluda] built in. It runs the
CUDA parts of Windows games, mostly GPU PhysX and APEX effects, on AMD GPUs.
The work is developed and tested on the Steam Deck.

Fork components:
- [ZLUDA][zluda-fork]: the CUDA backend. It is upstream ZLUDA `f483e628` plus
  [23 commits][zluda-base], including the [legacy PTX series][zluda-legacy].
- [ROCm LLVM][llvm-smem]: the LLVM ZLUDA compiles with, plus one AMDGPU fix.
- [zluda-wine][zluda-wine]: the Wine `nvcuda` bridge for 32-bit and 64-bit games.
- Patches applied at build time:
  - [Wine `ntdll`][wine-steamclient];
  - [dxvk-nvapi][nvapi-patches]: seven patches that report CUDA compute GPUs
    found through `nvcuda`, including the legacy topology queries.

Everything else is Valve's Proton (base `bc896217`).

[zluda]: https://github.com/vosen/ZLUDA
[zluda-fork]: https://github.com/chkuendig/ZLUDA
[zluda-base]: https://github.com/vosen/ZLUDA/compare/f483e6289378363aaeea43dbe9456698420fb945...chkuendig:ZLUDA:19d666b08a6e5766e0853613570191f0bad2be8e
[zluda-war]: https://github.com/chkuendig/ZLUDA/commit/21b51733f1e40abe33b54d18901b000caab059fc
[zluda-texcache]: https://github.com/chkuendig/ZLUDA/commit/42f8cc755787a23c4e348b9a5aafbe98b8004498
[zluda-primary]: https://github.com/chkuendig/ZLUDA/commit/3cdde0413c9164a20698a6c01e457d352a72a51d
[zluda-contexts]: https://github.com/chkuendig/ZLUDA/commit/838f857b2a34d4366240e48fcc29f9840c37a087
[zluda-runtime]: https://github.com/chkuendig/ZLUDA/commit/d17393a80b0db826c1459f8a1878587efc25e378
[zluda-legacy]: https://github.com/chkuendig/ZLUDA/compare/838f857b2a34d4366240e48fcc29f9840c37a087...7b1e178a8a0900519fc26462278ef4d4a1ccc109
[llvm-smem]: https://github.com/chkuendig/llvm-project/commit/c83b929aeff0aa6b9877c6712e9914d1275b1d36
[zluda-wine]: https://github.com/chkuendig/zluda-wine
[zluda-wine-pe32]: https://github.com/chkuendig/zluda-wine/compare/be3ba09a0a982ab8625cbe0b1620768c9294e9b5...bf80022f07cf66fbec96445cf77c12d2081c32ee
[zluda-wine-dataex]: https://github.com/chkuendig/zluda-wine/commit/e35df245
[zluda-wine-interop]: https://github.com/chkuendig/zluda-wine/commit/ba87c199
[zluda-wine-poll]: https://github.com/chkuendig/zluda-wine/compare/bf80022f07cf66fbec96445cf77c12d2081c32ee...4474470bc07263126e33578c5bcae1c0301b7697
[wine-steamclient]: patches/wine/0001-ntdll-restore-thread-state-after-steamclient-fault.patch
[nvapi-patches]: patches/dxvk-nvapi/
[nvapi-discover]: patches/dxvk-nvapi/0002-nvapi-Discover-CUDA-compute-GPUs-through-nvcuda.patch
[nvapi-v2]: patches/dxvk-nvapi/0003-nvapi-gpu-Allow-CUDA-topology-V2-for-GPUs-confirmed-.patch
[nvapi-entry]: patches/dxvk-nvapi/0004-nvapi-Add-undocumented-CUDA-topology-entry-point-0x3.patch
[nvapi-pci]: patches/dxvk-nvapi/0006-nvapi-Match-CUDA-devices-by-PCI-location-instead-of-.patch

Install
-------

Download `Proton-ZLUDA-<commit>.tar.gz` from [Releases][releases] and extract it
into Steam's `compatibilitytools.d`:

```sh
# Set this to the file you downloaded:
ARCHIVE=Proton-ZLUDA-1a2b3c4d.tar.gz
# Steam Deck and native Steam
mkdir -p ~/.steam/root/compatibilitytools.d
tar -xzf "$ARCHIVE" -C ~/.steam/root/compatibilitytools.d/
# Flatpak Steam: ~/.var/app/com.valvesoftware.Steam/data/Steam/compatibilitytools.d/
```

Restart Steam. Then, per game: Properties → Compatibility → "Force the use of a
specific Steam Play compatibility tool" → **Proton-ZLUDA-<commit>**. Each build
has its own tool name, so several can be installed side by side.

Proton managers (ProtonPlus, ProtonUp-Qt, Protonup-rs) ship fixed lists of
tools and cannot install Proton-ZLUDA yet.

The first pre-release, `proton-zluda-11.0-20261108-799caed8`, predates this layout:
its archive has no top-level folder and its tool name is `Proton-ZLUDA`. Extract
it into a new folder `compatibilitytools.d/Proton-ZLUDA` instead.

[releases]: https://github.com/chkuendig/Proton-ZLUDA/releases

Usage
-----

For the configured titles below, CUDA translation
turns on by default on systems with an AMD GPU and no NVIDIA GPU. `PROTON_ENABLE_ZLUDA=1` forces it on and `0` turns it off;
explicit settings always win. With ZLUDA on, Proton enables NVAPI with
`DXVK_NVAPI_ALLOW_OTHER_DRIVERS=1`. On a Steam Deck whose only GPU target is
`gfx1033` it also sets `HSA_OVERRIDE_GFX_VERSION`, unless you set it yourself. The game fixes below apply automatically. The one
exception is Just Cause 2's D3D10 interop, which needs the launch option
`ZLUDA_WINE_INTEROP=1 %command%`.

The launcher uses private builtin copies in each prefix (`PROTON_DLL_COPY=*`),
which take additional prefix disk space.

### Prerequisites

Steam installs each game's own redistributables (DirectX, Visual C++, PhysX).
Proton-ZLUDA does not run winetricks. For Mirror's Edge, Arkham Asylum, Arkham
City, Arkham Origins and Borderlands 2, ZLUDA needs PTX-capable PhysX. When
ZLUDA is on and the prefix has no PhysX System Software or one older than
9.14.0702, the launcher tries to install NVIDIA's PhysX System Software
9.23.1019 before the game starts. The installer is downloaded from NVIDIA,
checked against a pinned SHA-256 and cached in
`$XDG_CACHE_HOME/proton-zluda/physx` (default `~/.cache`). If the download or
installation fails, the error is logged and the launch continues as usual. A
later launch tries again if the installed version is still missing or too old.

Tested games
------------

Tested on a Steam Deck. **WIP** marks titles where GPU PhysX does not work or
has not been shown to work yet.

| Game | App ID | Status |
|---|---|---|
| Batman: Arkham Asylum | 35140 | Works: cloth banners, smoke |
| Batman: Arkham City | 200260 | Works: GPU PhysX in game |
| Batman: Arkham Origins | 209000 | **WIP**: menu and cinematic; GPU PhysX in gameplay not yet tested |
| Batman: Arkham Knight | 208650 | Works: smoke, paper, debris |
| Borderlands 2 | 49520 | Works: PhysX High fluids |
| FluidMark (PhysX benchmark) | – | Works: GPU fluid simulation |
| Just Cause 2 | 8190 | Works: Bokeh filter and GPU water |
| Mafia II | 50130 | Works: APEX High debris |
| Mirror's Edge | 17410 | Works: cloth, glass, debris |
| The Bureau: XCOM Declassified | 65930 | **WIP**: runs with CPU PhysX; GPU PhysX not supported |

### Game notes

**Batman: Arkham Asylum**
- [ROCm LLVM][llvm-smem]: cloth exploded because AMDGPU scalar memory loads
  were emitted with an unaligned SGPR offset in PhysX's
  `KernelDeformableUberCollision`.
- [dxvk-nvapi][nvapi-v2]: PhysXDevice 2.8.4 asks for the legacy V2 compute
  topology, including through the [private entry point `0x36e39e6b`][nvapi-entry];
  both are answered.
- Title setup: WoW64 mode, plus the PhysX System Software (see
  [Prerequisites](#prerequisites)).

**Batman: Arkham City**
- Title setup: WoW64 mode, plus the PhysX System Software. The launcher has
  mouse-only buttons.

**Batman: Arkham Origins (WIP)**
- The PhysX and APEX modules load from the system PhysX runtime.
- The 32-bit bridge forwards `cuModuleLoadDataEx` with JIT options
  ([zluda-wine][zluda-wine-dataex]). The tested run with PhysX on High stopped
  at the menu, before any CUDA context was created; gameplay is not tested yet.

**Batman: Arkham Knight**
- [ZLUDA][zluda-war]: a generic PTX pass inserts barriers for shared-memory
  write-after-read races. Knight's CUB 1.0.2 radix-sort downsweep lacks the
  `CTA_SYNC` that NVIDIA added in CUB 1.8.0; on AMD this faulted the GPU. The
  pass also replaces "precise memory" mode, which only masked the race and cost
  about 4 % of frame rate.
- [ZLUDA][zluda-texcache]: legacy texture references keep cached bindings instead
  of rebinding with host-blocking copies (about +13 % average frame rate on the
  Deck). A bound array stays alive until no texture reference shows it.
- [ZLUDA][zluda-texcache]: HIP's legacy `hipTexRefSetArray` overwrote half-float
  array views with UINT16, which broke the smoke; the format is now overridden
  explicitly.
- [dxvk-nvapi][nvapi-discover]: `NvAPI_GPU_CudaEnumComputeCapableGpus` reports
  the adapters matched to `nvcuda` devices [by PCI location][nvapi-pci]. Without it, PhysXDevice64 greys out the
  in-game PhysX option.
- D3D11 interop is off by default; see [D3D interop findings](#d3d-interop-findings).

**Borderlands 2**
- [zluda-wine][zluda-wine]: the 32-bit bridge was missing the cache and
  shared-memory configuration hints. `cuCtxSetCacheConfig` returned "not
  supported" and PhysX stopped after about 260 kernels at High. The hints are
  now accepted as no-ops.
- Title setup: WoW64 mode, plus the PhysX System Software. `Launcher.exe` is replaced
  with `Borderlands2.exe` and `-NoSplash` is added, so the game starts directly.

**FluidMark**
- [ZLUDA][zluda-war]: the same barrier pass also covers shared-memory
  write-after-write races. FluidMark's PhysX runtime (`PhysXCore.dll` 2.8.4.12,
  CUDPP `scan4`) zero-pads and writes per-warp totals to shared memory without a
  barrier between them, which faulted the GPU on AMD.

**Just Cause 2**
- [ZLUDA legacy PTX series][zluda-legacy]: the game ships cudart 2.3 kernels
  (PTX 1.4, `sm_10`). The series adds or changes:
  - legacy texture declarations and signed selections;
  - pitched memory bound to legacy texture references;
  - typed globals in 32-bit modules;
  - truncated 16-bit special-register reads;
  - removal of functions unreachable from kernels;
  - padded 2D and 1D texture coordinates;
  - the legacy `map_f64_to_f32` target option.
- [zluda-wine][zluda-wine-pe32]: 32-bit forwarding of legacy modules, kernel
  launches and pitched texture bindings. Also the D3D10 entry points
  (`cuD3D10GetDevice`, `cuD3D10CtxCreate`, resource registration and mapping).
- Launch option `ZLUDA_WINE_INTEROP=1 %command%` for the Bokeh filter and GPU
  water; see [D3D interop findings](#d3d-interop-findings).
- [zluda-wine][zluda-wine-poll]: the 32-bit D3D10 relay checks GPU completion
  with a Direct3D event query. It spins and yields for up to 1 ms, then sleeps
  between checks if the query is still pending. In a matched Steam Deck
  comparison on the earlier `799caed8` tool (ZLUDA `39ef5ce9`), this bridge DLL
  was tested against the previous relay `7603d1bb`, one measured window per
  setting. With Bokeh and GPU water on, average FPS rose 13.1 %, the 1 % low
  7.8 % and FPS per watt of APU package power 6.4 %. With GPU water alone, FPS
  per watt fell 10.4 %.
- `ZLUDA_WINE_INTEROP_TIMING=1` enables per-phase D3D10 relay timings. Set
  `ZLUDA_WINE_CALL_LOG` to a writable path to capture them in the bridge's
  `<path>.<pid>` call log; they go to stderr if the log is unavailable. Timing
  is off by default.

**Mafia II**
- [Wine `ntdll`][wine-steamclient]: CEG titles run with `WINESTEAMNOEXEC=1`, so
  every call into the game's `steamclient.dll` faults and is redirected to
  lsteamclient. In WoW64 mode the redirect skipped restoring the 32-bit `%fs`
  selector, and the game crashed on its first TEB access. The patch restores the
  thread state.
- Title setup: WoW64 mode.

**Mirror's Edge**
- Title setup: WoW64 mode, plus the PhysX System Software. Once the system
  PhysX core is installed, the PhysX DLLs bundled with the game are moved aside
  (as `.bak`) so the installed runtime is used. Without the system core, the
  bundled DLLs stay in place or are restored.

**The Bureau: XCOM Declassified (WIP)**
- Runs in Valve's default classic 32-bit mode with ZLUDA off, and reaches the
  campaign menu. In WoW64 mode with ZLUDA on, it exits before the menu.
- Its bundled PhysX 2.8.4.8 and APEX GPU kernels are NVIDIA machine code
  without PTX, which ZLUDA cannot translate, so PhysX runs on the CPU.

**All games**
- [ZLUDA][zluda-primary]: runtime-owned primary contexts keep their flags and
  retain counts.
- [ZLUDA][zluda-contexts]: destroying a primary context is rejected, and
  destroyed handles are detached.
- [ZLUDA][zluda-runtime]: native calls preserve Wine's signal state.
- [ZLUDA][zluda-runtime] Steam Deck defaults: `HSA_ENABLE_SDMA=0` and
  `GPU_MAX_HW_QUEUES=2`.

### D3D interop findings

Arkham Knight (D3D11) and Just Cause 2 (D3D10) share Direct3D resources with
CUDA. ROCm 7.2 on Linux has no route for zero-copy sharing:
- External semaphore import is not implemented.
- dma-buf import into a HIP array ignores the Vulkan driver's (RADV) tiling.

zluda-wine therefore implements interop as a CPU copy. It is
[off by default][zluda-wine-interop]; `ZLUDA_WINE_INTEROP=1` enables it for
D3D10 and D3D11.

**Arkham Knight, D3D11.** APEX treats interop as optional: when registration
fails, it falls back to its own non-interop `writeBuffer()` path.

| | Copy interop on | Off (default) |
|---|---|---|
| Smoke and paper debris | Rendered | Rendered |
| Average FPS | Baseline | +2.4 % |
| 1 % lows | Baseline | +11 % |

The copy's cost was not the bytes moved. About 83 % of it was waiting for the
D3D map while holding the game's `ID3D10Multithread` lock, around 15 ms per
frame.

**Just Cause 2, D3D10.** The game uses the D3D10 interop API directly for the
Bokeh filter and GPU water. With `ZLUDA_WINE_INTEROP=1` the whole chain
succeeds:
- device and context creation;
- 4 resource registrations;
- 15,824 map/unmap pairs in one run;
- 67,252 kernel launches in the same run.

The water simulation also has a host-copy fallback in the game itself.

Building
--------

This branch builds the complete ZLUDA tool with Proton's own build system.
After `git submodule update --init --recursive`, hydrate only the Linux bitcode:
`git -C zluda lfs pull --include='llvm_zluda/src/device-libs/ockl.bc,ptx/lib/*.bc'`.
Run `make -j3 build_name=Proton-ZLUDA zluda`, followed by
`make -j3 build_name=Proton-ZLUDA redist`; the output includes the native backend,
ROCm runtime and the matching Wine bridge. Downloads are pinned in
`make/zluda-deps.json`; no separate packaging checkout is needed. An out-of-tree
`configure.sh --build-name=Proton-ZLUDA` followed by `make -j3 zluda` and then
`make -j3 redist` also works. Build the native component first to keep its
three compiler jobs separate from Proton's other parallel targets.
Budget 3–5 hours for a cold build and about 50 GiB of free space after the SDK pull.
The feature workflow builds with three jobs, runs `make zluda-smoke`, and
executes the installed launcher through `make zluda-launcher-smoke`.
Off-mode CUDA stubs come from the same Wine build, with their complete module
sources checked against pinned Valve hashes. Installation verifies Wine's own
output after Proton's normal strip step. The manifest binds both architectures
and private prefix copies to those build hashes.

Steam supplies its usual external media libraries; CPU CI uses the FFmpeg libraries
already built by Proton as a private test dependency. GPU operation and the real
Steam handshake require a Steam Deck check.


Upstream Proton
---------------

Everything not described above is Valve's Proton. For its introduction, the
general build environment, debugging and runtime options, see Valve's README at
the [base commit][valve-readme].

[valve-readme]: https://github.com/ValveSoftware/Proton/blob/bc896217ffcd67f892f952b010f898fe7bd0f0a1/README.md
