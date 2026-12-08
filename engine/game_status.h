#ifndef GAME_STATUS_H
#define GAME_STATUS_H

#include "constants.h"
#include "board.h"
#include "move_generation.h"
#include "move_execution.h"
#include <string>

bool has_non_pawn_material();
bool is_in_check(bool is_white);
bool is_checkmate(bool is_white);
bool is_stalemate(bool is_white);
bool fiftymove();
bool insufficient_material();
bool threefold_rep();
bool is_draw();
std::string get_game_status(bool is_white);

#endif
