// The D-pad's four directions, for whoever they are at the moment (CONTROLS > D-PAD). Decided here and nowhere else, once a
// retrace (input.cpp dpadDecide): the game, the shortcuts and the Codec read the answer, nobody the buttons.
//  - in play, with the shortcuts on, each direction does what the player put there; up has two: with the camera over Snake's
//    shoulder, and with any other. The game does not see it (it would walk him)
//  - in a Codec conversation down switches its view, where the player chose that over L3 + R3; not while the call asks something
//  - everywhere else - menus, lists, the Codec's tuner, the item and weapon windows - the directions are the game's
//  - with a hotkey's modifier down they are the hotkey's
// A press belongs to the one it was made for, until it is let go: what comes up under the finger, or what it leaves, never gets
// it. A tap of the weapons' direction takes the weapon off or puts it back on, as a trigger's; held it is the wheel (or, with
// the wheel off, the game's own window from the first moment).
// Pure: tests/dpad-keys
#pragma once

#include <cstdint>

namespace rt::input {

class DpadKeys {
public:
    enum Dir : uint32_t { kUp = 1, kDown = 2, kLeft = 4, kRight = 8, kAll = 15 };
    enum Does : uint8_t { kNothing, kItems, kWeapons, kCodec, kCamera, kShoulder, kCover, kMap, kDoesCount };
    static constexpr int kTap = 12, kQuick = 5, kRest = 3;  // retraces: a tap at most (as the triggers'); the pull it becomes; a contact that bounces

    struct Where {
        bool play = false;      // Snake is in the player's hands: no screen, menu or list of the game's or ours
        bool window = false;    // (in play) the item or the weapon window is open: the directions choose in it
        bool shoulder = false;  // the camera on the screen is over his shoulder
        bool talk = false;      // a conversation whose view can be switched
        bool muted = false;     // a hotkey's modifier is down
    };
    struct How {
        bool on = false;           // the shortcuts (else he walks)
        uint32_t ours = kAll;      // the directions the player has not bound to something of his own
        Does does[4] = {kNothing, kCodec, kItems, kWeapons};  // up, down, left, right
        Does upShoulder = kShoulder;
        bool downSwitches = false;
        bool wheel = false;
    };
    struct Out {
        uint32_t native = 0;                  // the directions the game gets
        bool items = false, weapons = false;  // held: the game's windows
        bool quick = false;                   // the weapon off, or on again
        bool wheel = false;                   // held: the wheel
        bool codec = false, camera = false, shoulder = false, cover = false, map = false, view = false;  // one retrace each
    };

    Out update(uint32_t down, const Where& where, const How& how) {
        Out out;
        for (int i = 0; i < 4; i++) {
            Key& k = keys_[i];
            const uint32_t bit = 1u << i;
            const bool now = (down & bit) != 0, ours = how.on && (how.ours & bit);
            if (k.up < 255) k.up++;
            if (now && !k.down) {
                if (k.up > kRest) press(k, i, ours, where, how, out);
                // (else the same press: the contact bounced)
            }
            if (now) {
                k.up = 0;
                if (k.held < 0xFFFF) k.held++;
                if (k.owner == kGame && !(ours && where.play && !where.window)) out.native |= bit;
                if (k.owner == kPlay && where.play) {
                    if (k.does == kItems) out.items = true;
                    if (k.does == kWeapons) (!k.wheel ? out.weapons : k.held > kTap ? out.wheel : k.waits) = true;
                }
            } else if (k.owner != kNobody && k.up > kRest) {  // let go
                if (k.owner == kPlay && k.does == kWeapons && k.waits && k.held <= kTap && where.play && !where.window) quick_ = kQuick;
                k.owner = kNobody, k.waits = false;
            }
            k.down = now;
        }
        if (out.wheel) out.weapons = false;  // (two directions of the weapons)
        if (!where.play || out.wheel || out.weapons) quick_ = 0;
        if (quick_ > 0) quick_--, out.quick = true;
        return out;
    }
    // what is held now is nobody's any more, until it is let go (the wheel closed under the finger, the game was paused)
    void drop() {
        for (Key& k : keys_) k.owner = kNobody, k.waits = false;
        quick_ = 0;
    }
    void drop(uint32_t down) {
        drop();
        for (int i = 0; i < 4; i++)
            if (down >> i & 1) keys_[i].down = true, keys_[i].up = 0;
    }

private:
    enum Owner : uint8_t { kNobody, kGame, kPlay, kView };
    struct Key {
        bool down = false, waits = false, wheel = false;  // (wheel: settled as it is pressed)
        uint8_t up = 255;
        uint16_t held = 0;
        Owner owner = kNobody;
        Does does = kNothing;
    };
    static void press(Key& k, int i, bool ours, const Where& where, const How& how, Out& out) {
        k.held = 0, k.waits = false, k.wheel = how.wheel, k.does = kNothing;
        if (where.muted) {
            k.owner = kNobody;
        } else if (i == 1 && how.downSwitches && where.talk) {
            k.owner = kView, out.view = true;
        } else if (ours && where.play && !where.window) {
            k.owner = kPlay;
            k.does = i == 0 && where.shoulder ? how.upShoulder : how.does[i];
            switch (k.does) {
            case kCodec: out.codec = !where.talk; break;  // (it is up already)
            case kCamera: out.camera = true; break;
            case kShoulder: out.shoulder = true; break;
            case kCover: out.cover = true; break;
            case kMap: out.map = true; break;
            default: break;
            }
        } else {
            k.owner = kGame;
        }
    }
    Key keys_[4];
    int quick_ = 0;
};

// input.cpp, for the Controls page: the player has this direction (0 up, 1 down, 2 left, 3 right) on an action or a hotkey
// of his own, which comes first
bool dpadTaken(int direction);

}  // namespace rt::input
