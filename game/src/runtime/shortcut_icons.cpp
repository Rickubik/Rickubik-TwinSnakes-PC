// The program icon chosen in the menu (DISPLAY > Program icon) on the
// shortcuts too: every .lnk on the Desktop and in the Start menu whose target is in this program's
// folder (the package: the folder above bin\ when the program is in one) gets icons\<n>-<name>.ico.
// The exes' own icons are built in and stay; the window's is set by the menu (SDL_SetWindowIcon).
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <objbase.h>
#include <shlobj.h>
#include <shobjidl.h>

#include <filesystem>
#include <string>

namespace rt::gfx {

void shortcutIcons(const std::wstring& ico) {
    namespace fs = std::filesystem;
    wchar_t self[MAX_PATH];
    if (!GetModuleFileNameW(nullptr, self, MAX_PATH)) return;
    fs::path root = fs::path(self).parent_path();
    if (_wcsicmp(root.filename().c_str(), L"bin") == 0) root = root.parent_path();
    std::wstring prefix = root.wstring();
    if (!prefix.empty() && prefix.back() != L'\\') prefix += L'\\';
    const HRESULT init = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    int changed = 0;
    for (const KNOWNFOLDERID& id :
         {FOLDERID_Desktop, FOLDERID_PublicDesktop, FOLDERID_Programs, FOLDERID_CommonPrograms}) {
        PWSTR dir = nullptr;
        if (FAILED(SHGetKnownFolderPath(id, 0, nullptr, &dir))) continue;
        const fs::path folder(dir);
        CoTaskMemFree(dir);
        std::error_code ec;
        fs::recursive_directory_iterator it(folder, fs::directory_options::skip_permission_denied, ec), end;
        for (; !ec && it != end; it.increment(ec)) {
            if (it.depth() > 2) {
                it.disable_recursion_pending();
                continue;
            }
            const fs::path lnk = it->path();
            if (_wcsicmp(lnk.extension().c_str(), L".lnk") != 0) continue;
            IShellLinkW* sl = nullptr;
            if (FAILED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_IShellLinkW,
                                        reinterpret_cast<void**>(&sl))))
                continue;
            IPersistFile* pf = nullptr;
            if (SUCCEEDED(sl->QueryInterface(IID_IPersistFile, reinterpret_cast<void**>(&pf)))) {
                wchar_t target[MAX_PATH] = {};
                if (SUCCEEDED(pf->Load(lnk.c_str(), STGM_READWRITE)) &&
                    SUCCEEDED(sl->GetPath(target, MAX_PATH, nullptr, SLGP_RAWPATH)) &&
                    _wcsnicmp(target, prefix.c_str(), prefix.size()) == 0) {
                    wchar_t cur[MAX_PATH] = {};
                    int curIdx = 0;
                    sl->GetIconLocation(cur, MAX_PATH, &curIdx);
                    if (_wcsicmp(cur, ico.c_str()) != 0 && SUCCEEDED(sl->SetIconLocation(ico.c_str(), 0)) &&
                        SUCCEEDED(pf->Save(nullptr, TRUE)))
                        changed++;
                }
                pf->Release();
            }
            sl->Release();
        }
    }
    if (changed) SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, nullptr, nullptr);
    if (SUCCEEDED(init)) CoUninitialize();
}

}  // namespace rt::gfx
