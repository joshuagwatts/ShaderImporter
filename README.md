# ShaderImporter

Resolume FFGL plugin that loads [Shadertoy](https://www.shadertoy.com/)-style GLSL and binds live knobs.

| | |
|---|---|
| In Resolume | **ShaderToy v4** (`STO4`) |
| Host | Arena / Avenue **6+** |
| Platforms | **Windows** + **Mac** (64-bit) |
| Version | [VERSION](VERSION) · [Releases](https://github.com/joshuagwatts/ShaderImporter/releases) |

## Download / install

Get the latest zip from [Releases](https://github.com/joshuagwatts/ShaderImporter/releases/latest):

| OS | File |
|---|---|
| Windows | `ShaderImporter-Windows.zip` → run **ShaderImporter-Setup.exe** |
| Mac | `ShaderImporter-Mac.zip` → run **`./install.sh`** in Terminal |

Then quit Resolume fully → reopen → add source **ShaderToy v4**.

Ignore anything labeled **Source code** on the release page.

## Use

1. **Browse** or **Paste path** to a Shadertoy Image-pass `.glsl` / `.txt`
2. **Params**: Preset (author defaults) or Custom (edit knobs)
3. Optional live edit: open **Knobs** → **Live GLSL** → **Apply code**  
   (typing alone does not recompile — only Apply does; failed Apply keeps the last good shader)

## Repo

```
plugin-src/     Plugin source
vendor/         FFGL SDK (for Mac CI build)
payload/        Windows DLL (+ optional test GLSL)
installer/      Windows + Mac installers
dist/           Built Windows Setup.exe + zip
docs/           How-to + compatibility
```

## Rebuild Windows installer

```powershell
Copy-Item C:\Users\joshu\ffgl\binaries\x64\Release\ShadertoyLoader4.dll payload\windows\ -Force
powershell -ExecutionPolicy Bypass -File installer\windows\Build-ShaderImporterBeta_2v.ps1
```

Mac `.bundle` builds on GitHub Actions (see `.github/workflows/build-mac.yml`).

## License

Beta — all rights reserved. Respect each shader’s Shadertoy license if you redistribute individual looks.
