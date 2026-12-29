// The recompiler without its disc reader, for the test: main.dol comes as a file, and nothing but the compiler is needed.
#include "../../game/src/common/disc_image.h"

namespace disc {
std::unique_ptr<Image> open(const std::string&, std::string& error) {
    return error = "built without the disc reader", nullptr;
}
bool readDol(Image&, std::string&, std::string&) { return false; }
bool readFile(Image&, const std::string&, std::string&, std::string&) { return false; }
}  // namespace disc
