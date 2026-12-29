// Discord Rich Presence over the Discord app's local pipe (\\.\pipe\discord-ipc-0..9).
//
// Each message is a frame: a little-endian u32 opcode (0 handshake, 1 frame, 2 close, 3 ping,
// 4 pong), a u32 length and that many bytes of JSON. The worker opens the pipe, says hello with
// the application ID, waits for READY and then sends SET_ACTIVITY whenever what the player sees
// changes, at most one every 5 s (Discord accepts 5 updates in 20 s). Turning the setting off
// clears the activity and closes the pipe; a missing or closed Discord app is tried again every
// 30 s. Nothing but the application ID and the activity below ever leaves the process.
#include "discord_presence.h"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <cstdio>
#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <mutex>
#include <string>
#include <thread>
#if defined(_WIN32)
#include <windows.h>
#else
#include <fcntl.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>
#endif

#include "runtime.h"
#include "settings.h"
#include "stage_area.h"

#ifndef MGSTT_DISCORD_APP_ID
#define MGSTT_DISCORD_APP_ID ""
#endif
#ifndef MGSTT_DISCORD_PROJECT_URL
#define MGSTT_DISCORD_PROJECT_URL ""
#endif
#ifndef MGSTT_DISCORD_INVITE
#define MGSTT_DISCORD_INVITE ""
#endif

namespace rt::presence {
namespace {

using Clock = std::chrono::steady_clock;

enum class Status : int { NotBuilt, TestRun, Off, NoDiscord, Shown, Refused };

// ---- what the game shows (written by the game's threads, read by the worker) ----
struct View {
    bool launcher = false;
    Scene scene = Scene::Starting;
    std::string area;  // the area last played ("" none yet)
    bool codec = false;
    bool operator==(const View&) const = default;
};

std::mutex s_mutex;
std::condition_variable s_wake;
View s_view;
bool s_started = false;
std::atomic<int> s_status{int(Status::NotBuilt)};
std::int64_t s_since = 0;  // unix seconds the session started (Discord's "elapsed")

std::string jsonString(const std::string& s) {
    std::string o = "\"";
    for (unsigned char c : s) {
        if (c == '"' || c == '\\') {
            o += '\\';
            o += char(c);
        } else if (c < 0x20) {
            char b[8];
            snprintf(b, sizeof b, "\\u%04x", c);
            o += b;
        } else {
            o += char(c);
        }
    }
    return o + '"';
}

// the value of a top-level string field in a reply ("" when absent); enough for "evt" and "message"
std::string field(const std::string& json, const char* name) {
    const std::string key = std::string("\"") + name + "\"";
    size_t at = json.find(key);
    if (at == std::string::npos) return {};
    at = json.find(':', at + key.size());
    if (at == std::string::npos) return {};
    at = json.find_first_not_of(" \t", at + 1);
    if (at == std::string::npos || json[at] != '"') return {};
    std::string v;
    for (size_t i = at + 1; i < json.size() && json[i] != '"'; ++i) {
        if (json[i] == '\\' && i + 1 < json.size()) ++i;
        v += json[i];
    }
    return v;
}

// ---- the pipe to the Discord app ----
class Pipe {
public:
    ~Pipe() { close(); }

#if !defined(_WIN32)
    // A socket in the session's folder; Discord from Flatpak or Snap has it a folder further in
    bool open() {
        const char* base = envGet("XDG_RUNTIME_DIR");
        for (const char* other : {"TMPDIR", "TMP", "TEMP"})
            if (!base || !*base) base = envGet(other);
        const std::string folder = base && *base ? base : "/tmp";
        for (const char* in : {"/", "/app/com.discordapp.Discord/", "/snap.discord/"})
            for (int i = 0; i < 10 && !isOpen(); ++i) {
                sockaddr_un at{};
                at.sun_family = AF_UNIX;
                const std::string path = folder + in + "discord-ipc-" + std::to_string(i);
                if (path.size() >= sizeof at.sun_path) continue;
                memcpy(at.sun_path, path.c_str(), path.size() + 1);
                fd_ = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
                if (fd_ >= 0 && ::connect(fd_, reinterpret_cast<const sockaddr*>(&at), sizeof at) != 0) close();
            }
        return isOpen();
    }

    void close() {
        if (fd_ >= 0) ::close(fd_);
        fd_ = -1;
        pending_.clear();
    }

    bool isOpen() const { return fd_ >= 0; }

    bool writeAll(const std::string& frame) {
        for (size_t done = 0; done < frame.size();) {
            const ssize_t n = ::send(fd_, frame.data() + done, frame.size() - done, MSG_NOSIGNAL);
            if (n <= 0) return false;
            done += size_t(n);
        }
        return true;
    }

