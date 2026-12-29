// Updates. Windows: new versions come from verified MGSTT packages, installed by the launcher; the game only reports
// its version. A Linux AppImage (APPIMAGE set by its runtime) updates itself: at start, with check_updates on, it asks
// GitHub for the latest release; the menu's GAME page offers it; the new AppImage is downloaded next to this one,
// checked against the release's SHA256SUMS.txt and put in its place, and MGSTT restarts into it. Started unpacked from
// a folder (RecompLauncher, which updates it itself) there is no APPIMAGE and nothing is asked.
#include "update.h"

#if defined(__linux__) && !defined(__ANDROID__)
#include <sys/stat.h>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <thread>
#include <vector>

#include "content/json.h"
#include "content/sha256.h"
#include "http.h"
#include "settings.h"
#endif

namespace rt::update {
const char* version() { return MGSTT_VERSION; }

#if defined(__linux__) && !defined(__ANDROID__)
namespace {

constexpr const char* kLatest = "https://api.github.com/repos/Rickubik/Rickubik-TwinSnakes-PC/releases/latest";

std::mutex s_m;
Status s_st;
std::string s_url, s_sumsUrl, s_newPath;
bool s_busy = false;

std::string image() {
    const char* p = getenv("APPIMAGE");
    return p && *p ? p : "";
}

const char* arch() {
#if defined(__aarch64__)
    return "aarch64";
#else
    return "x86_64";
#endif
}

std::vector<int> parts(const std::string& v) {
    std::vector<int> out;
    size_t i = v.size() && (v[0] == 'v' || v[0] == 'V') ? 1 : 0;
    while (i < v.size() && isdigit(static_cast<unsigned char>(v[i]))) {
        out.push_back(atoi(v.c_str() + i));
        while (i < v.size() && isdigit(static_cast<unsigned char>(v[i]))) i++;
        if (i < v.size() && v[i] == '.') i++;
        else break;
    }
    return out;
}

int compare(const std::string& a, const std::string& b) {
    const std::vector<int> x = parts(a), y = parts(b);
    for (size_t i = 0; i < std::max(x.size(), y.size()); i++) {
        const int p = i < x.size() ? x[i] : 0, q = i < y.size() ? y[i] : 0;
        if (p != q) return p < q ? -1 : 1;
    }
    return 0;
}

void phase(Phase p, const std::string& error = {}) {
    std::lock_guard lk(s_m);
    s_st.phase = p;
    s_st.error = error;
}

http::Request request(const std::string& url) {
    http::Request r;
    r.url = url;
    r.userAgent = std::string("MGSTT/") + version();
    r.headers = {"Accept: application/vnd.github+json"};
    return r;
}

void installNow();

void checkNow() {
    phase(Phase::Checking);
    // (tests, MGSTT_DEV=1: MGSTT_UPDATE_LATEST=<url> answers in GitHub's place)
    const char* other = envGet("MGSTT_UPDATE_LATEST");
    const http::Response res = http::fetch(request(other && *other ? other : kLatest));
    content::Json rel;
    if (!res.ok || res.status != 200 || !content::Json::parse(res.body, rel)) {
        logf("update", "GitHub did not answer the update check (status %d)", res.status);
        phase(Phase::Idle);
        return;
    }
    std::string latest = rel["tag_name"].text;
    if (!latest.empty() && (latest[0] == 'v' || latest[0] == 'V')) latest.erase(0, 1);
    const std::string asset = "MGSTT-" + latest + "-" + arch() + ".AppImage";
    std::string url, sums;
    u64 total = 0;
    for (const content::Json& a : rel["assets"].list) {
        if (a["name"].text == asset) url = a["browser_download_url"].text, total = a["size"].size();
        else if (a["name"].text == "SHA256SUMS.txt") sums = a["browser_download_url"].text;
    }
    const bool newer = !latest.empty() && compare(latest, version()) > 0;
    {
        std::lock_guard lk(s_m);
        s_url = url;
        s_sumsUrl = sums;
        s_st.latest = latest;
        s_st.pageUrl = rel["html_url"].text;
        s_st.asset = asset;
        s_st.total = total;
        s_st.canInstall = !url.empty() && !sums.empty();
        if (s_st.phase == Phase::Checking) s_st.phase = newer ? Phase::Available : Phase::Current;
    }
    logf("update", "latest release %s (this is %s)%s", latest.c_str(), version(),
         !newer        ? ": up to date"
         : url.empty() ? ": no AppImage in it, only its page"
                       : ": offered in the menu");
    // (tests: MGSTT_UPDATE_TEST=install puts it in place at once; the menu restarts into it, menu_page_game.cpp)
    if (newer && !url.empty() && !sums.empty()) {
        const char* t = envGet("MGSTT_UPDATE_TEST");
        if (t && !strcmp(t, "install")) installNow();
    }
}

void installNow() {
    std::string url, sumsUrl, asset;
    {
        std::lock_guard lk(s_m);
        url = s_url, sumsUrl = s_sumsUrl, asset = s_st.asset;
        s_st.got = 0;
    }
    phase(Phase::Downloading);
    const http::Response sums = http::fetch(request(sumsUrl));
    std::string want;
    if (sums.ok && sums.status == 200) {
        size_t at = 0;
        while (at < sums.body.size()) {
            size_t end = sums.body.find('\n', at);
            if (end == std::string::npos) end = sums.body.size();
            const std::string line = sums.body.substr(at, end - at);
            if (line.size() >= 64 && line.find(asset) != std::string::npos) want = line.substr(0, 64);
            at = end + 1;
        }
    }
    for (char& c : want) c = char(tolower(static_cast<unsigned char>(c)));
    if (want.size() != 64) return phase(Phase::Failed, "The release's list of checksums could not be read.");
    const std::string target = image(), part = target + ".new";
    FILE* f = fopen(part.c_str(), "wb");
    if (!f) return phase(Phase::Failed, "The AppImage's folder cannot be written.");
    http::Request r = request(url);
    r.headers.clear();
    r.timeoutSeconds = 0;
    r.file = f;
    r.progress = [](u64 got, u64 total) {
        std::lock_guard lk(s_m);
        s_st.got = got;
        if (total) s_st.total = total;
        return true;
    };
    const http::Response res = http::fetch(r);
    fclose(f);
    if (!res.ok || res.status != 200) {
        remove(part.c_str());
        return phase(Phase::Failed, "The download did not finish.");
    }
    phase(Phase::Installing);
    content::Sha256 sha;
    if (FILE* in = fopen(part.c_str(), "rb")) {
        std::vector<char> buf(1 << 20);
        size_t n;
        while ((n = fread(buf.data(), 1, buf.size(), in)) > 0) sha.add(buf.data(), n);
        fclose(in);
    }
    if (sha.hex() != want) {
        remove(part.c_str());
        return phase(Phase::Failed, "The download is damaged (its checksum does not match).");
    }
    chmod(part.c_str(), 0755);
    if (rename(part.c_str(), target.c_str()) != 0) {
        remove(part.c_str());
        return phase(Phase::Failed, "The new AppImage could not be put in place of this one.");
    }
    setenv("MGSTT_UPDATED_FROM", version(), 1);  // (the new version says so on its GAME page)
    {
        std::lock_guard lk(s_m);
        s_newPath = target;
    }
    logf("update", "%s is in place of MGSTT %s", asset.c_str(), version());
    phase(Phase::Ready);
}

void run(void (*work)()) {
    {
        std::lock_guard lk(s_m);
        if (s_busy) return;
        s_busy = true;
    }
    std::thread([work] {
        work();
        std::lock_guard lk(s_m);
        s_busy = false;
    }).detach();
}

}  // namespace

bool releaseBuild() { return !image().empty(); }
bool launcherManaged() { return false; }
void init() {
    if (image().empty()) {
        logf("update", "MGSTT %s: not an AppImage, automatic updates off", version());
        return;
    }
    if (const char* from = envGet("MGSTT_UPDATED_FROM"); from && *from) {
        std::lock_guard lk(s_m);
        s_st.phase = Phase::Updated;
        s_st.from = from;
        s_st.latest = version();
        unsetenv("MGSTT_UPDATED_FROM");
        return;
    }
    if (settings::get().checkUpdates) run(checkNow);
    else logf("update", "MGSTT %s: the update check is off", version());
}
void check() {
    if (!image().empty()) run(checkNow);
}
Status status() {
    std::lock_guard lk(s_m);
    return s_st;
}
void install() {
    const Status s = status();
    if (!image().empty() && s.canInstall && (s.phase == Phase::Available || s.phase == Phase::Failed)) run(installNow);
}
std::string restartProgram() {
    std::lock_guard lk(s_m);
    return s_newPath;
}
#else
bool releaseBuild() { return false; }
bool launcherManaged() { return false; }
void init() { logf("update", "MGSTT %s: local package, automatic updates disabled", version()); }
void check() {}
Status status() { return Status{}; }
void install() {}
std::string restartProgram() { return {}; }
#endif
}  // namespace rt::update
