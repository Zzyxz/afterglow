# Building the plugin on Linux

Builds the F4SE plugin `Afterglow.dll` ([`plugin/`](../../plugin/README.md)), the renderer module alone (`f4rhi.dll`, for the tests) and the
offline tests with clang-cl and dxc in a container. No game file is needed, and `Fallout4.exe` is neither read nor changed.
Used on Fedora 45 with Podman.

Nothing third-party is included. Make a toolchain folder next to this repository; each item has its owner's licence:

| Folder | What |
|---|---|
| `sdk/crt`, `sdk/sdk` | Microsoft's C++ runtime and Windows SDK headers and libraries, x64, in the layout `xwin splat` makes |
| `dxc_linux` | Microsoft's DirectXShaderCompiler for Linux (`bin/dxc`, `lib`) |
| `fxc` | `fxc.exe` and `d3dcompiler_47.dll` from the Windows SDK, for the GGX table |
| `fsrsdk` | AMD's FidelityFX SDK 2.4 |
| `xesssdk` | Intel's XeSS SDK 3.0.2 (optional: without it the build has no XeSS) |
| `dlsssdk` (may be left out) | from NVIDIA's DLSS SDK 310.9: `include/`, `lib/nvsdk_ngx_s.lib` (its `lib/Windows_x86_64/x64`), `rel/nvngx_dlss*.dll`, `LICENSE.txt`. Using it means accepting that licence |
| `nvapi` (may be left out) | from https://github.com/NVIDIA/nvapi (MIT): the `nvapi*.h` files, `License.txt`, `amd64/nvapi64.lib` |

With `<parent>` the folder that holds both this repository (`afterglow`) and `toolchain`:

    podman build -t f4rt-build afterglow/devtools/linux
    podman run --rm -v <parent>:/w:z f4rt-build python3 -I /w/afterglow/devtools/linux/ggx_table.py /w/afterglow /w/toolchain
    podman run --rm -v <parent>:/w:z f4rt-build python3 -I /w/afterglow/devtools/linux/build_linux.py /w/afterglow /w/toolchain

The result is `rhi/out/Afterglow.dll`, without NRD, with DLSS when `dlsssdk` is there (`F4DLSS=0` leaves it out) and with Reflex when `nvapi` is there (`F4NVAPI=0` leaves it out). `plugin/package.sh` packs it for a mod manager.
