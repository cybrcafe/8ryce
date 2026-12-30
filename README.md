# 8ryce - the unofficial Bryce 8 update

**Early alpha | Public source v0.14 | Development build v0.15 | Windows x64**

8ryce is the unofficial Bryce 8 preservation update: an independently implemented compatibility and modernization project for DAZ 3D Bryce 7.1 Pro. The goal is to preserve Bryce's original workflow, scene behavior and appearance as faithfully as possible while supporting native 64-bit execution, multicore CPU rendering and GPU-accelerated rendering.

This is **not** an official Bryce release, a complete replacement, a port of DAZ's original source code, or a distribution of Bryce. The project is in early alpha; the editor and rendering still have substantial compatibility gaps. New creative features belong in the separate MarchField project, not 8ryce.

## Bring your own licensed Bryce copy

- You must own a legitimate copy of Bryce 7.1 Pro, including your own installation media/files and valid serial number (CD key). Install and register it normally using DAZ's own process.
- 8ryce reads the original UI artwork, presets and other data locally from your own installation; it does not supply these files or activate Bryce. Do not upload or share your installation, serial number, presets, or other proprietary assets here.
- This repository contains only 8ryce's independently implemented source and documentation, including screenshots of the development build. It does not distribute original Bryce executables, DLLs, standalone artwork, presets, example scenes with proprietary data, decompiler dumps, license keys, or prebuilt binaries. The screenshots show artwork loaded at runtime from a licensed local installation; they are documentation, not redistributable runtime assets.
- Bryce and related product names belong to their respective owners. 8ryce is an independent, unofficial project and is not affiliated with or endorsed by DAZ 3D.

## Development progress map

**Development build v0.15 (December 30, 2026)** — the public source snapshot is still v0.14. The color-coded map below is a curated, unweighted checklist, not an exhaustive count of original Bryce functions.

![8ryce v0.15 progress map: 81 working-core items, 31 partial, 23 outstanding, 9 unverified](docs/media/8ryce-v0.15-progress-grid.png)

[Machine-readable checklist (JSON)](docs/8ryce-v0.15-checklist.json)

The v0.15 development build added GPU alpha masks/transparency, picture-driven bump, specularity and reflection maps, colored specular/transmission channels and masked shadows. Materials Lab editing and undo were verified. Exact brightness and complex blending are still incomplete. GPU soft shadows and ambient occlusion are next.

## Development screenshots

These are genuine captures and renders from 8ryce **v0.15**, not mockups or screenshots of stock Bryce. The RTX 3070 Ti rendered the landscape previews through OpenCL. They demonstrate working features, not final visual parity.

**Native editor - terrain wireframe and original-style interface**

![8ryce editor showing an eroded terrain and sphere in wireframe](docs/media/editor-v015.jpg)

| GPU terrain and water | GPU terrain and optics |
| --- | --- |
| ![8ryce Glasswater GPU preview](docs/media/water-v015.jpg) | ![8ryce Eroded Ridge GPU preview](docs/media/terrain-v015.jpg) |
| Procedural terrain, reflective water and glass | 512 x 512 heightfield and optical sphere |
| ![8ryce Dawn GPU preview](docs/media/sky-v015.jpg) | ![8ryce Filigree GPU render](docs/media/filigree-v015.jpg) |
| Two-layer sky and atmospheric materials | v0.15 bitmap alpha, material channels and masked shadow |

The UI shown here is still in active reconstruction; not every visible control is functional. The original artwork is supplied by the user's own installed Bryce.

## Public source v0.14 capability summary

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

