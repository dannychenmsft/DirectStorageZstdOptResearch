# Explorer-side shader syntax/compile check (no GPU, no MSBuild): compiles the given shaders of a worktree
# with the same DXC options the build uses and prints errors. Default: the kernels the AMD PC path runs.
param([Parameter(Mandatory)][string]$Root, [string[]]$Shader)
$dxc = 'P:\Code\GH_DirectStorage\zstd\packages\Microsoft.Direct3D.DXC.1.8.2505.32\build\native\bin\x64\dxc.exe'
if (-not $Shader) {
    $Shader = @('ZstdGpuDecompressSequences_SingleStream_ScalarFseLoad32', 'ZstdGpuDecompressSequences_MultiStream_4_LdsOutCache_32',
                'ZstdGpuDecompressSequences_MultiStream_4_LdsOutCache_32_FseElems', 'ZstdGpuInitHuffmanTableAndDecompressLiterals',
                'ZstdGpuParseFrames', 'ZstdGpuParseCompressedBlocks', 'ZstdGpuDecompressHuffmanWeights', 'ZstdGpuExecuteSequences64')
}
$src = Join-Path $Root 'zstd\zstdgpu'
$out = Join-Path $env:TEMP ("zgsc_" + [guid]::NewGuid().ToString('N').Substring(0, 8))
New-Item -ItemType Directory $out | Out-Null
$fail = 0
Push-Location $src
foreach ($s in $Shader) {
    $r = & $dxc "Shaders\$s.hlsl" /nologo /WX /Ges /O3 /I srt_headers /Tcs_6_0 /Emain /Fo "$out\$s.dxil" 2>&1 | Out-String
    if ($LASTEXITCODE -ne 0) { Write-Host "FAIL $s`n$r"; $fail++ } else { Write-Host "ok   $s" }
}
Pop-Location
Remove-Item -Recurse -Force $out -ErrorAction SilentlyContinue
exit $fail
