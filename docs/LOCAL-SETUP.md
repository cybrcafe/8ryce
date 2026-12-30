# Local setup (early alpha, v0.14)

## Requirements

- Windows x64, legitimate installed and registered Bryce 7.1 Pro, and your own valid serial/CD key. 8ryce neither provides nor bypasses registration.
- Visual Studio 2022 Build Tools, C++ desktop workload and Windows SDK 10.0.26100.0. `src/build.cmd` uses the standard Build Tools and SDK installation paths; adjust them locally if yours differ.
- Git for Windows x64 (the current scene reader uses its installed zlib1.dll at `C:\Program Files\Git\mingw64\bin\zlib1.dll`).
- A supported OpenCL driver/runtime for hardware rendering. CPU fallback is available.

## Compile

Run from a fresh checkout in a Windows terminal:

```powershell
.\src\build.cmd
```

Output: `Editor64.exe` and `lib\BryceCore64.lib`. Build intermediates are ignored by Git. The build script refuses to overwrite an existing executable; use a separate build checkout or move your own locally built executable aside.

## Private runtime files

The alpha reads the Bryce `Data` directory from the user's local installation. Its default detection is `C:\Program Files (x86)\DAZ 3D\Bryce7\Data`. If you installed elsewhere, use `--data` with the actual Data directory.

The current editor also depends on BR7 starter/template scenes derived from the user's own installation. They are deliberately **not** shipped. Create them in your licensed original Bryce, save them in a private local `examples` directory next to your compiled editor, and never commit that directory. The following is an initial setup guide; fixture construction has not been validated on a fresh third-party installation, and some alpha workflows may need additional scene/material records.

| Local filename | Contents expected by v0.14 |
| --- | --- |
| Default.br7 | Original new-scene baseline, with the default ground plane. |
| Primitives.br7 | Flat scene with one each of ground plane, sphere, torus, cylinder, cube, pyramid, cone, 2D disk/face and terrain, with valid material records. Used as object templates. |
| Cloud Plane.br7 | Original Bryce cloud plane with its valid material. |
| Glasswater.br7 | Water plane with a transparent/refraction/reflection material and linked wave bump texture (the internal reference uses Caribbean Resort / Waves2). |
| LampLibrary.br7 | Radial, round/square spot and round/square parallel light templates, in a flat scene. |

Use your own existing compatible BR7 scene explicitly when launching instead of the non-distributed demo `Enamel.br7`:

```powershell
.\Editor64.exe --data 'C:\Program Files (x86)\DAZ 3D\Bryce7\Data' --scene 'C:\path\to\your-own-scene.br7'
```

This source-only snapshot is not a turnkey user release. A repeatable local fixture bootstrap is a remaining packaging task; the development build had a private template library. Missing templates or unsupported records may prevent launch or certain operations.

## Current controls

- F9: render preview / return to editor; F8: device and ray diagnostics; F7: OpenCL GPU / multicore CPU.
- Ctrl+O: open an existing BR7; Ctrl+S: save a new copy, not overwrite the original.
- Ctrl+I: import OBJ (local MTL and RGB bitmap textures); Shift-click objects to multi-select; Ctrl+G / Ctrl+U: group / ungroup.
- A: attributes; M: Materials Lab; K: Sky Lab; E on supported terrain/light: editor/lab.
- Right drag: orbit; middle drag: pan; F: fit; Home: restore recorded view.
- Ctrl+Shift+R: document-size PNG render; Ctrl+Shift+P: preview PNG.
- Space: cloud playback; comma/period: step frames. This is not the full Bryce animation system.

Actual interaction and numerous controls remain incomplete. Some elements only display the installed artwork and do not yet respond. Complex BR7 records, nested optics, shadow/lighting fidelity, animation and material channels require further work. Keep original files intact and compare in Bryce 7.1.

The developer's test scenes, comparison captures and proprietary runtime assets are private, not prerequisites supplied by this repository. The included source test programs may require privately generated fixture variants beyond the table.

