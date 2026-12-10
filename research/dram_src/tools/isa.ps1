# Emit RDNA4 (gfx1201) ISA for one zstdgpu shader via DXC + RGA (driver offline compile; no dispatch).
# Usage: pwsh -File isa.ps1 -Root <worktree> -Shader ZstdGpuDecompressSequences_SingleStream_ScalarFseLoad32 [-Out <dir>]
# Prints the memory/wait opcode histogram; full ISA in <Out>\gfx1201_<Shader>_comp.isa
param(
    [Parameter(Mandatory)] [string]$Root,
    [Parameter(Mandatory)] [string]$Shader,
    [string]$Out = ''
)
$ErrorActionPreference = 'Stop'
$dxc = 'P:\Code\GH_DirectStorage\zstd\packages\Microsoft.Direct3D.DXC.1.8.2505.32\build\native\bin\x64\dxc.exe'
$rga = 'P:\Code\zg_dram\rga\rga.exe'
if (-not $Out) { $Out = Join-Path 'P:\Code\zg_dram\isa' ((Split-Path $Root -Leaf) + '_' + $Shader) }
New-Item -ItemType Directory -Force $Out | Out-Null
$src = Join-Path $Root 'zstd\zstdgpu'
$blob = Join-Path $Out "$Shader.dxil"
Push-Location $src
try {
    & $dxc /nologo /WX /Ges /O3 /I srt_headers /Tcs_6_0 /Emain "Shaders\$Shader.hlsl" /Fo $blob
    if ($LASTEXITCODE -ne 0) { throw "dxc failed" }
} finally { Pop-Location }
& $rga -s dx12 -c gfx1201 --cs-blob $blob --isa (Join-Path $Out "$Shader.isa") -a (Join-Path $Out "$Shader`_stats.txt") *> $null
$isa = Join-Path $Out "gfx1201_$Shader`_comp.isa"
if (-not (Test-Path $isa)) { throw "rga failed" }
Get-Content (Join-Path $Out "gfx1201_$Shader`_stats_comp.txt")
Get-Content $isa | ForEach-Object { if ($_ -match '^\s+([a-z_0-9]+)') { $matches[1] } } |
    Where-Object { $_ -match 'load|store|wait|prefetch|ds_|atomic|readlane|readfirstlane' } |
    Group-Object | Sort-Object Count -Descending | Format-Table Count, Name -AutoSize
"ISA: $isa"
