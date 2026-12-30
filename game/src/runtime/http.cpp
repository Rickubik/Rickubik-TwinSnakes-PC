// HTTP(S) for RetroAchievements and the updater: see http.h.
#include "http.h"

#include <algorithm>
#include <cstring>
#include <memory>
#include <vector>

#if defined(_WIN32)
#include <windows.h>
#include <winhttp.h>
#elif defined(__ANDROID__)
#include "../android/app.h"
#else
#include <curl/curl.h>
#include <dlfcn.h>
#endif

namespace rt::http {
namespace {

#if defined(_WIN32)
// Owns a WinHTTP handle and closes it when its request scope ends.
struct WinHttpCloser {
    void operator()(HINTERNET handle) const noexcept {
        if (handle) WinHttpCloseHandle(handle);
    }
};
using WinHttpHandle = std::unique_ptr<void, WinHttpCloser>;
#endif

// The body as it arrives: into the response or the file, with the progress callback.
struct Sink {
    const Request& r;
    Response& out;
    u64 got = 0, total = 0;
    bool cancelled = false;

    bool write(const char* data, size_t size) {
        if (r.file) {
            if (fwrite(data, 1, size, r.file) != size) return false;
        } else {
            out.body.append(data, size);
        }

        got += size;
        if (!r.progress || r.progress(got, total)) return true;
        cancelled = true;
        return false;
    }
};

}  // namespace

#if defined(__ANDROID__)
Response fetch(const Request& r) {
    Response out;
    Sink sink{r, out};
    out.status = android::fetch(r, [&](const char* data, size_t size, u64 total) {
        sink.total = total;
        return sink.write(data, size);
    });
    out.ok = out.status != 0;
    return out;
}
#elif !defined(_WIN32)
namespace {

// The system's libcurl, loaded at the first request: without it the game runs, offline.
struct Curl {
    decltype(&curl_easy_init) init = nullptr;
    decltype(&curl_easy_setopt) setopt = nullptr;
    decltype(&curl_easy_perform) perform = nullptr;
    decltype(&curl_easy_getinfo) getinfo = nullptr;
    decltype(&curl_easy_cleanup) cleanup = nullptr;
    decltype(&curl_slist_append) append = nullptr;
    decltype(&curl_slist_free_all) freeList = nullptr;
    bool ready = false;

    Curl() {
        void* lib = nullptr;
        for (const char* name : {"libcurl.so.4", "libcurl-gnutls.so.4"})
            if (!lib) lib = dlopen(name, RTLD_NOW | RTLD_LOCAL);
        if (!lib) {
            logf("net", "libcurl is not installed: no updates and no RetroAchievements");
            return;
        }
        const auto get = [&](auto& f, const char* name) {
            f = reinterpret_cast<std::remove_reference_t<decltype(f)> >(dlsym(lib, name));
            return f != nullptr;
        };
        ready = get(init, "curl_easy_init") && get(setopt, "curl_easy_setopt") && get(perform, "curl_easy_perform") &&
                get(getinfo, "curl_easy_getinfo") && get(cleanup, "curl_easy_cleanup") &&
                get(append, "curl_slist_append") && get(freeList, "curl_slist_free_all");
    }
};

}  // namespace

Response fetch(const Request& r) {
    static const Curl curl;
    Response out;
    if (!curl.ready) return out;
    const std::unique_ptr<CURL, decltype(curl.cleanup)> easy(curl.init(), curl.cleanup);
    if (!easy) return out;

    Sink sink{r, out};
    std::unique_ptr<curl_slist, decltype(curl.freeList)> headers(nullptr, curl.freeList);
    const auto header = [&](const std::string& line) {
        if (curl_slist* longer = curl.append(headers.get(), line.c_str())) {
            [[maybe_unused]] const curl_slist* const same = headers.release();  // (the list's own head goes on)
            headers.reset(longer);
        }
    };
    if (!r.post.empty())
        header("Content-Type: " + (r.contentType.empty() ? "application/x-www-form-urlencoded" : r.contentType));
    for (const std::string& line : r.headers) header(line);

    const auto set = [&](CURLoption option, auto value) { curl.setopt(easy.get(), option, value); };
    set(CURLOPT_URL, r.url.c_str());
    set(CURLOPT_USERAGENT, r.userAgent.c_str());
    set(CURLOPT_FOLLOWLOCATION, 1L);
    set(CURLOPT_PROTOCOLS_STR, "https,http");
    set(CURLOPT_REDIR_PROTOCOLS_STR, "https,http");
    set(CURLOPT_NOSIGNAL, 1L);
    set(CURLOPT_CONNECTTIMEOUT, 10L);
    set(CURLOPT_LOW_SPEED_LIMIT, 1L);  // (nothing at all for 30 s ends it)
    set(CURLOPT_LOW_SPEED_TIME, 30L);
    if (r.timeoutSeconds > 0) set(CURLOPT_TIMEOUT, long(r.timeoutSeconds));
    if (headers) set(CURLOPT_HTTPHEADER, headers.get());
    if (!r.post.empty()) {
        set(CURLOPT_POSTFIELDSIZE_LARGE, curl_off_t(r.post.size()));
        set(CURLOPT_POSTFIELDS, r.post.c_str());
    }
    struct Transfer {
        const Curl& curl;
        CURL* easy;
        Sink& sink;
    } transfer{curl, easy.get(), sink};
    set(CURLOPT_WRITEDATA, &transfer);
    set(
        CURLOPT_WRITEFUNCTION, +[](char* data, size_t one, size_t count, void* to) -> size_t {
            auto& t = *static_cast<Transfer*>(to);
            curl_off_t total = -1;
            t.curl.getinfo(t.easy, CURLINFO_CONTENT_LENGTH_DOWNLOAD_T, &total);
            t.sink.total = total > 0 ? u64(total) : 0;
            return t.sink.write(data, one * count) ? one * count : 0;
        });
    const CURLcode result = curl.perform(easy.get());
    long code = 0;
    curl.getinfo(easy.get(), CURLINFO_RESPONSE_CODE, &code);
    out.status = int(code);
    out.ok = result == CURLE_OK;
    return out;
}
#else
namespace {
std::wstring widen(const std::string& s) {
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), nullptr, 0);
    std::wstring w(size_t(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), w.data(), n);
    return w;
}
}  // namespace

