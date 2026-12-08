#include "engine/board.h"
#include "engine/fen.h"
#include "engine/move_execution.h"
#include "engine/game_status.h"
#include "engine/uci.h"
#include "engine/search.h"
#include "engine/nnue.h"
#include <iostream>
#include <vector>
#include <windows.h>
#include <fstream>

bool extract_embedded_bin();

int main() {
    initialize_LMR();
    initialize_zobrist();
    resize_tt(SEARCH_OPTIONS.hash_mb);
    Board.position_hash=calculate_hash();
     if (!extract_embedded_bin()) {
        std::cerr << "info string ERROR: Failed to extract embedded quantised.bin\n";
        return 1;
    }
    nnue_initialize();
    uci_loop();
    return 0;
}

extern "C" {
    extern const unsigned char _binary_quantised_bin_start[];
    extern const unsigned char _binary_quantised_bin_end[];
}

bool extract_embedded_bin()
{
    std::ofstream file("quantised.bin", std::ios::binary);

    if (!file) {
        std::cerr << "info string ERROR: Cannot create quantised.bin\n";
        return false;
    }

    file.write(
        reinterpret_cast<const char*>(_binary_quantised_bin_start),
        _binary_quantised_bin_end - _binary_quantised_bin_start
    );

    return file.good();
}
