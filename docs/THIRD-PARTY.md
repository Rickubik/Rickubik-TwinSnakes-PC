# Third-party software

Written by `python game/tools/third_party.py` from what the build reads; not to be changed by hand. The licenses' whole texts are in
`LICENSES_AND_NOTICES.txt`.

## Kept in the source

| What | Version | License | From |
| --- | --- | --- | --- |
| aurora | commit 377ed36c3c83 (4 November 2026) | MIT | https://github.com/encounter/aurora |
| rcheevos | 12.5.0 | MIT | https://github.com/RetroAchievements/rcheevos |

## Downloaded by the build

A download whose SHA-256 is another stops the build.

| What | Version | License | For | From |
| --- | --- | --- | --- | --- |
| Abseil | 20240722.0 | Apache-2.0 | containers | https://github.com/abseil/abseil-cpp |
| Dawn and Tint, with the DirectX Shader Compiler on Windows | 20260807.225922 | BSD-3-Clause; NCSA (the compiler) | Direct3D 12 and Vulkan through WebGPU | https://github.com/encounter/dawn |
| Dear ImGui | 1.91.9b-docking | MIT | the menu, and what is drawn over the picture | https://github.com/ocornut/imgui |
| fmt | 12.1.0 | MIT | text | https://github.com/fmtlib/fmt |
| FreeType | 2.14.3 | FTL | the letters | https://files.twilitrealm.dev/freetype-2.14.3.tar.gz |
| JSON for Modern C++ | 3.12.0 | MIT | the controllers' profiles | https://github.com/nlohmann/json |
| libpng | 1.6.58 | libpng-2.0 | pictures | https://github.com/pnggroup/libpng |
| SDL 3 | 3.4.20 | Zlib | windows, sound, controllers | https://github.com/libsdl-org/SDL |
| SQLite | 3.51.3 | public domain | the shaders' cache | https://sqlite.org/2026/sqlite-amalgamation-3510300.zip |
| Tracy | 0.14.1 | BSD-3-Clause | measures while developing; off in every package | https://github.com/wolfpld/tracy |
| xxHash | 0.8.3 | BSD-2-Clause | names of textures, checksums of save states | https://github.com/Cyan4973/xxHash |
| zlib-ng | 2.3.3 | Zlib | PNG, GCZ, texture packs | https://github.com/zlib-ng/zlib-ng |
| Zstandard | 1.5.7 | BSD-3-Clause | RVZ, save states, packs | https://github.com/facebook/zstd |

| What | Package | SHA-256 |
| --- | --- | --- |
| Abseil | source | `f50e5ac311a81382da7fa75b97310e4b9006474f9560ac46f54a9967f07d4ae3` |
| Dawn | windows-amd64 | `42a7a295c87b2e8a36312e2f84a5823aac63325e8e1d271bc7ced6f83bfb075f` |
| Dawn | windows-arm64 | `764e7d9a12e3c8743211087dd184cb76342cbba4946fb81e89d8136560df5d89` |
| Dawn | linux-x86_64 | `2a4523426ab9b3a8970b4e151c3b005304ad37c2c01bcff80c78fffe486fc768` |
| Dawn | linux-aarch64 | `581794bf00ae8dcd437ca092df126b1663617b546899cb4945ca7efdbf7a6e1e` |
| Dawn | android-aarch64 | `76427f76b30071bdaea0a9a2c25a78650c33bebedf7e1a0e873084b0a61616c1` |
| Dear ImGui | source | `466fdef9b18de15f0bb6e288e3d00ffa3d82200ec458ce5e4f724a161d9528a5` |
| fmt | source | `ea7de4299689e12b6dddd392f9896f08fb0777ac7168897a244a6d6085043fea` |
| FreeType | source | `e61b31ab26358b946e767ed7eb7f4bb2e507da1cfefeb7a8861ace7fd5c899a1` |
| JSON for Modern C++ | source | `42f6e95cad6ec532fd372391373363b62a14af6d771056dbfc86160e6dfff7aa` |
| libpng | source | `a9d4df463d36a6e5f9c29bd6f4967312d17e996c1854f3511f833924eb1993cf` |
| SDL 3 | amd64 | `53fe83d1ed76a76873cd9e852ccfddb68aeef394650377de1de26741663031f9` |
| SDL 3 | x86 | `f48df1845bb644675d65a3edecccc3e080de1373b28a15eb15b1268416ea4212` |
| SDL 3 | source | `5cb56d4223a41283f3c2baf6f1263fba171692409ae405a50417a7c8e7e28deb` |
| SQLite | source | `acb1e6f5d832484bf6d32b681e858c38add8b2acdfd42ac5df24b8afb46552b4` |
| Tracy | source | `908f3a2917fa86a247abfcf85dcf04bad1db6986a4d40f94b70512f3e9e98d5b` |
| xxHash | source | `aae608dfe8213dfd05d909a57718ef82f30722c392344583d3f39050c7f29a80` |
| zlib-ng | source | `f9c65aa9c852eb8255b636fd9f07ce1c406f061ec19a2e7d508b318ca0c907d1` |
| Zstandard | source | `eb33e51f49a15e023950cd7825ca74a4a2b43db8354825ac24fc1b7ee09e6fa3` |

## Programs the installer has with it

As their makers release them.

| What | Files | Version | License | From |
| --- | --- | --- | --- | --- |
| Zstandard | zstd.exe | 1.5.7 | BSD-3-Clause | https://github.com/facebook/zstd |
| Xdelta | xdelta.exe | 3.1.0 | Apache-2.0 | https://github.com/jmacd/xdelta |
| XZ Utils | xzdec.exe, liblzma-5.dll | 5.8.4 | 0BSD | https://tukaani.org/xz/ |
