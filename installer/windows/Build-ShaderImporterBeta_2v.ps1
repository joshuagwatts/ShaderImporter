# Builds ShaderImporterBeta_2v.exe (v4 plugin embedded) + Windows zip.
# Does NOT modify C:\Users\joshu\ffgl or older release folders.

[CmdletBinding()]
param()

$ErrorActionPreference = 'Stop'
$Root = Resolve-Path (Join-Path $PSScriptRoot '..\..')
$Cs = Join-Path $Root 'installer\windows\src\ShaderImporterBeta_2v.cs'
$Dll = Join-Path $Root 'payload\windows\ShadertoyLoader4.dll'
$Dist = Join-Path $Root 'dist'
$OutExe = Join-Path $Dist 'ShaderImporterBeta_2v.exe'

if (-not (Test-Path $Dll)) { throw "Missing DLL: $Dll" }
if (-not (Test-Path $Cs)) { throw "Missing source: $Cs" }

$csc = 'C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\MSBuild\Current\Bin\Roslyn\csc.exe'
if (-not (Test-Path $csc)) { throw "csc.exe not found: $csc" }
$fx = 'C:\Program Files (x86)\Reference Assemblies\Microsoft\Framework\.NETFramework\v4.8'

New-Item -ItemType Directory -Force -Path $Dist | Out-Null

$res = @(
  "/resource:`"$Dll`",ShadertoyLoader4.dll"
)
foreach ($s in @('apollonian.glsl','kaleido-raymarch.glsl')) {
  $p = Join-Path $Root "payload\shaders\$s"
  if (Test-Path $p) { $res += "/resource:`"$p`",$s" }
}

$refs = @(
  "/reference:`"$fx\System.dll`"",
  "/reference:`"$fx\System.Core.dll`"",
  "/reference:`"$fx\System.Drawing.dll`"",
  "/reference:`"$fx\System.Windows.Forms.dll`""
)

Write-Host "Compiling ShaderImporterBeta_2v.exe ..."
& $csc /nologo /target:winexe /platform:anycpu /optimize+ /out:"$OutExe" @refs @res "$Cs"
if ($LASTEXITCODE -ne 0) { throw "csc failed: $LASTEXITCODE" }

$Stage = Join-Path $Dist '_stage'
if (Test-Path $Stage) { Remove-Item $Stage -Recurse -Force }
New-Item -ItemType Directory -Force -Path $Stage | Out-Null
Copy-Item $OutExe $Stage
Copy-Item (Join-Path $Root 'README.txt') (Join-Path $Stage 'README.txt') -ErrorAction SilentlyContinue
Copy-Item (Join-Path $Root 'COMPATIBILITY.txt') (Join-Path $Stage 'COMPATIBILITY.txt') -ErrorAction SilentlyContinue

@"
ShaderImporterBeta_2v - quick start
===================================
1. Double-click ShaderImporterBeta_2v.exe
2. Confirm detected Resolume folders (or Browse)
3. Install
4. Restart Resolume
5. Look for ShaderToy v4

Works with Arena / Avenue 5, 6, and 7+ (64-bit).
"@ | Set-Content -Encoding ASCII (Join-Path $Stage 'HOW-TO-INSTALL.txt')

$Zip = Join-Path $Dist 'ShaderImporterBeta_2v-Windows.zip'
if (Test-Path $Zip) { Remove-Item $Zip -Force }
Compress-Archive -Path (Join-Path $Stage '*') -DestinationPath $Zip -Force
Remove-Item $Stage -Recurse -Force

# Mac stub zip (bundle pending)
$MacStage = Join-Path $Dist '_stage-mac'
if (Test-Path $MacStage) { Remove-Item $MacStage -Recurse -Force }
New-Item -ItemType Directory -Force -Path $MacStage | Out-Null
Copy-Item (Join-Path $Root 'installer\mac\install-ShaderImporterBeta_2v.sh') $MacStage -ErrorAction SilentlyContinue
Copy-Item (Join-Path $Root 'COMPATIBILITY.txt') $MacStage -ErrorAction SilentlyContinue
@"
ShaderImporterBeta_2v - Mac
===========================
Mac .bundle not included yet.
When available, drop ShadertoyLoader4.bundle next to the install script and run it.
"@ | Set-Content -Encoding UTF8 (Join-Path $MacStage 'README.txt')
$MacZip = Join-Path $Dist 'ShaderImporterBeta_2v-Mac-stub.zip'
if (Test-Path $MacZip) { Remove-Item $MacZip -Force }
Compress-Archive -Path (Join-Path $MacStage '*') -DestinationPath $MacZip -Force
Remove-Item $MacStage -Recurse -Force

Write-Host ""
Write-Host "Built:"
Write-Host "  $OutExe"
Write-Host "  $Zip"
Write-Host "  $MacZip"
Get-Item $OutExe, $Zip | Format-Table Name, Length, LastWriteTime -AutoSize
