include_guard(GLOBAL)

# Specifies a cache string and previous values to forcibly migrate from
macro(_aurora_dependency_version name value doc)
  set(_aurora_old_defaults ${ARGN})
  if (DEFINED CACHE{${name}} AND ${name} IN_LIST _aurora_old_defaults)
    message(STATUS "aurora: Migrating ${name} from old default ${${name}} to ${value}")
    set(${name} "${value}" CACHE STRING "${doc}" FORCE)
  else ()
    set(${name} "${value}" CACHE STRING "${doc}")
  endif ()
  unset(_aurora_old_defaults)
endmacro()

# Dependency versions
_aurora_dependency_version(AURORA_DAWN_VERSION "v20260807.225922" "Dawn prebuilt version tag (https://github.com/encounter/dawn/releases)"
        "v20260523.201736" "v20260603.191052" "v20260618.032059") # Previous versions
_aurora_dependency_version(AURORA_DAWN_REF "1155e0ed531126f33a1279afa029349651ca1c93" "Dawn commit ref (https://github.com/encounter/dawn)"
        "9aa45f938d4b36626722bbfdc2f18447179337e6" "13abc3bc8ea2d3c2050f9e77a12d012108ceee24" "266c1cf8de969a364afa4fa49311631fc99a881e") # Previous versions
_aurora_dependency_version(AURORA_SDL3_VERSION "3.4.20" "SDL3 prebuilt version tag (https://github.com/libsdl-org/SDL/releases)"
        "3.4.10") # Previous versions
_aurora_dependency_version(AURORA_SDL3_REF "refs/tags/release-3.4.20" "SDL3 commit ref (https://github.com/libsdl-org/SDL)"
        "refs/tags/release-3.4.10") # Previous versions
_aurora_dependency_version(AURORA_NOD_VERSION "v2.0.0-alpha.12" "nod version tag (https://github.com/encounter/nod/releases)"
        "v2.0.0-alpha.10" "v2.0.0-alpha.11") # Previous versions

# SHA-256 of the packages above, as GitHub gives them for each release's files. Another version, or a URL of one's own,
# needs its own: AURORA_DAWN_PACKAGE_HASH, AURORA_SDL3_PACKAGE_HASH.
set(_aurora_sha256_dawn_v20260807.225922_windows-amd64 42a7a295c87b2e8a36312e2f84a5823aac63325e8e1d271bc7ced6f83bfb075f)
set(_aurora_sha256_dawn_v20260807.225922_windows-arm64 764e7d9a12e3c8743211087dd184cb76342cbba4946fb81e89d8136560df5d89)
set(_aurora_sha256_dawn_v20260807.225922_linux-x86_64 2a4523426ab9b3a8970b4e151c3b005304ad37c2c01bcff80c78fffe486fc768)
set(_aurora_sha256_dawn_v20260807.225922_linux-aarch64 581794bf00ae8dcd437ca092df126b1663617b546899cb4945ca7efdbf7a6e1e)
set(_aurora_sha256_dawn_v20260807.225922_android-aarch64 76427f76b30071bdaea0a9a2c25a78650c33bebedf7e1a0e873084b0a61616c1)
set(_aurora_sha256_sdl3_3.4.20_amd64 53fe83d1ed76a76873cd9e852ccfddb68aeef394650377de1de26741663031f9)
set(_aurora_sha256_sdl3_3.4.20_x86 f48df1845bb644675d65a3edecccc3e080de1373b28a15eb15b1268416ea4212)
set(_aurora_sha256_sdl3_3.4.20_source 5cb56d4223a41283f3c2baf6f1263fba171692409ae405a50417a7c8e7e28deb)

# <out>: the arguments that hold a download to its SHA-256
function(_aurora_held_to out name hash)
  if (NOT hash)
    message(FATAL_ERROR "aurora: no SHA-256 is known for this ${name}: give its own (cmake/AuroraDependencyVersions.cmake)")
  endif ()
  set(${out} URL_HASH SHA256=${hash} PARENT_SCOPE)
endfunction()
