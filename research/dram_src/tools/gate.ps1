# Correctness gate for a prebuilt zstdgpu_demo binary: every case must decode byte-exact (--chk-gpu).
# Covers the session path with the source read from the UPLOAD heap (the research target), the session
# path with a VRAM source, and the whole-buffer path (which also validates intermediate GPU results).
param([Parameter(Mandatory)][string]$Exe, [int]$TimeoutSec = 120)
$ErrorActionPreference = 'Stop'
$data = Join-Path $PSScriptRoot '..\data'
$cases = @(
    @{ name = 'rep-upload-b128';  args = @('--zst', "@$data\rep_list.txt", '--frame-batch-count', '128', '--ext-mem', '--seq-cnt', '--src-upload') },
    @{ name = 'lat-upload-b12';   args = @('--zst', "@$data\lat_list.txt", '--frame-batch-count', '12', '--ext-mem', '--seq-cnt', '--src-upload') },
    @{ name = 'silesia-upload';   args = @('--zst', "@$data\gate_silesia.txt", '--ext-mem', '--seq-cnt', '--src-upload') },
    @{ name = 'silesia-upload-b3'; args = @('--zst', "@$data\gate_silesia.txt", '--frame-batch-count', '3', '--ext-mem', '--seq-cnt', '--src-upload') },
    @{ name = 'concat-upload-b7'; args = @('--zst', "@$data\gate_concat.txt", '--frame-batch-count', '7', '--ext-mem', '--seq-cnt', '--src-upload') },
    @{ name = 'fuzz-upload';      args = @('--zst', "@$data\gate_fuzz.txt", '--ext-mem', '--seq-cnt', '--src-upload') },
    @{ name = 'concat-vram';      args = @('--zst', "@$data\gate_concat.txt", '--ext-mem', '--seq-cnt') },
    @{ name = 'silesia-whole';    args = @('--zst', "@$data\gate_silesia.txt") },
    @{ name = 'fuzz-whole';       args = @('--zst', "@$data\gate_fuzz.txt") }
)
$tmp = Join-Path $env:TEMP ("zggate_" + [guid]::NewGuid().ToString('N').Substring(0, 8))
New-Item -ItemType Directory $tmp | Out-Null
$fail = 0
foreach ($c in $cases) {
    $log = Join-Path $tmp "$($c.name).log"
    $all = @($c.args) + @('--chk-gpu', '--no-stable-pwr', '--run-cnt', '1')
    $p = Start-Process -FilePath $Exe -ArgumentList $all -WorkingDirectory $tmp -NoNewWindow -PassThru -RedirectStandardOutput $log -RedirectStandardError "$log.err"
    $null = $p.Handle
    if (-not $p.WaitForExit($TimeoutSec * 1000)) { Stop-Process -Id $p.Id -Force; Write-Host "GATE FAIL $($c.name): timeout (hang?)"; $fail++; continue }
    $txt = (Get-Content $log -Raw) + (Get-Content "$log.err" -Raw)
    $ok = ($p.ExitCode -eq 0) -and ($txt -match 'Finished\.') -and ($txt -notmatch '\[FAIL\]|ASSERT|Assert|failed validation|DEVICE_REMOVED|TDR')
    if ($ok) { Write-Host "gate ok   $($c.name)" }
    else { Write-Host "GATE FAIL $($c.name): rc=$($p.ExitCode)"; ($txt -split "`n" | Select-Object -Last 8) | Write-Host; $fail++ }
}
Remove-Item -Recurse -Force $tmp -ErrorAction SilentlyContinue
if ($fail) { Write-Host "GATE: FAIL ($fail case(s))"; exit 1 }
Write-Host 'GATE: PASS'
exit 0
