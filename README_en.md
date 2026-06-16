# Blur / Mosaic Filter for OBS

A single GPU-based **blur & mosaic real-time effect** filter for OBS Studio. Add one filter to any
source and apply a blur or various mosaics (square, triangle, hexagon, crystallize, dots). You can
also confine the effect to a masked region so only part of the image is affected. Runs in real time.

- Author: **@toritan**
- Platform: **Windows** (built against OBS 31.1.1, runs on OBS 30.0+)
- Target input: up to Full HD (1920×1080)
- Japanese README: [README.md](README.md)
- Spec: [docs/SPECIFICATION.md](docs/SPECIFICATION.md)

## Features

A single "Blur / Mosaic Filter" — pick one **Effect Type** at the top:

| Type | Description |
|------|-------------|
| Blur (Gaussian) | Normal gaussian blur (smooth even at large radius) |
| Blur (Motion) | Directional/motion blur with an **angle** |
| Mosaic (Square) | Standard square mosaic |
| Mosaic (Triangle) | Equilateral-triangle tiles |
| Mosaic (Hexagon) | Hexagonal tiles |
| Mosaic (Crystallize) | Random stained-glass look (Voronoi), with a **randomness** control |
| Dot | Color-halftone style dots, with **angle** and **background** options |

- **Basic**: size / aspect ratio (symmetric slider centred at 0) / blend (0 = original … 1 = processed).
- **Color correction** (applied to the processed image): brightness / contrast / saturation / hue / gamma.
- **Mask**: build a target region from ellipse/rectangle objects (up to 16, add/remove). Supports
  base inversion, a single overall mask blur, and a mask preview. The effect + color correction apply
  only inside the mask.

## Usage

1. Right-click a source → **Filters**
2. Under **Effect Filters**, click **+** → **Blur / Mosaic Filter**
3. Choose an **Effect Type** and adjust **Size**, etc.

### Masking part of the image

1. Turn on **Enable Mask** under **Mask**
2. To affect only a region, turn on **Invert Base (whole-area off)** and add the region with **mask objects**
3. Per object, set **Shape** (ellipse/rectangle), **Mode** (add/remove), position (top-left X/Y), width, height
4. Use **Show Mask** to inspect the region in greyscale (turn off when done)
5. **Mask Blur** softens the edges

## Build & Install (Windows)

Requires Visual Studio 17 2022 and CMake. Use the `build.bat` one level above the repo, or the manual steps:

```bat
cmake -S . -B build_x64 -G "Visual Studio 17 2022" -A x64 -DENABLE_FRONTEND_API=OFF -DENABLE_QT=OFF
cmake --build build_x64 --config RelWithDebInfo
cmake --install build_x64 --prefix release --config RelWithDebInfo
```

Copy the built DLL and `data/` into the OBS install (run PowerShell as Administrator):

```powershell
$rel = "release\obs-toritan-blur-filter"
Copy-Item "$rel\bin\64bit\obs-toritan-blur-filter.dll" "C:\Program Files\obs-studio\obs-plugins\64bit\" -Force
New-Item -ItemType Directory -Force "C:\Program Files\obs-studio\data\obs-plugins\obs-toritan-blur-filter" | Out-Null
Copy-Item "$rel\data\*" "C:\Program Files\obs-studio\data\obs-plugins\obs-toritan-blur-filter\" -Recurse -Force
```

> **Notes**:
> - OBS (Windows) loads plugins from the OBS install dir (`%APPDATA%\obs-studio\plugins\` is not scanned).
> - `data/effects/blur.effect` is a **separate data file** from the DLL — always copy it alongside the DLL on updates.
> - OBS **loads an effect only when the filter is created** — restart OBS (or re-add the filter) after replacing files.
> - Copying the DLL fails while OBS is running (file lock). **Close OBS first.**

## Layout

```
src/plugin-main.c        Module entry (filter registration)
src/blur-filter.c/.h     obs_source_info: lifecycle / render pipeline / UI / mask
src/blur-params.c/.h     Parameter table (drives defaults and UI)
data/effects/blur.effect Shader (per-type + mask + composite + color-grade techniques)
data/locale/*.ini        UI strings (ja-JP / en-US)
```

Rendering is GPU-based (process → build/blur mask → color correction → composite over the original).
See spec sections 5 and 7 for details.

## License

GPL-2.0-or-later (see `LICENSE`).

## Disclaimer

A hobby project by an individual. **No warranty, no support** (issues/requests may go unanswered). Use at your own risk.
