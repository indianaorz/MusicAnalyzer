# GraphDAW Hello

Small native Windows/CMake toolchain probe for MusicGraphDAW.

It validates:

- Visual Studio 2022 generator discovery
- MSVC compile and link
- Win32 GUI subsystem
- basic native UI drawing

Build from Windows PowerShell:

```powershell
cd C:\Users\leeor\FFCO\MusicAnalyzerDAW
cmake -S graphdaw_hello -B graphdaw_hello\build\vs2022 -G "Visual Studio 17 2022" -A x64
cmake --build graphdaw_hello\build\vs2022 --config Debug
```

Run:

```powershell
.\graphdaw_hello\build\vs2022\Debug\graphdaw_hello.exe
```
