// The environment's gate (game/src/common/environment.h, game/src/runtime/env.cpp): environment_test <0|1> <key...>, with
// MGSTT_DEV set to that before it starts. Every key the program's source names is put there: without MGSTT_DEV only a
// player's is seen, with it all are.
#include "../../game/src/common/environment.h"

#include <algorithm>
#include <cstdio>
#include <iterator>
#include <string>

#include "runtime.h"

static int checks = 0, failures = 0;
static void check(bool ok, const std::string& what) {
    checks++;
    if (ok) return;
    failures++;
    printf("FAIL %s\n", what.c_str());
}
static void put(const char* name, const char* value) {
#if defined(_WIN32)
    _putenv_s(name, value);
#else
    setenv(name, value, 1);
#endif
}

int main(int argc, char** argv) {
    const bool dev = argc > 1 && !strcmp(argv[1], "1");
    int players = 0;
    put("ANOTHER_PROGRAMS_KEY", "yes");
    for (int i = 2; i < argc; i++) put(argv[i], "2");
    check(rt::envGet("MGSTT_ENV_CACHE") == nullptr || dev, "the first key asked for is held back too");
    for (int i = 2; i < argc; i++) {
        const std::string name = argv[i];
        const bool player = std::any_of(std::begin(environment::kPlayerKeys), std::end(environment::kPlayerKeys),
                                        [&](const char* k) { return name == k; });
        players += player;
        const char* seen = rt::envGet(argv[i]);
        check((seen != nullptr) == (dev || player || name == "MGSTT_DEV"), name + (seen ? " is seen" : " is not seen"));
        check(rt::envFlag(argv[i]) == (seen != nullptr) && environment::on(argv[i]) == (seen != nullptr),
              name + ", as a switch");
        put(argv[i], "0");
        check(!environment::on(argv[i]), name + ", switched off with 0");
        put(argv[i], "2");
    }
    check(players == int(std::size(environment::kPlayerKeys)), "every player's key is one the source reads");
    check(rt::envGet("ANOTHER_PROGRAMS_KEY") != nullptr && rt::envGet("MGSTT_NOT_THERE") == nullptr,
          "another program's key, and one that is not there");
    printf("%d checks, %d fail\n", checks, failures);
    return failures ? 1 : 0;
}
