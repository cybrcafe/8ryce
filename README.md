# 8ryce - the unofficial Bryce 8 update

**Early alpha | Public source v0.14 | Verified development checkpoint v0.92 | Windows x64**

8ryce is the unofficial Bryce 8 preservation update: an independently implemented compatibility and modernization project for DAZ 3D Bryce 7.1 Pro. The goal is to preserve Bryce's original workflow, scene behavior and appearance as faithfully as possible while supporting native 64-bit execution, multicore CPU rendering and GPU-accelerated rendering.

This is **not** an official Bryce release, a complete replacement, a port of DAZ's original source code, or a distribution of Bryce. The project is in early alpha; the editor and rendering still have substantial compatibility gaps. 

## Bring your own licensed Bryce copy

- You must own a legitimate copy of Bryce 7.1 Pro, including your own installation media/files and valid serial number (CD key). Install and register it normally using DAZ's own process.
- 8ryce reads the original UI artwork, presets and other data locally from your own installation; it does not supply these files or activate Bryce. Do not upload or share your installation, serial number, presets, or other proprietary assets here.
- This repository contains only 8ryce's independently implemented source and documentation, including screenshots of the development build. It does not distribute original Bryce executables, DLLs, standalone artwork, presets, example scenes with proprietary data, decompiler dumps, license keys, or prebuilt binaries. The screenshots show artwork loaded at runtime from a licensed local installation; they are documentation, not redistributable runtime assets.
- Bryce and related product names belong to their respective owners. 8ryce is an independent, unofficial project and is not affiliated with or endorsed by DAZ 3D.

## Development progress map

**December 31, 2026 — v0.92 development checkpoint.** The public source snapshot remains v0.14. Later development builds are not available for download yet.

![8ryce v0.92 progress map: 98 working-core, 22 partial, 15 outstanding, 9 unverified](docs/media/8ryce-v0.92-progress-grid.svg)

[Machine-readable checklist](docs/8ryce-v0.92-checklist.json) · [Previous v0.76 matrix](docs/media/8ryce-v0.76-progress-grid.svg) · [v0.15 matrix](docs/media/8ryce-v0.15-progress-grid.png)

The 144 tiles are the same curated, unweighted checklist as v0.15. **Working core** means tested on representative cases, not complete original-Bryce parity. Partial items have limitations; outstanding and unverified items have not been demonstrated in the reviewed checkpoints. Counts are not a percentage of the original program.

### Recent development milestones

| Area | Verified progress in private development |
| --- | --- |
| Lighting and GPU rendering (v0.16–0.19) | GPU soft shadows, ambient occlusion, multi-bounce True Ambience, HDRI / image-based illumination and BR7 HDRI round trips. |
| Atmosphere and DTE (v0.19–0.31) | GPU smoke, volumetric density, cloud slabs and procedural density links; improved cloud and smoke agreement with original Bryce. |
| Terrain and optics (v0.35–0.41) | Procedural terrain textures and bump, glass/water paths, secondary daylight and improved nested Boolean difference and metallic reflections. |
| Native editor and labs (v0.32–0.70) | Nested selection and transforms, multi-selection editing, group materials, scene timing, placement and alignment, terrain brushes and heightfield pictures, live Sky & Fog controls, Solo Mode, marquee and family selection, object locking, shared pivots and clipboard operations. |
| Native object animation (v0.74–0.76) | Separate moving objects render on the RTX 3070 Ti; key navigation, insertion/removal, undo/redo and separate position-channel preservation tested against Bryce 7.1. Original Bryce reopens the modified BR7 files. |
| Native transforms and animation (v0.77–0.85) | Uniform and independent-axis scaling, native rotation keys, Auto-Key for eligible objects, numeric transform editing, 14 resize handles, and independently keyed newly created primitives. Controlled animation records survived original Bryce round trips. |
| Cross-scene clipboard (v0.86–0.88) | Static primitive, terrain, group, picture-mapped mesh and light-rig transfer. Original Bryce preserved representative terrain samples, image/UV data and radial-light gradient/control data. More complex dependencies and animated objects remain limited. |
| Camera editing and memory (v0.89–0.92) | Seven static camera memory slots, correct active view on reopen, static Camera & 2D Projection dialog with numeric position, rotation and field-of-view edits. Original Bryce preserved all 16 camera records in the controlled v0.92 reopen/resave fixture. |

**v0.92 validation:** 40 reconstructed-renderer regression images matched the previous baseline byte-for-byte, 1,536 viewport checks and 61 earlier scene-save tests passed. These regressions are not claims that the original Bryce renderer is pixel-identical. A native Bryce reopen/resave separately preserved the 16 camera records.

### Remaining work

Original UI and workflow fidelity (including camera pivot, origin, pan and scale), Tree Lab, metaballs, remaining Picture Editor functionality, complex scene/texture compatibility, camera/light/material animation, full animation render workflow, exact optics and atmospheric fidelity, large-scene memory validation and hardware coverage. Development prioritizes the largest parity gaps first, then progressively narrows mismatches. Version numbers are engineering checkpoints, not completion percentages.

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

The table above describes the older public source, not the current private development build. In one verified v0.14 scene, the RTX 3070 Ti rendered 9,728 triangles (4,352 UV-mapped), using two bitmap textures. Visual texture placement compared closely; lighting, shadows and sky do not yet match.

## Roadmap to 1:1 parity

1. Complete the remaining native animation workflows, including original timeline, keyframes and camera paths.
2. Close the largest gaps in original controls, viewport interaction, modeling tools and labs.
3. Expand BR7 compatibility using increasingly complex original projects.
4. Refine existing original material, lighting, terrain, optics and atmospheric behavior against reference renders.
5. Validate memory scalability, multicore and GPU performance, stability and broad compatibility.

1.0 means verified original Bryce workflows, scene compatibility and rendering fidelity with 64-bit execution, multicore CPU and GPU acceleration. Only small quality-of-life improvements for UI scaling and CPU/GPU configuration are planned. New creative features beyond that preservation scope are not the goal of 8ryce. Native Linux and macOS ports are longer-term goals after Windows fidelity, not available builds. All platforms will require the user's own legitimately licensed Bryce installation and content.

## Build and run

This is a **source snapshot**, not a ready-to-run installer or complete mod release. It builds independently, but running the alpha requires your own licensed installation plus privately created BR7 starter/template scenes. The developer's test scenes and original Bryce assets are not distributed.

See [local setup and private fixtures](docs/LOCAL-SETUP.md) for Windows build requirements, local-only setup, controls and known limitations. Work on copies of your scenes; keep Bryce 7.1 for production and reference. The source does not replace or patch your original Bryce installation.

## Contributions and reports

Issues about reproducible compatibility gaps, crashes or mismatched behavior are welcome. Include the alpha version, Windows version, CPU/GPU, steps and an original description or non-sensitive screenshot. Never include licensed installation files, keys, proprietary source or unlicensed content. Keep test scenes private unless you own all content and have the rights to share it.

No open-source license has been selected for this early-alpha snapshot. Publication does not grant permission to distribute third-party Bryce content.

