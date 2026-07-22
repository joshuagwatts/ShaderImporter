# ShaderImporter (Beta 2v)

FFGL plugin for **Resolume Arena / Avenue 6+** that loads [Shadertoy](https://www.shadertoy.com/)-style GLSL and binds live knobs to the shader’s parameters.

| | |
|---|---|
| Plugin in Resolume | **ShaderToy v4** (`STO4`) |
| Windows installer | `ShaderImporterBeta_2v.exe` |
| Host support | Resolume 6 / 7+ · 64-bit only |
| Current version | See [VERSION](VERSION) / GitHub Releases |

## How people get it

1. **You** upload the Windows zip to **Gumroad** (or attach a GitHub Release).
2. **They** download → run the installer → restart Resolume → add **ShaderToy v4** as a source.
3. **Shaders** come from **Shadertoy** (download / copy a shader’s Image-pass GLSL into a `.glsl` or `.txt` file), then load via **Sample**, **Browse**, or **Paste path**.

Gumroad = your storefront for the plugin zip.  
Shadertoy = where the visual shaders come from.

## Quick start (testers)

1. Download **`ShaderImporterBeta_2v-Windows.zip`** from [Releases](https://github.com/joshuagwatts/ShaderImporter/releases) (not random source files).
2. Unzip → open **READ-ME-FIRST.txt** → run **`ShaderImporterBeta_2v.exe`** (or `Install ShaderImporter.bat`).
3. Restart Resolume completely.
4. Add source **ShaderToy v4**.
5. Set **Sample → Apollonian** or **Paste path** to a Shadertoy `.glsl` / `.txt`.

> Developer-only: `installer/windows/*.ps1` rebuilds the EXE. End users should never run PowerShell scripts from this repo.

See [docs/HOW-TO-LOAD.txt](docs/HOW-TO-LOAD.txt) and [docs/COMPATIBILITY.txt](docs/COMPATIBILITY.txt).

## Repo layout

```
plugin-src/ShadertoyLoader4/   # Plugin source snapshot (versioned here)
payload/windows/               # Built ShadertoyLoader4.dll
payload/shaders/               # Sample GLSL (Shadertoy-style demos)
installer/                     # Windows + Mac installer sources
dist/                          # Built .exe / .zip (also attached to GitHub Releases)
```

## Rebuild Windows installer

```powershell
# After rebuilding ShadertoyLoader4.dll in your FFGL tree:
Copy-Item C:\Users\joshu\ffgl\binaries\x64\Release\ShadertoyLoader4.dll payload\windows\ -Force
powershell -ExecutionPolicy Bypass -File installer\windows\Build-ShaderImporterBeta_2v.ps1
```

## Version

See [VERSION](VERSION). Git tags / GitHub Releases track shipped betas.

## License / credits

Plugin code: yours (beta).  
Sample looks are Shadertoy-style demos for testing; respect each shader author’s Shadertoy license when redistributing individual shaders.
