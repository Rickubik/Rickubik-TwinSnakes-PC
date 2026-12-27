// RetroAchievements sign-in in the player's browser (the menu's ACHIEVEMENTS > "Log in in your
// browser"). RetroAchievements has no web sign-in for programs (no OAuth or device codes: a
// program logs in with the user name and password and keeps the token the server answers with),
// so this page comes from MGSTT itself: a
// small HTTP server on 127.0.0.1, under a random path, serving one form. The browser posts the name
// and password to it; the game's thread (ra::frame / ra::idle -> webLoginPoll) logs in with them exactly as the menu's own Log in
// row does, and only the token is kept. The page asks for the result and shows it.
//
// Its port is a fixed one (kPreferredPort) when free, else any: a password manager or the browser's
// own saves a login for the page's origin (http://127.0.0.1:<port>), so with the same port every
// time it offers the saved login again (so a password manager can fill it in).
// Only this computer can reach it (loopback), and only through the address the program opened: the
// path carries 128 random bits, the Host header must be 127.0.0.1 / localhost at this port (no DNS
// rebinding) and a POST's Origin, when the browser sends one, must be the page's own. It stops 10
// minutes after it started, or a few seconds after a successful login (the page has had time to
// read it). The password is never logged or stored, and is overwritten once handed to rcheevos.
#include "achievements.h"

#if defined(_WIN32)
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

#include <algorithm>
#include <atomic>
#include <cctype>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <random>
#include <string>
#include <thread>

#include "runtime.h"
#include "settings.h"

