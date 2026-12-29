# SPDX-License-Identifier: GPL-3.0-or-later
param([Parameter(Mandatory)][string]$Bin)
$ErrorActionPreference = 'Stop'
$Bin = (Resolve-Path $Bin).Path
$root = (Resolve-Path "$PSScriptRoot\..\..").Path
Set-Location $root
$revision = git rev-parse HEAD
if ($LASTEXITCODE) { throw 'Run from a Git checkout' }
$out = New-Item -ItemType Directory -Path release-tlj
$stage = New-Item -ItemType Directory -Path (Join-Path ([IO.Path]::GetTempPath()) ([guid]::NewGuid().ToString()))
$dest = New-Item -ItemType Directory -Path "$stage\TLJ Enhanced"
$licenses = New-Item -ItemType Directory -Path "$dest\Runtime-Licenses"
Copy-Item COPYING,COPYRIGHT,AUTHORS,LICENSES -Destination $dest -Recurse
Copy-Item "$PSScriptRoot\README.txt" $dest
Copy-Item "$PSScriptRoot\Vorbis.txt" $licenses
Copy-Item gui/themes/scumm*.zip,gui/themes/translations.dat,gui/themes/shaders.dat,gui/themes/gui-icons.dat,dists/engine-data/fonts.dat $dest
Copy-Item "$Bin\..\share\licenses\*" $licenses -Recurse
function Copy-Runtime([string]$File) {
    $target = Join-Path $dest (Split-Path $File -Leaf)
    if (Test-Path -LiteralPath $target) { return }
    Copy-Item -LiteralPath $File -Destination $target
    $deps = & "$Bin\objdump.exe" -p $File
    if ($LASTEXITCODE) { throw "Cannot read $File" }
    foreach ($line in $deps) {
        if ($line -match 'DLL Name: (\S+)') {
            $dll = $Matches[1]
            if (Test-Path "$Bin\$dll") { Copy-Runtime "$Bin\$dll" }
        }
    }
}
Copy-Runtime "$root\scummvm.exe"
# SDL2 compatibility builds load SDL3 at runtime.
if (Test-Path "$Bin\SDL3.dll") { Copy-Runtime "$Bin\SDL3.dll" }
& "$Bin\strip.exe" "$dest\scummvm.exe"
if ($LASTEXITCODE) { throw 'strip failed' }
$play = "$dest\Play TLJ.exe"
& "$env:WINDIR\Microsoft.NET\Framework64\v4.0.30319\csc.exe" /nologo /target:winexe /platform:x64 /optimize+ "/out:$play" "$PSScriptRoot\Launcher.cs"
if ($LASTEXITCODE) { throw 'Launcher compilation failed' }

# Exercise both picker validation paths without writing a player profile.
$sample = New-Item -ItemType Directory -Path "$stage\Test game"
foreach ($expected in 2,0) {
    if ($expected -eq 0) { New-Item "$sample\x.xarc","$sample\chapters.ini" -ItemType File | Out-Null }
    $p = Start-Process -FilePath $play -ArgumentList "--check ""$sample""" -Wait -PassThru
    if ($p.ExitCode -ne $expected) { throw 'Launcher validation failed' }
}
$env:SDL_VIDEODRIVER = 'dummy'
$env:SDL_AUDIODRIVER = 'dummy'
$env:PATH = "$env:SystemRoot\System32;$env:SystemRoot;$env:PATH"
$p = Start-Process "$dest\scummvm.exe" -WorkingDirectory $dest -ArgumentList '--version' -Wait -PassThru -WindowStyle Hidden
if ($p.ExitCode) { throw 'ScummVM smoke test failed' }

"ScummVM $revision" | Set-Content "$dest\BUILD.txt"
$db = (Resolve-Path "$Bin\..\..\var\lib\pacman\local").Path
foreach ($dir in Get-ChildItem "$db\mingw-w64-ucrt-x86_64-*" -Directory) {
    $dir.Name | Add-Content "$dest\BUILD.txt"
    if ($dir.Name -match '^mingw-w64-ucrt-x86_64-(libmad|glib2|libiconv|libvorbis)-[0-9]') {
        $meta = Get-Content "$dir\desc"
        $base = $meta[$meta.IndexOf('%BASE%') + 1]
        $version = $meta[$meta.IndexOf('%VERSION%') + 1] -replace '^\d+:',''
        $file = "$base-$version.src.tar.zst"
        curl.exe --fail --location --retry 3 --output "$out\$file" "https://mirror.msys2.org/mingw/sources/$file"
        if ($LASTEXITCODE) { throw "Missing source for $base" }
        $bytes = [IO.File]::OpenRead("$out\$file")
        try { if ((New-Object IO.BinaryReader($bytes)).ReadUInt32() -ne 4247762216) { throw "Invalid archive $file" } }
        finally { $bytes.Dispose() }
    }
}
git archive --format=zip --prefix=TLJ-Enhanced-source/ -o "$out\TLJ-Enhanced-source.zip" HEAD
if ($LASTEXITCODE) { throw 'Source archive failed' }
Compress-Archive -Path $dest.FullName -DestinationPath "$out\TLJ-Enhanced-Windows-x64.zip"
Get-ChildItem $out -File | Sort-Object Name | ForEach-Object {
    "$((Get-FileHash $_.FullName).Hash.ToLowerInvariant())  $($_.Name)"
} | Set-Content "$stage\SHA256SUMS.txt" -Encoding ascii
Move-Item "$stage\SHA256SUMS.txt" $out
