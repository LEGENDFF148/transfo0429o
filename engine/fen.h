#ifndef FEN_H
#define FEN_H

#include "constants.h"
#include "board.h"
#include <string>

void load_fen(const std::string& fen);
std::string genrate_fen();

#endif
