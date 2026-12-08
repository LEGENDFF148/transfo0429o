#ifndef UCI_H
#define UCI_H

#include "fen.h"
#include "move_execution.h"
#include "board.h"
#include "constants.h"
#include "search.h"
#include <iostream>
#include <sstream>
#include <string>

void uci_loop();
void handle_position(const std::string& command);
void handle_go(const std::string& command);
void handle_newgame();

#endif
