# libffi 3.4.6 (Win64 Editor)

Official MIT release: https://github.com/libffi/libffi/releases/tag/v3.4.6
`provenance.json` records the official archive SHA256, every unmodified vendored source, configured headers, and static library checksum. Only the call/CIF backend is linked; the closure allocator is not included. No executable memory is allocated by this integration.

From the AutoBind plugin root, rebuild using a Windows MSVC x64 installation:

```powershell
./Build/build-libffi-win64.ps1 -ObjectRoot <temporary-output-directory>
```

The script selects MSVC through vswhere, compiles C with `/O2 /MD`, preprocesses the upstream Intel assembly and assembles it with ml64, then archives with `/Brepro`. `include/win64/ffi.h` substitutes X86_WIN64, version 3.4.6, and HAVE_LONG_DOUBLE=0 into upstream ffi.h.in. `fficonfig.h` enables standard headers/memcpy/alloca, sets 8-byte size_t/double/long double, and disables ELF visibility. The original sources, including the unused closure entry points in the Win64 backend, are unchanged.

The static archive is an implementation dependency of AngelscriptAutoBindGenerator only. It contains no API-specific bindings. Other platforms do not include or link this backend; they require their own configured libffi build and validated platform declaration data.
