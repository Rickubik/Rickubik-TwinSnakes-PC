// What the start screen (java/.../StartActivity.java) needs before the game's library: the edition of a chosen disc, and
// that library loaded at a fixed address, as save states keep return addresses into it (runtime/savestate.h).
#include <android/dlext.h>
#include <dlfcn.h>
#include <jni.h>
#include <sys/mman.h>

#include <cstdlib>
#include <string>

#include "../common/edition.h"
#include "build_info.h"

// what this library was made from, for whoever looks at the file
extern "C" __attribute__((visibility("default"), used)) const char mgsttBuild[] =
    "MGSTT " MGSTT_VERSION " (" MGSTT_GIT_COMMIT ", " MGSTT_GIT_DATE ")";

namespace {
constexpr uintptr_t kFixedAddress = 0x0000003000000000;  // (after the guest's memory and stacks, runtime/memory.cpp)
constexpr size_t kRoom = size_t(1) << 30;

std::string text(JNIEnv* env, jstring from) {
    const char* chars = env->GetStringUTFChars(from, nullptr);
    std::string out = chars ? chars : "";
    if (chars) env->ReleaseStringUTFChars(from, chars);
    return out;
}
}  // namespace

// "<edition> <disc, 1 or 2>", or "?" and why it will not do
extern "C" JNIEXPORT jstring JNICALL Java_io_github_rickubik_mgstt_Native_identify(JNIEnv* env, jclass, jstring path) {
    const disc::Edition d = disc::edition(text(env, path));
    return env->NewStringUTF((d.error.empty() ? d.config + " " + std::to_string(d.number + 1) : "?" + d.error).c_str());
}

extern "C" JNIEXPORT void JNICALL Java_io_github_rickubik_mgstt_Native_environment(JNIEnv* env, jclass, jstring name,
                                                                                   jstring value) {
    setenv(text(env, name).c_str(), text(env, value).c_str(), 1);
}

// null, or what went wrong. The same library asked for again by its name is this one.
extern "C" JNIEXPORT jstring JNICALL Java_io_github_rickubik_mgstt_Native_load(JNIEnv* env, jclass, jstring library) {
    const std::string name = text(env, library);
    android_dlextinfo where{};
    where.reserved_addr = mmap(reinterpret_cast<void*>(kFixedAddress), kRoom, PROT_NONE,
                               MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
    where.reserved_size = kRoom;
    const bool fixed = where.reserved_addr == reinterpret_cast<void*>(kFixedAddress);
    if (fixed) where.flags = ANDROID_DLEXT_RESERVED_ADDRESS;
    else if (where.reserved_addr != MAP_FAILED) munmap(where.reserved_addr, kRoom);
    void* loaded = android_dlopen_ext(name.c_str(), RTLD_NOW | RTLD_GLOBAL, fixed ? &where : nullptr);
    return loaded ? nullptr : env->NewStringUTF(dlerror());
}
