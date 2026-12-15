// The disc this build was recompiled from (CMake MGSTT_GAME_ID, config/<ID>): GGSEA4 USA (reference implementation), GGSJA4 Japan
// (also the Korean patch on it), GGSPA4 Europe. Every check of the game ID, the card
// file, the save state header and the texture pack folder use it, so a build runs only the region it was made from.
#pragma once
#ifndef MGSTT_GAME_ID
#define MGSTT_GAME_ID "GGSEA4"
#endif
#define MGSTT_CARD_FILE MGSTT_GAME_ID "_A.raw"
#define MGSTT_REGION_NAME \
    (MGSTT_GAME_ID[3] == 'E' ? "USA" : MGSTT_GAME_ID[3] == 'J' ? "Japan" : MGSTT_GAME_ID[3] == 'P' ? "Europe" : "?")
