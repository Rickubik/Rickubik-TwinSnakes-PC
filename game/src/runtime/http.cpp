// HTTP(S) for RetroAchievements and the updater: see http.h.
#include "http.h"

#include <algorithm>
#include <cstring>
#include <memory>
#include <vector>

#include <windows.h>
#include <winhttp.h>

namespace rt::http {
namespace {

// Owns a WinHTTP handle and closes it when its request scope ends.
struct WinHttpCloser {
    void operator()(HINTERNET handle) const noexcept {
        if (handle) WinHttpCloseHandle(handle);
    }
};
using WinHttpHandle = std::unique_ptr<void, WinHttpCloser>;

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


}  // namespace rt::http
