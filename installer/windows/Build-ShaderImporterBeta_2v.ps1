# Builds ShaderImporter-Setup.exe (real WinForms PE) + customer zip.
# Output name is intentionally Setup.exe-style so it never looks like a script.

[CmdletBinding()]
param()

$ErrorActionPreference = 'Stop'
$Root = Resolve-Path (Join-Path $PSScriptRoot '..\..')
$Cs = Join-Path $Root 'installer\windows\src\ShaderImporterBeta_2v.cs'
$Dll = Join-Path $Root 'payload\windows\ShadertoyLoader4.dll'
$Dist = Join-Path $Root 'dist'
$OutExe = Join-Path $Dist 'ShaderImporter-Setup.exe'

if (-not (Test-Path $Dll)) { throw "Missing DLL: $Dll" }
if (-not (Test-Path $Cs)) { throw "Missing source: $Cs" }

$csc = 'C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\MSBuild\Current\Bin\Roslyn\csc.exe'
$fx = 'C:\Program Files (x86)\Reference Assemblies\Microsoft\Framework\.NETFramework\v4.8'
New-Item -ItemType Directory -Force -Path $Dist | Out-Null

$res = @( "/resource:`"$Dll`",ShadertoyLoader4.dll" )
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

Write-Host "Compiling ShaderImporter-Setup.exe ..."
& $csc /nologo /target:winexe /platform:anycpu /optimize+ /out:"$OutExe" @refs @res "$Cs"
if ($LASTEXITCODE -ne 0) { throw "csc failed: $LASTEXITCODE" }

# Verify PE
$magic = [IO.File]::ReadAllBytes($OutExe)[0..1]
if ([char]$magic[0] -ne 'M' -or [char]$magic[1] -ne 'Z') { throw "Output is not a PE .exe" }

# Also keep legacy filename copy for anyone who bookmarked it
Copy-Item $OutExe (Join-Path $Dist 'ShaderImporterBeta_2v.exe') -Force

# Customer zip: ONLY the Setup.exe + short readme
$Stage = Join-Path $Dist '_customer'
if (Test-Path $Stage) { Remove-Item $Stage -Recurse -Force }
New-Item -ItemType Directory -Force -Path $Stage | Out-Null
Copy-Item $OutExe $Stage
@"
ShaderImporter Setup (2.0.4-beta)
=================================

Double-click:

  ShaderImporter-Setup.exe

That is a normal Windows installer app (not PowerShell, not a script).

Then restart Resolume 6+ and add source: ShaderToy v4
Use Sample or Paste path to load Shadertoy GLSL.
"@ | Set-Content -Encoding ASCII (Join-Path $Stage 'READ-ME.txt')

$Zip = Join-Path $Dist 'ShaderImporterBeta_2v-Windows.zip'
if (Test-Path $Zip) { Remove-Item $Zip -Force }
Compress-Archive -Path (Join-Path $Stage '*') -DestinationPath $Zip -Force
Remove-Item $Stage -Recurse -Force

Write-Host ""
Write-Host "Built:"
Write-Host "  $OutExe"
Write-Host "  $Zip"
Get-Item $OutExe, $Zip | Format-Table Name, Length -AutoSize
Write-Host "Zip contents:"
Add-Type -AssemblyName System.IO.Compression.FileSystem
[IO.Compression.ZipFile]::OpenRead((Resolve-Path $Zip)).Entries | ForEach-Object { $_.FullName }