namespace rt::ra {
namespace {

#if defined(_WIN32)
using Sock = SOCKET;
const Sock kNoSock = INVALID_SOCKET;
void closeSock(Sock s) { closesocket(s); }
#else
using Sock = int;
const Sock kNoSock = -1;
void closeSock(Sock s) { close(s); }
#endif

using Clock = std::chrono::steady_clock;
constexpr auto kLifetime = std::chrono::minutes(10);
constexpr auto kAfterOk = std::chrono::seconds(8);

enum class WebState { Waiting, Busy, Ok, Failed };

std::mutex s_mu;
std::thread s_thread;
std::atomic<bool> s_stop{false}, s_running{false};
std::string s_secret;  // the page's path
int s_port = 0;
constexpr unsigned short kPreferredPort = 47863;  // the page's usual port (an unassigned one)
// a login the page sent, for the game's thread
bool s_pending = false;
std::string s_user, s_pass;
// what the page shows
WebState s_state = WebState::Waiting;
std::string s_text;
Clock::time_point s_okAt{};

void wipe(std::string& s) {
    std::fill(s.begin(), s.end(), '\0');
    s.clear();
}

std::string lower(std::string s) {
    for (char& c : s) c = char(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

std::string jsonEscape(const std::string& s) {
    std::string o;
    for (const char c : s) {
        if (c == '"' || c == '\\') o += '\\', o += c;
        else if (static_cast<unsigned char>(c) < 0x20) {
            char b[8];
            snprintf(b, sizeof b, "\\u%04x", unsigned(static_cast<unsigned char>(c)));
            o += b;
        } else o += c;
    }
    return o;
}

// application/x-www-form-urlencoded: one field's value ("" when absent)
std::string formValue(const std::string& body, const std::string& key) {
    size_t pos = 0;
    while (pos <= body.size()) {
        size_t amp = body.find('&', pos);
        if (amp == std::string::npos) amp = body.size();
        const std::string pair = body.substr(pos, amp - pos);
        pos = amp + 1;
        const size_t eq = pair.find('=');
        if (eq == std::string::npos || pair.compare(0, eq, key) != 0 || eq != key.size()) continue;
        std::string v;
        for (size_t i = eq + 1; i < pair.size(); i++) {
            const char c = pair[i];
            if (c == '+') v += ' ';
            else if (c == '%' && i + 2 < pair.size() && std::isxdigit(static_cast<unsigned char>(pair[i + 1])) &&
                     std::isxdigit(static_cast<unsigned char>(pair[i + 2]))) {
                v += char(std::stoi(pair.substr(i + 1, 2), nullptr, 16));
                i += 2;
            } else v += c;
        }
        return v;
    }
    return {};
}

const char* const kPage = R"html(<!doctype html>
<html lang="%%LANG%%"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>METAL GEAR SOLID: THE TWIN SNAKES - RetroAchievements</title>
<style>
/* the game's own look: dark glass, the red edge of its menus, the Codec's green, scan lines, a radar sweep */
:root{color-scheme:dark;--red:#c3141f;--red2:#ff2a36;--g:#7dffae;--g2:#2dff7a;--cy:#6edcd2;--ink:#e6ece8;--dim:#8fa39a}
*{box-sizing:border-box}
html,body{height:100%}
body{margin:0;min-height:100vh;display:flex;align-items:center;justify-content:center;overflow:hidden;color:var(--ink);
 font-family:Bahnschrift,"DIN Alternate","Segoe UI",system-ui,sans-serif;
 background:radial-gradient(ellipse at 50% 42%,#0d1a14 0%,#05090a 58%,#010203 100%)}
/* the grid and the radar's sweep behind */
.bg{position:fixed;inset:0;pointer-events:none}
.grid{background-image:linear-gradient(#2dff7a0d 1px,transparent 1px),linear-gradient(90deg,#2dff7a0d 1px,transparent 1px);
 background-size:42px 42px;mask-image:radial-gradient(ellipse at center,#000 30%,transparent 75%);animation:drift 22s linear infinite}
@keyframes drift{to{background-position:42px 42px,42px 42px}}
.radar{left:50%;top:50%;width:150vmax;height:150vmax;margin:-75vmax 0 0 -75vmax;border-radius:50%;
 background:conic-gradient(from 0deg,#2dff7a00 0deg,#2dff7a00 300deg,#2dff7a14 350deg,#2dff7a33 359deg,#2dff7a00 360deg);
 animation:sweep 6s linear infinite;opacity:.55}
@keyframes sweep{to{transform:rotate(360deg)}}
.rings{background:repeating-radial-gradient(circle at 50% 50%,transparent 0 119px,#2dff7a12 120px 121px);
 mask-image:radial-gradient(circle at center,#000 20%,transparent 70%)}
.scan{background:repeating-linear-gradient(#0000 0 2px,#00000038 3px 3px);mix-blend-mode:multiply}
.scan::after{content:"";position:absolute;left:0;right:0;height:18vh;top:-20vh;
 background:linear-gradient(#7dffae00,#7dffae0d,#7dffae00);animation:roll 7s linear infinite}
@keyframes roll{to{top:110vh}}
.vig{box-shadow:inset 0 0 22vmin #000}
/* the panel: dark glass, chamfered, the red edge */
.panel{position:relative;width:min(470px,calc(100% - 32px));padding:30px 32px 24px;
 background:linear-gradient(180deg,#121a17e8,#080c0bf2);backdrop-filter:blur(8px);
 border:1px solid #ffffff14;border-left:3px solid var(--red);box-shadow:0 18px 60px #000c,0 0 0 1px #00000080,inset 0 1px 0 #ffffff0d;
 clip-path:polygon(22px 0,100% 0,100% calc(100% - 22px),calc(100% - 22px) 100%,0 100%,0 22px);
 animation:open .9s cubic-bezier(.2,.8,.2,1) both}
@keyframes open{0%{clip-path:polygon(0 50%,100% 50%,100% 50%,0 50%);opacity:.2}
 55%{clip-path:polygon(0 48%,100% 48%,100% 52%,0 52%);opacity:1}
 100%{clip-path:polygon(22px 0,100% 0,100% calc(100% - 22px),calc(100% - 22px) 100%,0 100%,0 22px)}}
.panel::before{content:"";position:absolute;inset:0;pointer-events:none;
 background:linear-gradient(90deg,#c3141f22,transparent 28%),repeating-linear-gradient(#0000 0 3px,#ffffff05 4px)}
.corner{position:absolute;width:16px;height:16px;border:2px solid var(--g);opacity:.8}
.c1{right:8px;top:8px;border-left:0;border-bottom:0}.c2{left:8px;bottom:8px;border-right:0;border-top:0}
.top{display:flex;justify-content:space-between;align-items:center;font-size:11px;letter-spacing:.32em;color:var(--dim)}
.freq{color:var(--g);text-shadow:0 0 8px var(--g2);font-variant-numeric:tabular-nums}
.freq i{display:inline-block;width:7px;height:7px;border-radius:50%;background:var(--red2);margin-right:8px;box-shadow:0 0 8px var(--red2);animation:blink 1.1s steps(2) infinite}
@keyframes blink{50%{opacity:.15}}
.kicker{margin:4px 0 0;font-size:13px;letter-spacing:.55em;color:#b9c2be}
h1{margin:2px 0 0;font-size:34px;line-height:1.05;letter-spacing:.16em;font-weight:700;color:#f2f5f3;
 text-shadow:0 0 14px #ff203048,2px 3px 0 #000;white-space:nowrap;overflow:hidden;border-right:2px solid transparent;
 animation:type 1.1s steps(15) .5s both}
@keyframes type{from{width:0}to{width:100%}}
.sub{display:flex;align-items:center;gap:10px;margin:8px 0 22px;color:var(--g);font-size:12px;letter-spacing:.26em}
.sub::after{content:"";flex:1;height:1px;background:linear-gradient(90deg,#7dffae66,transparent)}
label{display:block;font-size:12px;letter-spacing:.3em;color:#d64a52;margin:16px 0 7px}
.field{position:relative}
input{width:100%;padding:11px 12px 11px 14px;font:inherit;font-size:17px;letter-spacing:.06em;color:#fff;
 background:#0a120fcc;border:1px solid #ffffff1c;border-left:3px solid #ffffff22;border-radius:0;outline:none;
 transition:border-color .2s,box-shadow .2s,background .2s}
input:focus{border-color:#7dffae99;border-left-color:var(--g);background:#0d1914;box-shadow:0 0 0 1px #7dffae33,0 0 18px #2dff7a26}
.field::after{content:"";position:absolute;left:0;bottom:0;height:2px;width:0;background:var(--g);box-shadow:0 0 10px var(--g2);transition:width .35s}
.field:focus-within::after{width:100%}
button{position:relative;overflow:hidden;margin-top:24px;width:100%;padding:13px;font:inherit;font-size:16px;font-weight:700;letter-spacing:.42em;
 color:#fff;background:linear-gradient(180deg,#2a1215,#190a0c);border:1px solid var(--red);cursor:pointer;
 clip-path:polygon(12px 0,100% 0,100% calc(100% - 12px),calc(100% - 12px) 100%,0 100%,0 12px);transition:background .2s,box-shadow .2s}
button::after{content:"";position:absolute;top:0;bottom:0;width:40%;left:-60%;
 background:linear-gradient(90deg,transparent,#ff2a3640,transparent);animation:shine 2.6s ease-in-out infinite}
@keyframes shine{60%,100%{left:120%}}
button:hover,button:focus-visible{background:linear-gradient(180deg,#3a141a,#220b0f);box-shadow:0 0 22px #c3141f66;outline:none}
button:disabled{cursor:default;color:#ffb7bc;animation:pulse 1s ease-in-out infinite}
@keyframes pulse{50%{box-shadow:0 0 26px #c3141faa}}
.msg{display:flex;align-items:center;gap:12px;min-height:1.6em;margin-top:16px;font-size:15px;letter-spacing:.04em}
.msg .alert{flex:none;display:none;width:30px;height:30px;line-height:30px;text-align:center;font-size:26px;font-weight:900;
 color:#ff2a36;text-shadow:0 0 12px #ff2a36,2px 2px 0 #000}
.err{color:#ff8a91}.err .alert{display:block;animation:bang .5s cubic-bezier(.2,1.6,.4,1) both}
@keyframes bang{0%{transform:scale(0) translateY(10px)}100%{transform:none}}
.shake{animation:shake .38s}
@keyframes shake{20%,60%{transform:translateX(-6px)}40%,80%{transform:translateX(6px)}}
.ok{color:var(--g);text-shadow:0 0 10px #2dff7a66}
.done{margin-top:6px;padding:16px 14px;border:1px solid #7dffae55;background:#0b1a12aa;text-align:center;
 font-size:18px;letter-spacing:.3em;color:var(--g);text-shadow:0 0 12px var(--g2);animation:open .7s both}
.note{margin-top:20px;padding-top:14px;border-top:1px solid #ffffff12;font-size:12px;color:var(--dim);line-height:1.6}
.foot{display:flex;justify-content:space-between;margin-top:14px;font-size:10px;letter-spacing:.3em;color:#5d6e66}
@media (prefers-reduced-motion:reduce){*,*::before,*::after{animation:none!important;transition:none!important}}
</style></head><body>
<div class="bg grid"></div><div class="bg radar"></div><div class="bg rings"></div><div class="bg scan"></div><div class="bg vig"></div>
<div class="panel" id="panel"><span class="corner c1"></span><span class="corner c2"></span>
<div class="kicker">METAL GEAR SOLID</div>
<h1>THE TWIN SNAKES</h1>
<div class="sub" data-t="sub"></div>
<form id="f">
<label for="u" data-t="user"></label><div class="field"><input id="u" name="username" autocomplete="username" required autofocus spellcheck="false"></div>
<label for="p" data-t="pass"></label><div class="field"><input id="p" name="password" type="password" autocomplete="current-password" required></div>
<button id="b" type="submit" data-t="go"></button></form>
<div id="m" class="msg"><span class="alert">!</span><span id="mt"></span></div>
<div class="note"><span data-t="n1"></span><br><br><span data-t="n2"></span></div>
<div class="foot"><span>RETROACHIEVEMENTS.ORG</span><span>FOXHOUND</span></div>
</div><script>
const T={
en:{link:"CODEC LINK",sub:"RETROACHIEVEMENTS SIGN-IN",user:"USER NAME",pass:"PASSWORD",go:"LOG IN",busy:"TRANSMITTING...",done:"SIGNED IN",
 gone:"The game is not answering. Is it still running? Open this page again from its menu.",
 n1:"Your password manager or browser can fill this in, and can save it for next time: the page is always at this address on your computer.",
 n2:"The game sends your user name and password to retroachievements.org once and keeps only the login token it gets back. This page comes from the game on your own computer and closes down after you sign in."},
"pt-br":{link:"LINK DO CODEC",sub:"ENTRAR NO RETROACHIEVEMENTS",user:"USUÁRIO",pass:"SENHA",go:"ENTRAR",busy:"TRANSMITINDO...",done:"CONECTADO",
 gone:"O jogo não está respondendo. Ele ainda está aberto? Abra esta página de novo pelo menu do jogo.",
 n1:"Seu gerenciador de senhas ou o navegador pode preencher e guardar estes dados: a página fica sempre neste endereço do seu computador.",
 n2:"O jogo envia o usuário e a senha ao retroachievements.org uma única vez e guarda só o token de acesso que recebe. Esta página vem do jogo, no seu próprio computador, e se fecha depois que você entra."},
fr:{link:"LIAISON CODEC",sub:"CONNEXION RETROACHIEVEMENTS",user:"NOM D'UTILISATEUR",pass:"MOT DE PASSE",go:"CONNEXION",busy:"TRANSMISSION...",done:"CONNECTÉ",
 gone:"Le jeu ne répond pas. Est-il toujours ouvert ? Rouvrez cette page depuis son menu.",
 n1:"Votre gestionnaire de mots de passe ou votre navigateur peut remplir et enregistrer ces champs : la page est toujours à cette adresse sur votre ordinateur.",
 n2:"Le jeu envoie votre nom et votre mot de passe à retroachievements.org une seule fois et ne garde que le jeton de connexion reçu. Cette page vient du jeu, sur votre ordinateur, et se ferme après la connexion."},
de:{link:"CODEC-VERBINDUNG",sub:"RETROACHIEVEMENTS-ANMELDUNG",user:"BENUTZERNAME",pass:"PASSWORT",go:"ANMELDEN",busy:"ÜBERTRAGE...",done:"ANGEMELDET",
 gone:"Das Spiel antwortet nicht. Läuft es noch? Öffne diese Seite erneut über sein Menü.",
 n1:"Dein Passwortmanager oder Browser kann die Felder ausfüllen und speichern: Die Seite liegt immer unter dieser Adresse auf deinem Computer.",
 n2:"Das Spiel sendet Name und Passwort einmal an retroachievements.org und behält nur das erhaltene Anmelde-Token. Diese Seite kommt vom Spiel auf deinem eigenen Computer und schließt sich nach der Anmeldung."},
it:{link:"COLLEGAMENTO CODEC",sub:"ACCESSO RETROACHIEVEMENTS",user:"NOME UTENTE",pass:"PASSWORD",go:"ACCEDI",busy:"TRASMISSIONE...",done:"CONNESSO",
 gone:"Il gioco non risponde. È ancora aperto? Riapri questa pagina dal suo menu.",
 n1:"Il gestore di password o il browser può compilare e salvare questi campi: la pagina è sempre a questo indirizzo sul tuo computer.",
 n2:"Il gioco invia nome utente e password a retroachievements.org una sola volta e conserva solo il token di accesso ricevuto. Questa pagina viene dal gioco sul tuo computer e si chiude dopo l'accesso."},
es:{link:"ENLACE CODEC",sub:"INICIO DE SESIÓN DE RETROACHIEVEMENTS",user:"USUARIO",pass:"CONTRASEÑA",go:"ENTRAR",busy:"TRANSMITIENDO...",done:"CONECTADO",
 gone:"El juego no responde. ¿Sigue abierto? Abre esta página otra vez desde su menú.",
 n1:"Tu gestor de contraseñas o el navegador puede rellenar y guardar estos datos: la página está siempre en esta dirección de tu ordenador.",
 n2:"El juego envía tu usuario y contraseña a retroachievements.org una sola vez y solo guarda el token de acceso que recibe. Esta página viene del juego, en tu propio ordenador, y se cierra al entrar."},
ja:{link:"無線リンク",sub:"RETROACHIEVEMENTS ログイン",user:"ユーザー名",pass:"パスワード",go:"ログイン",busy:"送信中...",done:"ログイン完了",
 gone:"ゲームが応答しません。起動中か確認し、ゲームのメニューからこのページを開き直してください。",
 n1:"パスワードマネージャーやブラウザで入力・保存できます。このページは常にこのパソコン上の同じアドレスです。",
 n2:"ゲームはユーザー名とパスワードを retroachievements.org に一度だけ送り、受け取ったログイントークンだけを保存します。このページはお使いのパソコン上のゲームが表示しており、ログイン後に閉じます。"},
ko:{link:"무전 링크",sub:"RETROACHIEVEMENTS 로그인",user:"사용자 이름",pass:"비밀번호",go:"로그인",busy:"전송 중...",done:"로그인 완료",
 gone:"게임이 응답하지 않습니다. 아직 실행 중인가요? 게임 메뉴에서 이 페이지를 다시 여세요.",
 n1:"비밀번호 관리자나 브라우저가 입력하고 저장할 수 있습니다. 이 페이지는 항상 이 컴퓨터의 같은 주소에 있습니다.",
 n2:"게임은 사용자 이름과 비밀번호를 retroachievements.org에 한 번만 보내고 받은 로그인 토큰만 저장합니다. 이 페이지는 이 컴퓨터의 게임이 띄운 것이며 로그인 후 닫힙니다."}};
const L=T[document.documentElement.lang]||T.en;
document.querySelectorAll('[data-t]').forEach(e=>{e.textContent=L[e.dataset.t]||'';});
const base=location.pathname.replace(/\/$/,'');
const f=document.getElementById('f'),m=document.getElementById('m'),mt=document.getElementById('mt'),b=document.getElementById('b'),panel=document.getElementById('panel');
function show(t,c){mt.textContent=t;m.className='msg '+(c||'');if(c==='err'){panel.classList.remove('shake');void panel.offsetWidth;panel.classList.add('shake');}}
function busy(on){b.disabled=on;b.textContent=on?L.busy:L.go;}
async function poll(){
 try{const r=await fetch(base+'/status',{cache:'no-store'});const s=await r.json();
  if(s.state==='busy'){busy(true);show('');setTimeout(poll,500);return;}
  if(s.state==='ok'){f.style.display='none';const d=document.createElement('div');d.className='done';d.textContent=L.done;f.after(d);show(s.message,'ok');return;}
  busy(false);if(s.state==='failed')show(s.message,'err');
 }catch(e){busy(false);show(L.gone,'err');}
}
f.addEventListener('submit',async e=>{
 e.preventDefault();busy(true);show('');
 try{const r=await fetch(base+'/login',{method:'POST',headers:{'Content-Type':'application/x-www-form-urlencoded'},
   body:new URLSearchParams(new FormData(f)).toString()});
  const s=await r.json();if(!r.ok){busy(false);show(s.message,'err');return;}poll();
 }catch(e){busy(false);show(L.gone,'err');}
});
busy(false);poll();
</script></body></html>
)html";

void sendAll(Sock c, const std::string& data) {
    size_t off = 0;
    while (off < data.size()) {
#ifdef MSG_NOSIGNAL
        const int flags = MSG_NOSIGNAL;  // (a tab closed mid-answer must not end the program)
#else
        const int flags = 0;
#endif
        const int n = int(send(c, data.data() + off, int(std::min<size_t>(data.size() - off, 1 << 20)), flags));
        if (n <= 0) return;
        off += size_t(n);
    }
}

void respond(Sock c, int code, const char* type, const std::string& body) {
    const char* reason = code == 200   ? "OK"
                         : code == 202 ? "Accepted"
                         : code == 400 ? "Bad Request"
                         : code == 403 ? "Forbidden"
                         : code == 409 ? "Conflict"
                         : code == 405 ? "Method Not Allowed"
                                       : "Not Found";
    char head[640];
    snprintf(head, sizeof head,
             "HTTP/1.1 %d %s\r\nContent-Type: %s\r\nContent-Length: %zu\r\nCache-Control: no-store\r\n"
             "X-Frame-Options: DENY\r\nReferrer-Policy: no-referrer\r\nX-Content-Type-Options: nosniff\r\n"
             "Content-Security-Policy: default-src 'none'; style-src 'unsafe-inline'; script-src 'unsafe-inline'; "
             "connect-src 'self'; form-action 'self'; frame-ancestors 'none'\r\nConnection: close\r\n\r\n",
             code, reason, type, body.size());
    sendAll(c, head + body);
}

void respondJson(Sock c, int code, const char* state, const std::string& message) {
    respond(c, code, "application/json; charset=utf-8",
            std::string("{\"state\":\"") + state + "\",\"message\":\"" + jsonEscape(message) + "\"}");
}

void handle(Sock c) {
#if defined(_WIN32)
    const DWORD tv = 5000;
#else
    const timeval tv{5, 0};
#endif
    setsockopt(c, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&tv), sizeof tv);
    std::string req;
    char buf[4096];
    size_t headEnd = std::string::npos;
    while (headEnd == std::string::npos && req.size() < 16384) {
        const int n = recv(c, buf, sizeof buf, 0);
        if (n <= 0) return;
        req.append(buf, size_t(n));
        headEnd = req.find("\r\n\r\n");
    }
    if (headEnd == std::string::npos) return;
    // request line and headers
    const size_t lineEnd = req.find("\r\n");
    const std::string line = req.substr(0, lineEnd);
    const size_t sp1 = line.find(' '), sp2 = line.find(' ', sp1 + 1);
    if (sp1 == std::string::npos || sp2 == std::string::npos) return;
    const std::string method = line.substr(0, sp1), path = line.substr(sp1 + 1, sp2 - sp1 - 1);
    std::string host, origin;
    size_t contentLength = 0;
    for (size_t pos = lineEnd + 2; pos < headEnd;) {
        const size_t nl = req.find("\r\n", pos);
        const std::string h = req.substr(pos, nl - pos);
        pos = nl + 2;
        const size_t colon = h.find(':');
        if (colon == std::string::npos) continue;
        const std::string name = lower(h.substr(0, colon));
        std::string value = h.substr(colon + 1);
        while (!value.empty() && value.front() == ' ') value.erase(value.begin());
        if (name == "host") host = lower(value);
        else if (name == "origin") origin = lower(value);
        else if (name == "content-length") contentLength = size_t(std::max(0L, std::atol(value.c_str())));
    }
    const std::string port = std::to_string(s_port);
    if (host != "127.0.0.1:" + port && host != "localhost:" + port) {
        respond(c, 403, "text/plain; charset=utf-8", "Forbidden");
        return;
    }
    const std::string root = "/" + s_secret;
    if (path == root || path == root + "/") {
        if (method != "GET") return respond(c, 405, "text/plain; charset=utf-8", "Method Not Allowed");
        {  // the page in the game's language (its strings for the 8 languages are in it)
            std::string html = kPage;
            const std::string lang = settings::languageNow();
            for (size_t at; (at = html.find("%%LANG%%")) != std::string::npos;)
                html.replace(at, 8, lang.empty() ? "en" : lang);
            return respond(c, 200, "text/html; charset=utf-8", html);
        }
    }
    if (path == root + "/status") {
        std::lock_guard lk(s_mu);
        const char* st = s_state == WebState::Busy     ? "busy"
                         : s_state == WebState::Ok     ? "ok"
                         : s_state == WebState::Failed ? "failed"
                                                       : "waiting";
        return respondJson(c, 200, st, s_text);
    }
    if (path == root + "/login") {
        if (method != "POST") return respond(c, 405, "text/plain; charset=utf-8", "Method Not Allowed");
        if (!origin.empty() && origin != "http://127.0.0.1:" + port && origin != "http://localhost:" + port)
            return respond(c, 403, "text/plain; charset=utf-8", "Forbidden");
        if (contentLength > 4096)
            return respondJson(c, 400, "failed", "That is too long for a user name and password.");
        std::string body = req.substr(headEnd + 4);
        while (body.size() < contentLength) {
            const int n = recv(c, buf, sizeof buf, 0);
            if (n <= 0) break;
            body.append(buf, size_t(n));
        }
        std::string user = formValue(body, "username"), pass = formValue(body, "password");
        wipe(body);
        wipe(req);
        if (user.empty() || pass.empty()) {
            wipe(pass);
            return respondJson(c, 400, "failed", "Type your user name and password.");
        }
        {
            std::lock_guard lk(s_mu);
            if (s_pending || s_state == WebState::Busy) {
                wipe(pass);
                return respondJson(c, 409, "busy", "Signing in already...");
            }
            s_user = std::move(user);
            s_pass = std::move(pass);
            s_pending = true;
            s_state = WebState::Busy;
            s_text = "Signing in...";
        }
        return respondJson(c, 202, "busy", "Signing in...");
    }
    respond(c, 404, "text/plain; charset=utf-8", "Not Found");
}

void serve(Sock ls) {
    const auto start = Clock::now();
    while (!s_stop.load()) {
        const auto now = Clock::now();
        if (now - start > kLifetime) break;
        {
            std::lock_guard lk(s_mu);
            if (s_state == WebState::Ok && now - s_okAt > kAfterOk) break;
        }
        fd_set rd;
        FD_ZERO(&rd);
        FD_SET(ls, &rd);
        timeval tv{0, 250000};
        if (select(int(ls) + 1, &rd, nullptr, nullptr, &tv) <= 0) continue;
        const Sock c = accept(ls, nullptr, nullptr);
        if (c == kNoSock) continue;
        handle(c);
        closeSock(c);
    }
    closeSock(ls);
    {
        std::lock_guard lk(s_mu);
        wipe(s_pass);
        s_pending = false;
    }
    logf("ra", "browser sign-in page closed");
    s_running = false;
}

}  // namespace

bool webLoginStart(std::string& url, std::string& error) {
    if (s_running.load()) {
        url = "http://127.0.0.1:" + std::to_string(s_port) + "/" + s_secret;
        return true;
    }
    if (s_thread.joinable()) s_thread.join();  // (the last one ended by itself)
#if defined(_WIN32)
    static bool wsa = [] {
        WSADATA d;
        return WSAStartup(MAKEWORD(2, 2), &d) == 0;
    }();
    if (!wsa) {
        error = "Could not open the sign-in page (no network support).";
        return false;
    }
#endif
    const Sock ls = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (ls == kNoSock) {
        error = "Could not open the sign-in page (no socket).";
        return false;
    }
    sockaddr_in a{};
    a.sin_family = AF_INET;
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);  // this computer only
    a.sin_port = htons(kPreferredPort);  // the same address every time (saved logins match)
#if defined(_WIN32)
    {  // (no other program may share it; elsewhere that is how a port already works)
        const BOOL on = TRUE;
        setsockopt(ls, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, reinterpret_cast<const char*>(&on), sizeof on);
    }
#endif
    if (bind(ls, reinterpret_cast<sockaddr*>(&a), sizeof a) != 0) {
        a.sin_port = 0;  // taken: any free port (a saved login is then not offered by itself)
        logf("ra", "port %d is taken: the sign-in page gets another one", int(kPreferredPort));
    }
    socklen_t len = sizeof a;
    if ((a.sin_port == 0 && bind(ls, reinterpret_cast<sockaddr*>(&a), sizeof a) != 0) || listen(ls, 8) != 0 ||
        getsockname(ls, reinterpret_cast<sockaddr*>(&a), &len) != 0) {
        closeSock(ls);
        error = "Could not open the sign-in page (no free port on this computer).";
        return false;
    }
    std::random_device rd;
    char secret[33];
    for (int i = 0; i < 4; i++) snprintf(secret + i * 8, 9, "%08x", unsigned(rd()));
    {
        std::lock_guard lk(s_mu);
        s_secret = secret;
        s_port = ntohs(a.sin_port);
        s_state = WebState::Waiting;
        s_text.clear();
        s_pending = false;
    }
    s_stop = false;
    s_running = true;
    s_thread = std::thread(serve, ls);
    url = "http://127.0.0.1:" + std::to_string(s_port) + "/" + s_secret;
    logf("ra", "browser sign-in page open on 127.0.0.1 port %d (for 10 minutes)", s_port);
    return true;
}

void webLoginStop() {
    s_stop = true;
    if (s_thread.joinable()) s_thread.join();
}

bool webLoginRunning() { return s_running.load(); }

// the game's thread (frame / idle): a login the page sent goes to rcheevos like the menu's own
void webLoginPoll() {
    // MGSTT_RA_WEB_TEST=1 (automated runs): the page opens at start and the log names its address
    static bool testChecked = false;
    if (!testChecked) {
        testChecked = true;
        if (envFlag("MGSTT_RA_WEB_TEST") && (envFlag("MGSTT_HEADLESS") || envFlag("MGSTT_BACKGROUND"))) {
            std::string url, err;
            if (webLoginStart(url, err)) logf("ra", "web login test: %s", url.c_str());
            else logf("ra", "web login test: %s", err.c_str());
        }
    }
    if (!s_running.load()) return;
    std::string user, pass;
    {
        std::lock_guard lk(s_mu);
        if (!s_pending) return;
        s_pending = false;
        user.swap(s_user);
        pass.swap(s_pass);
    }
    settings::Settings& s = settings::get();
    if (!s.achievements) {  // (logging in switches achievements on, as the menu's Log in row does)
        s.achievements = true;
        settings::save();
        setEnabled(true);
    }
    logf("ra", "browser sign-in: logging in");
    login(user, pass);
    wipe(pass);
}

// achievements.cpp onLogin: what the page says next
void webLoginResult(bool ok, const std::string& text) {
    std::lock_guard lk(s_mu);
    if (ok) {
        s_state = WebState::Ok;
        s_text = text;
        s_okAt = Clock::now();
    } else if (s_state == WebState::Busy) {
        s_state = WebState::Failed;
        s_text = text;
    }
}

}  // namespace rt::ra
