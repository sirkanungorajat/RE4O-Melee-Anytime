# build.ps1 - builds RE4MeleeAnytime.dll and its winmm.dll loader (32-bit) with clang + lld.
#
# Needs: an LLVM build that contains clang.exe, lld.exe and llvm-ar.exe (any LLVM 15+),
#        Python 3 (only to generate the winmm export stubs).
# Usage: powershell -ExecutionPolicy Bypass -File build.ps1 [-LlvmDir <folder with clang.exe>]
# Output: build\out\RE4MeleeAnytime.dll, build\out\winmm.dll
param(
    [string]$LlvmDir = "",
    [string]$Python = "python"
)
$ErrorActionPreference = "Stop"
$root = $PSScriptRoot

# ---- locate LLVM -----------------------------------------------------------
$candidates = @($LlvmDir, "$env:ProgramFiles\LLVM\bin") | Where-Object { $_ }
$llvm = $candidates | Where-Object { Test-Path (Join-Path $_ "clang.exe") } | Select-Object -First 1
if (-not $llvm) { throw "clang.exe not found. Pass -LlvmDir <folder containing clang.exe>." }
$clang = Join-Path $llvm "clang.exe"

# lld-link / llvm-dlltool are personalities of lld.exe / llvm-ar.exe chosen by file name.
$tc = Join-Path $root "build\toolchain"
New-Item -ItemType Directory -Force $tc | Out-Null
$lldLink = Join-Path $tc "lld-link.exe"
$dlltool = Join-Path $tc "llvm-dlltool.exe"
if (Test-Path (Join-Path $llvm "lld-link.exe")) { $lldLink = Join-Path $llvm "lld-link.exe" }
elseif (-not (Test-Path $lldLink)) { Copy-Item (Join-Path $llvm "lld.exe") $lldLink }
if (Test-Path (Join-Path $llvm "llvm-dlltool.exe")) { $dlltool = Join-Path $llvm "llvm-dlltool.exe" }
elseif (-not (Test-Path $dlltool)) { Copy-Item (Join-Path $llvm "llvm-ar.exe") $dlltool }

$obj = Join-Path $root "build\obj"; $out = Join-Path $root "build\out"; $gen = Join-Path $root "build\gen"
New-Item -ItemType Directory -Force $obj, $out, $gen | Out-Null

function Invoke-Tool([string]$exe, [string[]]$toolArgs) {
    & $exe @toolArgs
    if ($LASTEXITCODE -ne 0) { throw "$([IO.Path]::GetFileName($exe)) failed ($LASTEXITCODE)" }
}

# ---- import libraries (no Windows SDK needed) -------------------------------
foreach ($lib in "kernel32", "user32") {
    Invoke-Tool $dlltool @("-m", "i386", "-k", "-d", "$root\src\importlibs\$lib.def", "-l", "$obj\$lib.lib")
}

# ---- winmm export stubs -----------------------------------------------------
Invoke-Tool $Python @("$root\tools\gen_winmm_proxy.py", $root)

$cflags = @(
    "--target=i686-pc-windows-msvc", "-O2", "-std=c11",
    "-ffreestanding", "-fno-builtin", "-fno-stack-protector", "-mno-stack-arg-probe",
    "-msse2", "-mfpmath=sse", "-fno-asynchronous-unwind-tables",
    "-Wall", "-Wextra", "-Wno-unused-parameter", "-Wno-pragma-pack", "-Wno-ignored-pragmas"
)
$ldflags = @("/dll", "/nodefaultlib", "/machine:x86", "/subsystem:windows", "/entry:DllMain@12",
             "/dynamicbase", "/nxcompat", "/opt:ref", "/safeseh:no", "/debug:none")

# ---- RE4MeleeAnytime.dll ----------------------------------------------------
Invoke-Tool $clang ($cflags + @("-c", "$root\src\mod\RE4MeleeAnytime.c", "-o", "$obj\RE4MeleeAnytime.obj"))
Invoke-Tool $clang ($cflags + @("-c", "$root\src\common\crt.c", "-o", "$obj\crt.obj"))
Invoke-Tool $lldLink ($ldflags + @("/out:$out\RE4MeleeAnytime.dll", "$obj\RE4MeleeAnytime.obj", "$obj\crt.obj", "$obj\kernel32.lib", "$obj\user32.lib"))

# ---- winmm.dll (loader / forwarder) -----------------------------------------
Invoke-Tool $clang ($cflags + @("-I", $gen, "-c", "$root\src\loader\winmm_proxy.c", "-o", "$obj\winmm_proxy.obj"))
Invoke-Tool $clang @("--target=i686-pc-windows-msvc", "-c", "$gen\winmm_stubs.S", "-o", "$obj\winmm_stubs.obj")
Invoke-Tool $lldLink ($ldflags + @("/out:$out\winmm.dll", "/def:$gen\winmm.def", "$obj\winmm_proxy.obj", "$obj\winmm_stubs.obj", "$obj\crt.obj", "$obj\kernel32.lib"))

# ---- offline test harness (not shipped) --------------------------------------
Invoke-Tool $clang ($cflags + @("-Wno-unused-function", "-c", "$root\tests\test_resolve.c", "-o", "$obj\test_resolve.obj"))
Invoke-Tool $lldLink @("/nodefaultlib", "/machine:x86", "/subsystem:console", "/entry:mainCRTStartup", "/safeseh:no", "/debug:none",
                       "/out:$root\build\test_resolve.exe", "$obj\test_resolve.obj", "$obj\crt.obj", "$obj\kernel32.lib", "$obj\user32.lib")

Invoke-Tool $clang ($cflags + @("-Wno-unused-function", "-c", "$root\tests\test_input.c", "-o", "$obj\test_input.obj"))
Invoke-Tool $lldLink @("/nodefaultlib", "/machine:x86", "/subsystem:console", "/entry:mainCRTStartup", "/safeseh:no", "/debug:none",
                       "/out:$root\build\test_input.exe", "$obj\test_input.obj", "$obj\crt.obj", "$obj\kernel32.lib", "$obj\user32.lib")

Invoke-Tool $clang ($cflags + @("-c", "$root\tests\test_proxy.c", "-o", "$obj\test_proxy.obj"))
Invoke-Tool $lldLink @("/nodefaultlib", "/machine:x86", "/subsystem:console", "/entry:mainCRTStartup", "/safeseh:no", "/debug:none",
                       "/out:$root\build\test_proxy.exe", "$obj\test_proxy.obj", "$obj\crt.obj", "$obj\kernel32.lib", "$obj\user32.lib")

Get-ChildItem "$out\*.dll" | ForEach-Object { "{0,-22} {1,8} bytes" -f $_.Name, $_.Length }
