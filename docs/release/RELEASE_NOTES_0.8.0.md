# Afterglow 0.8.0 (draft, not released)

The same text serves the GitHub release and the Nexus page. Do not link to NVIDIA's file on Nexus: its rules forbid links to files that cannot be hosted there.

## Experimental features

**Path tracing and neural rendering are experimental.** Both are off by default. They are heavy, can show noise or glitches, and may change in later
versions. If something looks wrong, switch them off first (F10) and say in your report whether they were on.

- **Path tracing (experimental)**: light is followed over up to eight bounces. F10 > Path Tracing.
- **Neural rendering (experimental)**: a neural network redraws the finished picture. Radeon RX 7000 cards on Linux (Proton) with FSR. Tested on one card, an RX 7900 XTX.
  It needs data from NVIDIA's own file, which is not in the download. F10 > Neural Rendering.
