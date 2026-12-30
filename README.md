# 8ryce

**Early alpha � v0.14 � Windows x64 � Unofficial Bryce 7.1 preservation mod**

8ryce is an independently implemented compatibility and modernization project for DAZ 3D Bryce 7.1 Pro. The goal is to preserve Bryce's original workflow, scene behavior and appearance as faithfully as possible while supporting native 64-bit execution, multicore CPU rendering and GPU-accelerated rendering.

This is **not** an official Bryce release, a complete replacement, a port of DAZ's original source code, or a distribution of Bryce. The project is in early alpha; the editor and rendering still have substantial compatibility gaps. New creative features belong in the separate MarchField project, not 8ryce.

## Bring your own licensed Bryce copy

- You must own a legitimate copy of Bryce 7.1 Pro, including your own installation media/files and valid serial number (CD key). Install and register it normally using DAZ's own process.
- 8ryce reads the original UI artwork, presets and other data locally from your own installation; it does not supply these files or activate Bryce. Do not upload or share your installation, serial number, presets, or other proprietary assets here.
- This repository contains only 8ryce's independently implemented source and documentation. It does not contain original Bryce executables, DLLs, artwork, presets, example scenes with proprietary data, decompiler dumps, license keys, or prebuilt binaries.
- Bryce and related product names belong to their respective owners. 8ryce is an independent, unofficial project and is not affiliated with or endorsed by DAZ 3D.

## Progress

| Area | Current alpha status |
| --- | --- |
| Native x64 | Working independently; larger address space. A real >4 GiB workload has not yet been validated, and some BR7 offsets remain 32-bit. |
| Multicore CPU | Working; used for rendering and terrain calculations. |
| GPU | Hardware OpenCL ray tracing verified on RTX 3070 Ti; CPU fallback available. |
| Editor and viewport | Substantial reconstruction, but controls and overall UX remain incomplete and are not yet 1:1. |
| BR7 scenes | Partial opening, save-copy round trips and editing; unsupported records and animation remain risks. |
| Scene primitives, cameras, terrains | Core creation, editing, cameras, terrain sculpting and GPU terrain traversal working. |
| Water and optics | Reflections, refraction and wave normals working on supported geometry; complex optical effects incomplete. |
| Sky and atmospherics | Sun, fog, haze, two cloud layers, preview playback and partial Cloud Slabs/volume materials. |
| Local lights | Core radial/spot/parallel lights and approximate shadows; advanced modes incomplete. |
| Meshes and CSG | OBJ/MTL import, groups, basic union/subtraction/intersection; limitations remain. |
| Materials | Core Materials Lab and Deep Texture Editor, procedural presets, bitmap RGB textures, UVs, point/bilinear sampling. Alpha, bump and complex texture networks incomplete. |
| Animation | Cloud preview clocks and export only; original object/camera keyframe workflows largely outstanding. |
| Rendering fidelity | Independent shading approximations. Not yet a pixel-accurate Bryce renderer. |

Engineering estimates from the v0.14 development review: **25-35% overall**, x64 architecture 85-90%, GPU feature coverage 55-65%, original editor functionality 35-45%. These are rough estimates, not measured completion percentages. In one verified v0.14 scene, the RTX 3070 Ti rendered 9,728 triangles (4,352 UV-mapped), using two bitmap textures. Visual texture placement compared closely; lighting, shadows and sky do not yet match.

## Roadmap to 1:1 parity

1. Remaining existing Bryce material channels and texture editors.
2. Original advanced lighting, soft shadows, image-based lighting and True Ambience.
3. BR7 compatibility with increasingly complex original projects.
4. Timeline, keyframes, camera paths and GPU scene animation.
5. Faithful controls, viewport interactions, modeling tools, trees, metaballs and labs.
6. Original rendering fidelity, memory scalability, performance and compatibility validation.

## Build and run

This is a **source snapshot**, not a ready-to-run installer or complete mod release. It builds independently, but running the alpha requires your own licensed installation plus privately created BR7 starter/template scenes. The developer's test scenes and original Bryce assets are not distributed.

See [local setup and private fixtures](docs/LOCAL-SETUP.md) for Windows build requirements, local-only setup, controls and known limitations. Work on copies of your scenes; keep Bryce 7.1 for production and reference. The source does not replace or patch your original Bryce installation.

## Contributions and reports

Issues about reproducible compatibility gaps, crashes or mismatched behavior are welcome. Include the alpha version, Windows version, CPU/GPU, steps and an original description or non-sensitive screenshot. Never include licensed installation files, keys, proprietary source or unlicensed content. Keep test scenes private unless you own all content and have the rights to share it.

No open-source license has been selected for this early-alpha snapshot. Publication does not grant permission to distribute third-party Bryce content.

