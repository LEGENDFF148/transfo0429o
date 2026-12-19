#include "engine/board.h"
#include "engine/fen.h"
#include "engine/move_execution.h"
#include "engine/game_status.h"
#include "engine/uci.h"
#include "engine/search.h"
#include "engine/nnue.h"
#include <iostream>

int main() {
    initialize_LMR();
    initialize_zobrist();
    resize_tt(SEARCH_OPTIONS.hash_mb);
    Board.position_hash = calculate_hash();
    nnue_initialize();
    if (!nnue_ready()) {
        std::cerr << "info string ERROR: Failed to initialize NNUE weights\n";
        return 1;
    }
    uci_loop();
    return 0;
}
