// The memory card kept the same on several computers, through a folder the player chooses: one that OneDrive, Google
// Drive, Dropbox, Syncthing or a network share already carries. Off until it is chosen. MGSTT opens no connection and
// asks for no account: it reads and writes that folder, and what carries it elsewhere is the player's own program.
//
//   <folder>/MGSTT/<card>            the card, the same raw image as saves/<card>
//   <folder>/MGSTT/<card>.sync       its size and hash: a card that has not all arrived yet is left alone
//   <folder>/MGSTT/history/          the cards replaced there, the last ten
//   saves/sync/<card>                the card as it was when both sides were last the same
//   saves/backup/sync-*              the cards replaced here, the last twenty
//
// With the card as it was last, who changed what is known: one side changed, the other takes it; both did, the cards are
// joined save by save, and for a save changed on both the newer one stays (the other card is in the backups).
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace rt::savesync {

enum class Result {
    Same,      // nothing to do
    Sent,      // this card went to the folder
    Received,  // the folder's card came here
    Joined,    // both had changed: one card with the saves of the two, on both sides
    Waiting,   // the folder's card has not all arrived
    Conflict,  // both had changed and they do not fit in one card: each side keeps its own
    Failed,    // a file or the folder could not be read or written: nothing was changed
};
const char* name(Result r);

// Before the game opens the card (all paths UTF-8). detail: what happened, for the log
Result start(const std::string& card, const std::string& folder, std::string& detail);
// After the game wrote to the card: image goes to the folder, unless another computer's card came there meanwhile
// (Waiting: the next start joins them)
Result send(const std::string& card, const std::vector<uint8_t>& image, const std::string& folder, std::string& detail);

}  // namespace rt::savesync
