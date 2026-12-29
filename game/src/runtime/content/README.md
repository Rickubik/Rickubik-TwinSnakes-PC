# The extra content, installed by the game itself

For the systems without the Windows installer. `content.cpp` reads the server's list, downloads with resume, checks each
file and puts it in the player's folder.

- `json.cpp` reads the list, `pack_streams.cpp` a pack (plain, zstd or xz), `xz_stream.cpp` the xz container, `sha256.h`
  checks, `vcdiff.cpp` makes a file from one of the player's own disc and a patch.

What comes from the server is not trusted: every size is checked before it is used, and a file counts only with its hash.
