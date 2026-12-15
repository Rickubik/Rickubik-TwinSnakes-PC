// The project's own sound files for the menus, decoded by Windows itself (Media Foundation:
// MP3, AAC, WAV... on every Windows 10/11, nothing shipped): the secret menu's music and the TV switching off as it
// closes (bin\sons\menu_secreto.mp3, tv_desligando.mp3). Its own file, like case_web.cpp, so windows.h stays out of
// the rest of the menu (widen is case_web.cpp's).
#include "menu_internal.h"

#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#pragma comment(lib, "mfplat.lib")
#pragma comment(lib, "mfreadwrite.lib")
#pragma comment(lib, "mfuuid.lib")
#pragma comment(lib, "ole32.lib")

namespace rt::gfx {
namespace menu_impl {

// the whole file as 16-bit PCM, interleaved; false: not there or not decodable
bool mp3Decode(const std::string& path, std::vector<int16_t>& pcm, int& rate, int& channels) {
    pcm.clear();
    rate = channels = 0;
    const HRESULT co = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    if (FAILED(MFStartup(MF_VERSION, MFSTARTUP_LITE))) {
        if (SUCCEEDED(co)) CoUninitialize();
        return false;
    }
    IMFSourceReader* reader = nullptr;
    const std::wstring w = widen(path);
    if (SUCCEEDED(MFCreateSourceReaderFromURL(w.c_str(), nullptr, &reader))) {
        reader->SetStreamSelection(DWORD(MF_SOURCE_READER_ALL_STREAMS), FALSE);
        reader->SetStreamSelection(DWORD(MF_SOURCE_READER_FIRST_AUDIO_STREAM), TRUE);
        IMFMediaType* want = nullptr;
        if (SUCCEEDED(MFCreateMediaType(&want))) {
            want->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio);
            want->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_PCM);
            want->SetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, 16);
            reader->SetCurrentMediaType(DWORD(MF_SOURCE_READER_FIRST_AUDIO_STREAM), nullptr, want);
            want->Release();
        }
        IMFMediaType* got = nullptr;
        if (SUCCEEDED(reader->GetCurrentMediaType(DWORD(MF_SOURCE_READER_FIRST_AUDIO_STREAM), &got))) {
            rate = int(MFGetAttributeUINT32(got, MF_MT_AUDIO_SAMPLES_PER_SECOND, 0));
            channels = int(MFGetAttributeUINT32(got, MF_MT_AUDIO_NUM_CHANNELS, 0));
            const UINT32 bits = MFGetAttributeUINT32(got, MF_MT_AUDIO_BITS_PER_SAMPLE, 0);
            got->Release();
            if (bits != 16) rate = 0;
        }
        while (rate > 0 && channels > 0) {
            DWORD flags = 0;
            IMFSample* sample = nullptr;
            if (FAILED(reader->ReadSample(DWORD(MF_SOURCE_READER_FIRST_AUDIO_STREAM), 0, nullptr, &flags, nullptr,
                                          &sample)))
                break;
            if (sample) {
                IMFMediaBuffer* buf = nullptr;
                if (SUCCEEDED(sample->ConvertToContiguousBuffer(&buf))) {
                    BYTE* p = nullptr;
                    DWORD len = 0;
                    if (SUCCEEDED(buf->Lock(&p, nullptr, &len))) {
                        const size_t n = len / 2, at = pcm.size();
                        pcm.resize(at + n);
                        memcpy(pcm.data() + at, p, n * 2);
                        buf->Unlock();
                    }
                    buf->Release();
                }
                sample->Release();
            }
            if (flags & MF_SOURCE_READERF_ENDOFSTREAM) break;
        }
        reader->Release();
    }
    MFShutdown();
    if (SUCCEEDED(co)) CoUninitialize();
    return rate > 0 && channels > 0 && !pcm.empty();
}

}  // namespace menu_impl
}  // namespace rt::gfx
