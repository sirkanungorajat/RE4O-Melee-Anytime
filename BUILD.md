# Building RE4 Melee Anytime

The project is plain C11, built freestanding (no C runtime, no Windows SDK), so all it needs is:

- **LLVM** with `clang.exe`, `lld.exe` and `llvm-ar.exe` (LLVM 15 or newer; the official LLVM Windows installer works).
  The shipped DLLs were built with clang 18.1.7.
- **Python 3**, only to generate the `winmm.dll` export stubs.

```powershell
powershell -ExecutionPolicy Bypass -File build.ps1 -LlvmDir "C:\Program Files\LLVM\bin"
```

Output goes to `build\out\` (`RE4MeleeAnytime.dll`, `winmm.dll`), plus two test programs in `build\`.
`build.ps1` makes `lld-link.exe` and `llvm-dlltool.exe` copies of `lld.exe` / `llvm-ar.exe` in `build\toolchain` when
your LLVM folder doesn't already have them (LLVM picks the tool's personality from the file name).

## Layout

```
src\mod\RE4MeleeAnytime.c     the mod (signature scan, hook, kick logic, INI, log)
src\loader\winmm_proxy.c      winmm.dll loader: forwards all exports to System32\winmm.dll, loads the mod
src\loader\winmm_exports.txt  export list (ordinal + name) of the 32-bit Windows winmm.dll
src\common\mini_win.h         the few Win32 declarations used
src\common\crt.c              memset / memcpy / memcmp
src\importlibs\*.def          kernel32 / user32 import definitions (turned into .lib by llvm-dlltool)
tools\gen_winmm_proxy.py      makes winmm.def, the jump stubs and the name table from winmm_exports.txt
tools\pe_exports.py           dumps a DLL's exports (used to make winmm_exports.txt)
tests\test_resolve.c          offline signature check against a real bio4.exe
tests\test_input.c            offline check of the key / kick logic with a simulated player
tests\test_proxy.c            offline check of the winmm loader
```

## Offline tests

```powershell
.\build\test_resolve.exe "<...>\Resident Evil 4\Bin32\bio4.exe"
.\build\test_input.exe
.\build\test_proxy.exe "$PWD\build\out\winmm.dll"
```

`test_resolve` maps `bio4.exe` as an image (nothing runs, and nothing is written), runs the mod's real `Resolve()`, and
compares every function, global, vtable slot, table and constant it finds with the values found by hand for Steam
1.1.0. `test_proxy` loads the built loader in a 32-bit process, calls forwarded functions through it and compares them
with the real `winmm.dll`, and checks that it loaded `RE4MeleeAnytime.dll`. That copy then stays inactive because the
host isn't `bio4.exe`.

## Regenerating the winmm export list

If a future Windows changes `winmm.dll`'s exports:

```powershell
python tools\pe_exports.py C:\Windows\SysWOW64\winmm.dll | Out-File -Encoding ascii src\loader\winmm_exports.txt
```

The same mechanism works for another proxy name: produce that DLL's export list, rename the files and `LIBRARY` line,
and pick a DLL `bio4.exe` imports that isn't listed under
`HKLM\SYSTEM\CurrentControlSet\Control\Session Manager\KnownDLLs`.
