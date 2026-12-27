# M4-B1i (docs/b1i-e8-first-half.md 9): builds one commit several times in
# separate, empty directories and requires the same SHA-256 of every host.dol
# and companion.dol. The sources use no build date; SOURCE_DATE_EPOCH is the
# commit's date all the same, so a date added later cannot break this.
#
#   tools/reproducible-dol.ps1 -Out DIR [-Commit REV] [-Builds 2] [-Release N] [-Development]
#
# It builds the commit (git archive), never the working tree; with uncommitted
# changes it stops, unless -IgnoreDirty (the manifest then says so). Without git
# (a source archive), run build.ps1 in two unpacked copies and compare.
param([Parameter(Mandatory)][string]$Out, [string]$Commit = 'HEAD', [int]$Builds = 2, [int]$Release = 0,
      [switch]$Development, [switch]$IgnoreDirty)
$ErrorActionPreference = 'Stop'
if ($Builds -lt 2) { throw 'at least 2 builds are compared' }
$root = Split-Path $PSScriptRoot
# Not rev-parse "...^{commit}": the braces do not reach a msys2 git (devkitPro's) from PowerShell.
$id = (git -C $root rev-list -n 1 $Commit)
if ($LASTEXITCODE -ne 0) { throw "no such commit: $Commit" }
$dirty = [bool](git -C $root status --porcelain --untracked-files=no)
if ($dirty -and -not $IgnoreDirty) { throw 'uncommitted changes: commit them first (a changed tree is not a reproducible artifact)' }
$epoch = (git -C $root log -1 --format=%ct $id)
New-Item -ItemType Directory -Force $Out | Out-Null
$Out = (Resolve-Path $Out).Path
$work = Join-Path ([IO.Path]::GetTempPath()) ('gcx-repro-' + [Guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory $work | Out-Null
$names = @('host.dol', 'companion.dol') + $(if ($Development) { @('companion-dev.dol') } else { @() })
$previousEpoch = $env:SOURCE_DATE_EPOCH
try {
    $env:SOURCE_DATE_EPOCH = $epoch
    git -C $root archive --format=zip -o "$work/source.zip" $id
    if ($LASTEXITCODE -ne 0) { throw 'git archive failed' }
    $first = @{}
    for ($i = 1; $i -le $Builds; ++$i) {
        $dir = Join-Path $work "build$i"
        Expand-Archive "$work/source.zip" $dir
        & "$dir/build.ps1" -Release $Release -Development:$Development | Out-Null
        foreach ($name in $names) {
            $hash = (Get-FileHash -Algorithm SHA256 "$dir/build/$name").Hash.ToLowerInvariant()
            Write-Output "build $i $name $hash"
            if ($i -eq 1) {
                $first[$name] = $hash
                Copy-Item "$dir/build/$name" $Out
                Copy-Item "$dir/build/$($name -replace 'dol$', 'elf')" $Out
            } elseif ($hash -ne $first[$name]) { throw "builds 1 and $i differ: $name" }
        }
    }
    $manifest = @("commit=$id", "tree=$(if ($dirty) { 'uncommitted changes present, not built' } else { 'clean' })",
                  "source_date_epoch=$epoch", "builds=$Builds", "release=$Release")
    foreach ($name in $names) { $manifest += "sha256_$name=$($first[$name]) size=$((Get-Item (Join-Path $Out $name)).Length)" }
    $manifest | Set-Content -Encoding ascii (Join-Path $Out 'dol.manifest')
    $manifest
} finally {
    $env:SOURCE_DATE_EPOCH = $previousEpoch
    Remove-Item -Recurse -Force $work
}
