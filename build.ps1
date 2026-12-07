param(
    [switch]$Clean,
    [switch]$Test,
    [switch]$Installer
)

$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $MyInvocation.MyCommand.Path
Push-Location $root

try {
    if ($Clean) {
        if (Test-Path 'build') { Remove-Item 'build' -Recurse -Force }
        if (Test-Path 'dist') { Remove-Item 'dist' -Recurse -Force }
        if (Test-Path 'LSN.exe') { Remove-Item 'LSN.exe' -Force }
        Write-Host 'Cleaned build artifacts.'
        return
    }

    if (-not (Test-Path 'build')) { New-Item -ItemType Directory -Path 'build' | Out-Null }

    $gcc = Get-Command gcc -ErrorAction SilentlyContinue
    if (-not $gcc) {
        throw 'gcc not found in PATH. Install MinGW-w64 (or MSYS2 / Strawberry C toolchain).'
    }

    Write-Host 'Compiling resources...'
    & windres -I res res/lsn.rc -O coff -o build/lsn.res.o
    if ($LASTEXITCODE -ne 0) { throw "windres failed ($LASTEXITCODE)" }

    Write-Host 'Compiling LSN.exe (zero-CRT ultra-lightweight native Win32)...'
    $srcs = @('src/crt_min.c', 'src/main.c', 'src/desktop.c', 'src/note.c', 'src/markdown.c', 'src/storage.c')
    & gcc -std=c11 -Wall -Wextra -Werror -Os -s -flto -fno-ident -municode -nostdlib -mwindows `
          -ffunction-sections -fdata-sections -D_WIN32_WINNT=0x0A00 -DWINVER=0x0A00 `
          $srcs build/lsn.res.o `
          '-Wl,-e,LsnEntry' '-Wl,--gc-sections' '-Wl,--nxcompat' '-Wl,--dynamicbase' '-Wl,--high-entropy-va' `
          -o LSN.exe `
          -lkernel32 -luser32 -lgdi32 -lshell32 -lcomctl32 -ladvapi32 -lgcc
    if ($LASTEXITCODE -ne 0) { throw "gcc build failed ($LASTEXITCODE)" }

    $size = (Get-Item 'LSN.exe').Length
    Write-Host ("Built LSN.exe successfully: {0:N0} bytes ({1:N1} KB)" -f $size, ($size / 1024.0))

    if ($Test) {
        Write-Host 'Building and running unit tests...'
        & gcc -std=c11 -Wall -Wextra -Werror -O2 -municode -D_WIN32_WINNT=0x0A00 -DWINVER=0x0A00 `
              tests/test_lsn.c src/storage.c src/markdown.c src/note.c src/desktop.c `
              -o build/test_lsn.exe `
              -luser32 -lgdi32 -lshell32 -lcomctl32 -ladvapi32
        if ($LASTEXITCODE -ne 0) { throw "test build failed ($LASTEXITCODE)" }
        & .\build\test_lsn.exe
        if ($LASTEXITCODE -ne 0) { throw "unit tests failed ($LASTEXITCODE)" }
    }

    if ($Installer) {
        if (-not (Test-Path 'dist')) { New-Item -ItemType Directory -Path 'dist' | Out-Null }
        Write-Host 'Compiling installer resources (embedding LSN.exe)...'
        & windres -I installer -I res installer/installer.rc -O coff -o build/installer.res.o
        if ($LASTEXITCODE -ne 0) { throw "windres (installer) failed ($LASTEXITCODE)" }

        Write-Host 'Compiling dist/LSN-Setup-1.0.0.exe...'
        & gcc -std=c11 -Wall -Wextra -Werror -Os -s -municode -mwindows `
              -D_WIN32_WINNT=0x0A00 -DWINVER=0x0A00 `
              installer/installer.c build/installer.res.o `
              '-Wl,--nxcompat' '-Wl,--dynamicbase' '-Wl,--high-entropy-va' `
              -o dist/LSN-Setup-1.0.0.exe `
              -lkernel32 -luser32 -lgdi32 -lshell32 -lcomctl32 -ladvapi32 -lole32 -luuid
        if ($LASTEXITCODE -ne 0) { throw "gcc installer build failed ($LASTEXITCODE)" }

        $instSize = (Get-Item 'dist/LSN-Setup-1.0.0.exe').Length
        Write-Host ("Built dist/LSN-Setup-1.0.0.exe successfully: {0:N0} bytes ({1:N1} KB)" -f $instSize, ($instSize / 1024.0))
    }
} finally {
    Pop-Location
}
