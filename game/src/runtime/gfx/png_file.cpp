#include "../os.h"
#include "png_file.h"

#include <SDL3/SDL_filesystem.h>
#include <png.h>

#include <cstdio>

namespace rt::gfx {

bool readPng(const std::filesystem::path& file, std::vector<unsigned char>& rgba, int& w, int& h) {
    std::vector<unsigned char> bytes;
    if (FILE* fp = rt::os::openFile(file, "rb")) {
        fseek(fp, 0, SEEK_END);
        const long size = ftell(fp);
        fseek(fp, 0, SEEK_SET);
        if (size > 0) {
            bytes.resize(size_t(size));
            if (fread(bytes.data(), 1, bytes.size(), fp) != bytes.size()) bytes.clear();
        }
        fclose(fp);
    }
    png_image img{};
    img.version = PNG_IMAGE_VERSION;
    if (bytes.empty() || !png_image_begin_read_from_memory(&img, bytes.data(), bytes.size())) return false;
    img.format = PNG_FORMAT_RGBA;
    rgba.resize(PNG_IMAGE_SIZE(img));
    if (!png_image_finish_read(&img, nullptr, rgba.data(), 0, nullptr)) {
        png_image_free(&img);
        return false;
    }
    w = int(img.width);
    h = int(img.height);
    return true;
}

std::filesystem::path uiReferenceDir() {
    const char* base = SDL_GetBasePath();
    return std::filesystem::path(base ? std::u8string(reinterpret_cast<const char8_t*>(base)) : u8"") / "ui-reference";
}

}  // namespace rt::gfx
