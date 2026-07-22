# ShaderImporter

Resolume FFGL plugin that loads [Shadertoy](https://www.shadertoy.com/)-style GLSL and binds live knobs.

| | |
|---|---|
| In Resolume | **ShaderToy v4** (`STO4`) |
| Host | Arena / Avenue **6+**, 64-bit Windows |
| Version | [VERSION](VERSION) · [Releases](https://github.com/joshuagwatts/ShaderImporter/releases) |

## Download / install

1. Get the latest **Windows zip** from [Releases](https://github.com/joshuagwatts/ShaderImporter/releases/latest).
2. Unzip → run **`ShaderImporter-Setup.exe`**.
3. Quit Resolume fully → reopen → add source **ShaderToy v4**.

That same zip is what you upload to Gumroad.

## Load shaders

Shaders come from [Shadertoy](https://www.shadertoy.com/). Save the Image-pass GLSL as a `.glsl` or `.txt` file, then use **Sample**, **Browse**, or **Paste path** in the plugin.

See [docs/HOW-TO-LOAD.txt](docs/HOW-TO-LOAD.txt).

## Repo

```
plugin-src/     Plugin source snapshot
payload/        Built DLL + sample GLSL
installer/      Windows installer source
dist/           Built Setup.exe + customer zip
docs/           How-to + compatibility
```

## Rebuild installer

```powershell
Copy-Item C:\Users\joshu\ffgl\binaries\x64\Release\ShadertoyLoader4.dll payload\windows\ -Force
powershell -ExecutionPolicy Bypass -File installer\windows\Build-ShaderImporterBeta_2v.ps1
```

## License

Beta — all rights reserved. Sample GLSL is for testing; respect each shader’s Shadertoy license if you redistribute individual looks.