    // what has arrived, without waiting (false: the socket closed)
    bool readReady() {
        char buf[4096];
        for (;;) {
            const ssize_t n = ::recv(fd_, buf, sizeof buf, MSG_DONTWAIT);
            if (n > 0) pending_.append(buf, size_t(n));
            else return n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK);
        }
    }
#else
    bool open() {
        for (int i = 0; i < 10 && h_ == INVALID_HANDLE_VALUE; ++i) {
            wchar_t name[40];
            swprintf(name, 40, L"\\\\.\\pipe\\discord-ipc-%d", i);
            h_ = CreateFileW(name, GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, 0, nullptr);
        }
        return h_ != INVALID_HANDLE_VALUE;
    }

    void close() {
        if (h_ != INVALID_HANDLE_VALUE) CloseHandle(h_);
        h_ = INVALID_HANDLE_VALUE;
        pending_.clear();
    }

    bool isOpen() const { return h_ != INVALID_HANDLE_VALUE; }

    bool writeAll(const std::string& frame) {
        DWORD done = 0;
        return WriteFile(h_, frame.data(), DWORD(frame.size()), &done, nullptr) && done == frame.size();
    }

    // what has arrived, without waiting (false: the pipe closed)
    bool readReady() {
        DWORD ready = 0;
        if (!PeekNamedPipe(h_, nullptr, 0, nullptr, &ready, nullptr)) return false;
        if (!ready) return true;
        const size_t had = pending_.size();
        pending_.resize(had + ready);
        DWORD got = 0;
        if (!ReadFile(h_, pending_.data() + had, ready, &got, nullptr)) return false;
        pending_.resize(had + got);
        return true;
    }
#endif

    bool send(std::uint32_t op, const std::string& body) {
        if (!isOpen()) return false;
        std::string frame(8, '\0');
        const std::uint32_t len = std::uint32_t(body.size());
        memcpy(frame.data(), &op, 4);
        memcpy(frame.data() + 4, &len, 4);
        frame += body;
        if (!writeAll(frame)) {
            close();
            return false;
        }
        return true;
    }

