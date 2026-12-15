// The exit dialog's art (ui-reference/exit): white letters with their alpha in the HD main-menu face, and
// quarter-size glows. Included by menu.cpp's drawExit.
struct MgsExitArt { const char* text; int w, h, cap_top; const char* glow; int gw, gh; };
/* [language 0=EN 1=PT-BR][title, body1, body2, ok, cancel] */
static const MgsExitArt exit_art[2][5] = {
 {
  {"exit/en-title.png", 532, 66, 12, "exit/en-title-glow.png", 133, 17},
  {"exit/en-body1.png", 2001, 66, 12, "exit/en-body1-glow.png", 501, 17},
  {"exit/en-body2.png", 796, 66, 12, "exit/en-body2-glow.png", 199, 17},
  {"exit/en-ok.png", 154, 66, 12, "exit/en-ok-glow.png", 39, 17},
  {"exit/en-cancel.png", 424, 66, 12, "exit/en-cancel-glow.png", 106, 17},
 },
 {
  {"exit/pt-br-title.png", 686, 66, 12, "exit/pt-br-title-glow.png", 172, 17},
  {"exit/pt-br-body1.png", 2361, 82, 28, "exit/pt-br-body1-glow.png", 591, 21},
  {"exit/pt-br-body2.png", 778, 66, 12, "exit/pt-br-body2-glow.png", 195, 17},
  {"exit/pt-br-ok.png", 154, 66, 12, "exit/pt-br-ok-glow.png", 39, 17},
  {"exit/pt-br-cancel.png", 562, 66, 12, "exit/pt-br-cancel-glow.png", 141, 17},
 },
};