Response fetch(const Request& r) {
    Response out;

    // Handles close in reverse acquisition order on every return path.
    WinHttpHandle session(WinHttpOpen(widen(r.userAgent).c_str(), WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
                                      WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0));
    if (!session) return out;

    const std::wstring wurl = widen(r.url);
    URL_COMPONENTS uc{};
    uc.dwStructSize = sizeof uc;
    uc.dwSchemeLength = uc.dwHostNameLength = uc.dwUrlPathLength = uc.dwExtraInfoLength = DWORD(-1);
    if (!WinHttpCrackUrl(wurl.c_str(), 0, 0, &uc)) return out;

    const std::wstring host(uc.lpszHostName, uc.dwHostNameLength);
    std::wstring path(uc.lpszUrlPath, uc.dwUrlPathLength);
    path.append(uc.lpszExtraInfo, uc.dwExtraInfoLength);

    WinHttpHandle connection(WinHttpConnect(session.get(), host.c_str(), uc.nPort, 0));
    if (!connection) return out;

    WinHttpHandle request(WinHttpOpenRequest(connection.get(), r.post.empty() ? L"GET" : L"POST", path.c_str(), nullptr,
                                             WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
                                             uc.nScheme == INTERNET_SCHEME_HTTPS ? WINHTTP_FLAG_SECURE : 0));
    if (!request) return out;

    // Each read may wait this long; redirects (GitHub downloads) are followed.
    WinHttpSetTimeouts(request.get(), 10000, 10000, 20000, 30000);
    std::wstring headers;
    if (!r.post.empty())
        headers = L"Content-Type: " +
                  widen(r.contentType.empty() ? "application/x-www-form-urlencoded" : r.contentType) + L"\r\n";
    for (const std::string& header : r.headers) headers += widen(header) + L"\r\n";

    const u64 start = GetTickCount64();
    if (!WinHttpSendRequest(request.get(), headers.empty() ? WINHTTP_NO_ADDITIONAL_HEADERS : headers.c_str(), DWORD(-1),
                            r.post.empty() ? WINHTTP_NO_REQUEST_DATA : LPVOID(r.post.data()), DWORD(r.post.size()),
                            DWORD(r.post.size()), 0) ||
        !WinHttpReceiveResponse(request.get(), nullptr))
        return out;

    DWORD code = 0, size = sizeof code;
    WinHttpQueryHeaders(request.get(), WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                        WINHTTP_HEADER_NAME_BY_INDEX, &code, &size, WINHTTP_NO_HEADER_INDEX);
    out.status = int(code);

    Sink sink{r, out};
    wchar_t contentLength[32] = {};
    DWORD lengthSize = sizeof contentLength;
    if (WinHttpQueryHeaders(request.get(), WINHTTP_QUERY_CONTENT_LENGTH, WINHTTP_HEADER_NAME_BY_INDEX, contentLength,
                            &lengthSize, WINHTTP_NO_HEADER_INDEX))
        sink.total = _wcstoui64(contentLength, nullptr, 10);

    std::vector<char> buffer(256 * 1024);
    bool complete = true;
    for (;;) {
        DWORD available = 0;
        if (!WinHttpQueryDataAvailable(request.get(), &available)) {
            complete = false;
            break;
        }
        if (!available) break;

        DWORD received = 0;
        if (!WinHttpReadData(request.get(), buffer.data(), std::min<DWORD>(available, DWORD(buffer.size())),
                             &received)) {
            complete = false;
            break;
        }
        if (!received) break;

        if (!sink.write(buffer.data(), received)) {
            complete = false;
            break;
        }
        if (r.timeoutSeconds > 0 && GetTickCount64() - start > u64(r.timeoutSeconds) * 1000) {
            complete = false;
            break;
        }
    }

    out.ok = complete;
    return out;
}
#endif

}  // namespace rt::http
