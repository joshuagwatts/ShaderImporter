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

1. Download **`ShaderImporterBeta_2v-Windows.zip`** from [Releases](https://github.com/joshuagwatts/ShaderImporter/releases).
2. Unzip the folder.
3. Double-click **`INSTALL.cmd`** (Command Prompt installer — copies the DLL; no PowerShell).
4. Fully quit Resolume → reopen Resolume 6+.
5. Add source **ShaderToy v4** → **Sample → Apollonian** or **Paste path** to a Shadertoy `.glsl` / `.txt`.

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
