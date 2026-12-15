// The prompts' pictures in the other languages (ui-reference/prompts: grey letters with their alpha,
// 4x the game's texture): their size, the file, then the columns the MGS2 layout keeps and the keyboard's.

const PtArt kPtCodec = {888, 56, "prompts/pt-br-codec.png", {{0, 110}, {135, 222}}, 2, {{0, 67}, {kIcon, 0}, {136, 222}}, 3};
const PtArt kPtPause = {896, 48, "prompts/pt-br-pause.png", {{0, 126}, {151, 224}}, 2, {{0, 84}, {kIcon, 0}, {153, 224}}, 3};
const PtArt kPtCall = {1320, 56, "prompts/pt-br-call.png", {{0, 157}, {kIcon, 18}}, 2, {{0, 157}, {kIcon, 0}}, 2};
const PtArt kFrCodec = {888, 56, "prompts/fr-codec.png", {{0, 117}, {137, 222}}, 2, {{0, 80}, {kIcon, 0}, {137, 222}}, 3};
const PtArt kFrPause = {896, 48, "prompts/fr-pause.png", {{0, 119}, {139, 224}}, 2, {{0, 82}, {kIcon, 0}, {139, 224}}, 3};
const PtArt kFrCall = {1320, 56, "prompts/fr-call.png", {{0, 193}, {kIcon, 18}}, 2, {{0, 193}, {kIcon, 0}}, 2};
const PtArt kDeCodec = {888, 56, "prompts/de-codec.png", {{0, 102}, {125, 222}}, 2, {{0, 58}, {kIcon, 0}, {125, 222}}, 3};
const PtArt kDePause = {896, 48, "prompts/de-pause.png", {{0, 105}, {128, 224}}, 2, {{0, 61}, {kIcon, 0}, {128, 224}}, 3};
const PtArt kDeCall = {1320, 56, "prompts/de-call.png", {{0, 154}, {kIcon, 18}}, 2, {{0, 154}, {kIcon, 0}}, 2};
const PtArt kItCodec = {888, 56, "prompts/it-codec.png", {{0, 103}, {126, 222}}, 2, {{0, 59}, {kIcon, 0}, {126, 222}}, 3};
const PtArt kItPause = {896, 48, "prompts/it-pause.png", {{0, 120}, {142, 224}}, 2, {{0, 76}, {kIcon, 0}, {142, 224}}, 3};
const PtArt kItCall = {1320, 56, "prompts/it-call.png", {{0, 145}, {kIcon, 18}}, 2, {{0, 145}, {kIcon, 0}}, 2};
const PtArt kEsCodec = {888, 56, "prompts/es-codec.png", {{0, 105}, {128, 222}}, 2, {{0, 61}, {kIcon, 0}, {128, 222}}, 3};
const PtArt kEsPause = {896, 48, "prompts/es-pause.png", {{0, 122}, {145, 224}}, 2, {{0, 79}, {kIcon, 0}, {145, 224}}, 3};
const PtArt kEsCall = {1320, 56, "prompts/es-call.png", {{0, 145}, {kIcon, 18}}, 2, {{0, 145}, {kIcon, 0}}, 2};
const PtArt kJaCodec = {888, 56, "prompts/ja-codec.png", {{0, 81}, {104, 222}}, 2, {{kIcon, 0}, {145, 222}}, 2};
const PtArt kJaPause = {896, 48, "prompts/ja-pause.png", {{0, 119}, {142, 224}}, 2, {{kIcon, 0}, {183, 224}}, 2};
const PtArt kJaCall = {1320, 56, "prompts/ja-call.png", {{kIcon, 18}, {199, 330}}, 2, {{kIcon, 0}, {236, 330}}, 2};
const PtArt kKoCodec = {888, 56, "prompts/ko-codec.png", {{0, 79}, {102, 222}}, 2, {{kIcon, 0}, {156, 222}}, 2};
const PtArt kKoPause = {896, 48, "prompts/ko-pause.png", {{0, 116}, {139, 224}}, 2, {{kIcon, 0}, {193, 224}}, 2};
const PtArt kKoCall = {1320, 56, "prompts/ko-call.png", {{kIcon, 18}, {193, 330}}, 2, {{kIcon, 0}, {233, 330}}, 2};

const LangArts kLangArts[] = {
    {"pt-br", &kPtCodec, &kPtPause, &kPtCall},
    {"fr", &kFrCodec, &kFrPause, &kFrCall},
    {"de", &kDeCodec, &kDePause, &kDeCall},
    {"it", &kItCodec, &kItPause, &kItCall},
    {"es", &kEsCodec, &kEsPause, &kEsCall},
    {"ja", &kJaCodec, &kJaPause, &kJaCall},
    {"ko", &kKoCodec, &kKoPause, &kKoCall},
};
