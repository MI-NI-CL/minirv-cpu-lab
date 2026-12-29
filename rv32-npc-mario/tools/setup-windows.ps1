$ErrorActionPreference = 'Stop'
$project = Split-Path -Parent $PSScriptRoot
$buildDir = Join-Path $project 'build'
$msys = if ($env:NPC_MSYS2) { $env:NPC_MSYS2 } else { 'C:\msys64' }
if (-not (Test-Path -LiteralPath (Join-Path $msys 'ucrt64\bin\g++.exe'))) {
    throw 'A local MSYS2 UCRT64 C++ toolchain is required. NPC_MSYS2 can name its installation directory.'
}
New-Item -ItemType Directory -Path $buildDir -Force | Out-Null

function Expand-Toolchain {
    param($Url, $Hash, $ArchiveName, $Destination, $CheckFile)
    if (Test-Path -LiteralPath $CheckFile) { return }

    $archive = Join-Path $buildDir $ArchiveName
    if ((-not (Test-Path -LiteralPath $archive)) -or (Get-FileHash -LiteralPath $archive).Hash -ne $Hash) {
        $download = "$archive.part"
        & curl.exe --fail --location --retry 2 --silent --show-error --output $download $Url
        if ($LASTEXITCODE -ne 0) { throw "Download failed for $ArchiveName" }
        if ((Get-FileHash -LiteralPath $download).Hash -ne $Hash) { throw "SHA-256 mismatch for $ArchiveName" }
        Move-Item -LiteralPath $download -Destination $archive -Force
    }
    New-Item -ItemType Directory -Path $Destination -Force | Out-Null
    & tar.exe -xf $archive -C $Destination
    if ($LASTEXITCODE -ne 0 -or -not (Test-Path -LiteralPath $CheckFile)) { throw "Extraction failed for $ArchiveName" }
}

$verilator = 'mingw-w64-ucrt-x86_64-verilator-5.054-1-any.pkg.tar.zst'
Expand-Toolchain -Url "https://repo.msys2.org/mingw/ucrt64/$verilator" `
    -Hash '1F2F5B3B7910122E43A9E770B55B1758E6BF597F83D4AD237D075EC7B1661102' `
    -ArchiveName $verilator -Destination (Join-Path $buildDir 'host') `
    -CheckFile (Join-Path $buildDir 'host\ucrt64\bin\verilator_bin.exe')

$make = 'make-4.4.1-3-x86_64.pkg.tar.zst'
Expand-Toolchain -Url "https://repo.msys2.org/msys/x86_64/$make" `
    -Hash 'AF0BDBA17F06FE037F0194069ADAA31A8FE45F1A11381501896AEA1FAE37BD5D' `
    -ArchiveName $make -Destination (Join-Path $buildDir 'host\make') `
    -CheckFile (Join-Path $buildDir 'host\make\usr\bin\make.exe')

$gcc = 'xpack-riscv-none-elf-gcc-15.2.0-1'
Expand-Toolchain -Url "https://github.com/xpack-dev-tools/riscv-none-elf-gcc-xpack/releases/download/v15.2.0-1/$gcc-win32-x64.zip" `
    -Hash '85EF714DACD273B1DADF4AF4892774520AC01915BFA6DA816A56E7E41591E09E' `
    -ArchiveName 'riscv-gcc.zip' -Destination $buildDir `
    -CheckFile (Join-Path $buildDir "$gcc\bin\riscv-none-elf-gcc.exe")

Write-Output "Build tools are ready in $buildDir"
