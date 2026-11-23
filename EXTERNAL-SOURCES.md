# External sources

This repository holds SFF's own code. The libraries it builds against are not copied in,
but they are pinned to exact versions so the build is reproducible.

## SE 1.5.97 / AE 1.6.x build (build.bat)

- CommonLibSSE-NG (CharmedBaryon), commit b93280e832f263dbef44e44cbe2936622a02f91a
  https://github.com/CharmedBaryon/CommonLibSSE-NG
  `CMakeLists.txt` uses a local checkout if one exists, and fetches this commit otherwise.

## 1.7.x build (build17.bat)

- CommonLibSSE-NG 16.10.0 (alandtse), GPL-3.0-or-later
  https://github.com/alandtse/CommonLibSSE-NG/tree/v16.10.0
  Put it in `extern/clib17/`, or put a zip of it at `extern/clib17.zip` and
  `build17.bat` will unpack it.

## Both builds (installed by vcpkg from vcpkg.json)

vcpkg baseline 1dc5ee30eb1032221d29f281f4a94b73f06b4284, triplet x64-windows-static-md:

- spdlog 1.14.1 - https://github.com/gabime/spdlog/tree/v1.14.1
- {fmt} 10.2.1 - https://github.com/fmtlib/fmt/tree/10.2.1
- rapidcsv 8.82 - https://github.com/d99kris/rapidcsv/tree/v8.82
- DirectXTK jun2024 (1.7.x build only) - https://github.com/microsoft/DirectXTK/tree/jun2024
- DirectXMath feb2024 (1.7.x build only) - https://github.com/microsoft/DirectXMath/tree/feb2024

## Complete corresponding source

Each GitHub Release has a single source zip attached. It contains everything above at
these exact versions, already unpacked, so the 1.7.x build can be rebuilt without
downloading anything else.