    // the next whole frame the app sent, without blocking (false: none yet, or the pipe closed)
    bool receive(std::uint32_t& op, std::string& body) {
        if (!isOpen()) return false;
        if (!readReady()) {
            close();
            return false;
        }
        if (pending_.size() < 8) return false;
        std::uint32_t len = 0;
        memcpy(&op, pending_.data(), 4);
        memcpy(&len, pending_.data() + 4, 4);
        if (len > (1u << 20)) {  // not Discord talking
            close();
            return false;
        }
        if (pending_.size() < 8 + size_t(len)) return false;
        body.assign(pending_, 8, len);
        pending_.erase(0, 8 + size_t(len));
        return true;
    }

private:
#if defined(_WIN32)
    HANDLE h_ = INVALID_HANDLE_VALUE;
#else
    int fd_ = -1;
#endif
    std::string pending_;
};

enum : std::uint32_t { kHello = 0, kFrame = 1, kClose = 2, kPing = 3, kPong = 4 };

// handshake and READY (true: the app took the application ID)
bool greet(Pipe& pipe) {
    if (!pipe.send(kHello, std::string("{\"v\":1,\"client_id\":") + jsonString(MGSTT_DISCORD_APP_ID) + "}"))
        return false;
    const auto until = Clock::now() + std::chrono::seconds(5);
    while (pipe.isOpen() && Clock::now() < until) {
        std::uint32_t op;
        std::string body;
        while (pipe.receive(op, body)) {
            if (op == kFrame && field(body, "evt") == "READY") return true;
            if (op == kClose || field(body, "evt") == "ERROR") {
                logf("presence", "the Discord app refused the connection: %s", field(body, "message").c_str());
                pipe.close();
                return false;
            }
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }
    pipe.close();
    return false;
}

std::string activityJson(const View& v) {
    std::string details, state;
    if (v.launcher) {
        details = "In the launcher";
    } else {
        switch (v.scene) {
        case Scene::Starting: details = "Starting the game"; break;
        case Scene::Title: details = "Title screen"; break;
        case Scene::Playing:
            details = v.area.empty() ? "Shadow Moses Island" : v.area;
            state = v.codec ? "On the codec" : "Sneaking";
            break;
        case Scene::Cutscene:
            details = v.area.empty() ? "Shadow Moses Island" : v.area;
            state = "Watching a cutscene";
            break;
        }
    }
    std::string a = "{\"details\":" + jsonString(details);
    if (!state.empty()) a += ",\"state\":" + jsonString(state);
    a += ",\"timestamps\":{\"start\":" + std::to_string(s_since) + "}";
    a += ",\"assets\":{\"large_image\":\"mgstt\",\"large_text\":\"Metal Gear Solid: The Twin Snakes\"}";
    std::string buttons;
    if (*MGSTT_DISCORD_PROJECT_URL)
        buttons += "{\"label\":\"Get MGSTT\",\"url\":" + jsonString(MGSTT_DISCORD_PROJECT_URL) + "}";
    if (*MGSTT_DISCORD_INVITE) {
        if (!buttons.empty()) buttons += ',';
        buttons += "{\"label\":\"Community\",\"url\":" + jsonString(MGSTT_DISCORD_INVITE) + "}";
    }
    if (!buttons.empty()) a += ",\"buttons\":[" + buttons + "]";
    return a + "}";
}

unsigned long processId() {
#if defined(_WIN32)
    return GetCurrentProcessId();
#else
    return (unsigned long)getpid();
#endif
}

bool setActivity(Pipe& pipe, const std::string& activity, unsigned nonce) {
    const std::string body = "{\"cmd\":\"SET_ACTIVITY\",\"args\":{\"pid\":" + std::to_string(processId()) +
                             (activity.empty() ? std::string() : ",\"activity\":" + activity) + "},\"nonce\":\"" +
                             std::to_string(nonce) + "\"}";
    return pipe.send(kFrame, body);
}

void worker() {
    Pipe pipe;
    std::string shown;  // the activity Discord has now ("" none)
    unsigned nonce = 0;
    Clock::time_point lastSend{}, nextTry{};
    for (;;) {
        View v;
        {
            std::unique_lock lock(s_mutex);
            s_wake.wait_for(lock, std::chrono::seconds(1));
            v = s_view;
        }
        const auto now = Clock::now();
        // replies and pings
        std::uint32_t op;
        std::string body;
        while (pipe.receive(op, body)) {
            if (op == kPing) pipe.send(kPong, body);
            if (op == kClose) pipe.close();
        }
        if (!settings::get().discordPresence) {
            if (pipe.isOpen()) {
                setActivity(pipe, {}, ++nonce);
                pipe.close();
                logf("presence", "off: cleared");
            }
            shown.clear();
            s_status = int(Status::Off);
            continue;
        }
        if (!pipe.isOpen()) {
            shown.clear();
            if (now < nextTry) continue;
            nextTry = now + std::chrono::seconds(30);
            if (!pipe.open()) {
                s_status = int(Status::NoDiscord);
                continue;
            }
            if (!greet(pipe)) {
                s_status = int(Status::Refused);
                continue;
            }
            logf("presence", "connected to the Discord app");
        }
        s_status = int(Status::Shown);
        const std::string want = activityJson(v);
        if (want == shown || now - lastSend < std::chrono::seconds(5)) continue;
        if (setActivity(pipe, want, ++nonce)) {
            shown = want;
            lastSend = now;
        }
    }
}

}  // namespace

void start() {
    if (!*MGSTT_DISCORD_APP_ID) return;  // Status::NotBuilt
    if (envFlag("MGSTT_BACKGROUND") || envFlag("MGSTT_HEADLESS") || rt::envGet("MGSTT_INPUT")) {
        s_status = int(Status::TestRun);
        return;
    }
    {
        std::lock_guard lock(s_mutex);
        if (s_started) return;
        s_started = true;
    }
    s_since = std::int64_t(time(nullptr));
    s_status = int(Status::Off);
    std::thread(worker).detach();
}

void setLauncher(bool open) {
    std::lock_guard lock(s_mutex);
    if (s_view.launcher == open) return;
    s_view.launcher = open;
    s_wake.notify_one();
}

void update(Scene scene, const std::string& stage, bool codec) {
    const char* area = scene == Scene::Playing ? stagearea::name(stage) : "";
    std::lock_guard lock(s_mutex);
    View v = s_view;
    v.scene = scene;
    v.codec = scene == Scene::Playing && codec;
    if (*area) v.area = area;
    if (scene == Scene::Title) v.area.clear();
    if (v == s_view) return;
    s_view = std::move(v);
    s_wake.notify_one();
}

std::string statusText() {
    switch (Status(s_status.load())) {
    case Status::NotBuilt: return "Not available in this build.";
    case Status::TestRun: return "Off in automated test runs.";
    case Status::Off: return "Off: nothing is sent to Discord.";
    case Status::NoDiscord: return "The Discord app is not running on this PC.";
    case Status::Shown: return "Shown on your Discord profile.";
    case Status::Refused: return "The Discord app refused the connection (the log says why).";
    }
    return {};
}

}  // namespace rt::presence
