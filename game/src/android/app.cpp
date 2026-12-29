// The game as an Android library: its entry point (SDL's activity calls SDL_main on a thread of its own) and what it
// asks of the system (app.h).
#include "app.h"

#include <SDL3/SDL_system.h>
#include <fcntl.h>
#include <jni.h>
#include <media/NdkMediaCodec.h>
#include <media/NdkMediaExtractor.h>
#include <sys/stat.h>
#include <unistd.h>

#include <memory>
#include <thread>

#include "../common/environment.h"

int mgsttMain(int argc, char** argv);  // main.cpp's main

extern "C" __attribute__((visibility("default"))) int SDL_main(int argc, char** argv) {
    // The files that come with the game, unpacked by the start screen: SDL's base path is the working folder here
    if (const char* base = environment::get("MGSTT_BASE_DIR"); base && chdir(base) != 0) return 1;
    return mgsttMain(argc, argv);
}

namespace rt::android {
namespace {

// The guest's code runs on stacks of its own, where Java refuses to run: the call goes to a thread with a plain one.
template <class F>
void inJava(F&& call) {
    std::thread([&] {
        auto* env = static_cast<JNIEnv*>(SDL_GetAndroidJNIEnv());
        auto activity = static_cast<jobject>(SDL_GetAndroidActivity());
        if (!env || !activity) return;
        call(env, activity, env->GetObjectClass(activity));
        if (env->ExceptionCheck()) {
            env->ExceptionDescribe();
            env->ExceptionClear();
        }
    }).join();
}

struct Receiver {
    const std::function<bool(const char*, size_t, uint64_t)>& received;
};

}  // namespace

void restart(bool toTitle, bool toLauncher) {
    inJava([&](JNIEnv* env, jobject activity, jclass type) {
        if (const jmethodID method = env->GetMethodID(type, "restart", "(ZZ)V"))
            env->CallVoidMethod(activity, method, jboolean(toTitle), jboolean(toLauncher));
    });
}

void leave() {
    inJava([](JNIEnv* env, jobject activity, jclass type) {
        if (const jmethodID method = env->GetMethodID(type, "leave", "()V")) env->CallVoidMethod(activity, method);
    });
}

int fetch(const http::Request& r, const std::function<bool(const char*, size_t, uint64_t)>& received) {
    int status = 0;
    inJava([&](JNIEnv* env, jobject, jclass type) {
        const jmethodID method = env->GetStaticMethodID(
            type, "fetch", "(Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;[B[Ljava/lang/String;IJ)I");
        if (!method) return;
        jbyteArray post = nullptr;
        if (!r.post.empty()) {
            post = env->NewByteArray(jsize(r.post.size()));
            env->SetByteArrayRegion(post, 0, jsize(r.post.size()), reinterpret_cast<const jbyte*>(r.post.data()));
        }
        const jobjectArray headers =
            env->NewObjectArray(jsize(r.headers.size()), env->FindClass("java/lang/String"), nullptr);
        for (size_t i = 0; i < r.headers.size(); i++)
            env->SetObjectArrayElement(headers, jsize(i), env->NewStringUTF(r.headers[i].c_str()));
        Receiver receiver{received};
        status = env->CallStaticIntMethod(
            type, method, env->NewStringUTF(r.url.c_str()), env->NewStringUTF(r.userAgent.c_str()),
            env->NewStringUTF(r.contentType.empty() ? "application/x-www-form-urlencoded" : r.contentType.c_str()),
            post, headers, jint(r.timeoutSeconds), reinterpret_cast<jlong>(&receiver));
    });
    return status;
}

// Any compressed audio file the system can play, as 16-bit samples
bool decodeAudio(const std::string& path, std::vector<int16_t>& out, int& rate, int& channels) {
    out.clear();
    const int fd = open(path.c_str(), O_RDONLY | O_CLOEXEC);
    struct stat info{};
    if (fd < 0 || fstat(fd, &info) != 0) return false;
    const std::unique_ptr<AMediaExtractor, media_status_t (*)(AMediaExtractor*)> file(AMediaExtractor_new(),
                                                                                      AMediaExtractor_delete);
    const bool opened = AMediaExtractor_setDataSourceFd(file.get(), fd, 0, info.st_size) == AMEDIA_OK;
    close(fd);
    if (!opened || AMediaExtractor_getTrackCount(file.get()) < 1) return false;
    const std::unique_ptr<AMediaFormat, media_status_t (*)(AMediaFormat*)> format(
        AMediaExtractor_getTrackFormat(file.get(), 0), AMediaFormat_delete);
    const char* kind = nullptr;
    if (!AMediaFormat_getString(format.get(), AMEDIAFORMAT_KEY_MIME, &kind) ||
        !AMediaFormat_getInt32(format.get(), AMEDIAFORMAT_KEY_SAMPLE_RATE, &rate) ||
        !AMediaFormat_getInt32(format.get(), AMEDIAFORMAT_KEY_CHANNEL_COUNT, &channels))
        return false;
    const std::unique_ptr<AMediaCodec, media_status_t (*)(AMediaCodec*)> codec(AMediaCodec_createDecoderByType(kind),
                                                                               AMediaCodec_delete);
    if (!codec || AMediaCodec_configure(codec.get(), format.get(), nullptr, nullptr, 0) != AMEDIA_OK ||
        AMediaCodec_start(codec.get()) != AMEDIA_OK)
        return false;
    AMediaExtractor_selectTrack(file.get(), 0);
    constexpr int64_t kWaitUs = 10000;
    bool sent = false, done = false;
    for (int idle = 0; !done && idle < 200;) {
        if (!sent) {
            if (const ssize_t in = AMediaCodec_dequeueInputBuffer(codec.get(), kWaitUs); in >= 0) {
                size_t room = 0;
                uint8_t* to = AMediaCodec_getInputBuffer(codec.get(), size_t(in), &room);
                const ssize_t bytes = AMediaExtractor_readSampleData(file.get(), to, room);
                sent = bytes < 0;
                AMediaCodec_queueInputBuffer(codec.get(), size_t(in), 0, sent ? 0 : size_t(bytes),
                                             uint64_t(std::max<int64_t>(0, AMediaExtractor_getSampleTime(file.get()))),
                                             sent ? AMEDIACODEC_BUFFER_FLAG_END_OF_STREAM : 0);
                if (!sent) AMediaExtractor_advance(file.get());
            }
        }
        AMediaCodecBufferInfo part{};
        const ssize_t ready = AMediaCodec_dequeueOutputBuffer(codec.get(), &part, kWaitUs);
        if (ready < 0) {
            idle++;
            continue;
        }
        idle = 0;
        size_t size = 0;
        if (const uint8_t* from = AMediaCodec_getOutputBuffer(codec.get(), size_t(ready), &size)) {
            const auto* samples = reinterpret_cast<const int16_t*>(from + part.offset);
            out.insert(out.end(), samples, samples + size_t(part.size) / sizeof *samples);
        }
        done = part.flags & AMEDIACODEC_BUFFER_FLAG_END_OF_STREAM;
        AMediaCodec_releaseOutputBuffer(codec.get(), size_t(ready), false);
    }
    AMediaCodec_stop(codec.get());
    return !out.empty();
}

}  // namespace rt::android

// GameActivity.fetch: a piece of the answer; false ends the transfer
extern "C" JNIEXPORT jboolean JNICALL Java_io_github_rickubik_mgstt_GameActivity_received(JNIEnv* env, jclass, jlong to,
                                                                                          jbyteArray data, jint size,
                                                                                          jlong total) {
    const auto& receiver = *reinterpret_cast<const rt::android::Receiver*>(to);
    std::vector<char> bytes(size_t(size), 0);
    env->GetByteArrayRegion(data, 0, size, reinterpret_cast<jbyte*>(bytes.data()));
    return receiver.received(bytes.data(), bytes.size(), total > 0 ? uint64_t(total) : 0);
}
