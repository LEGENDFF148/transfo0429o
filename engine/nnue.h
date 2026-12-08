#ifndef NNUE_H
#define NNUE_H

#include <atomic>


void nnue_initialize();
bool nnue_load(const char* path);
bool nnue_ready();
int nnue_evaluate();

void nnue_begin_search();
void nnue_end_search();

void nnue_do_move(int from, int to, int promotion, bool castling, bool en_passant);
void nnue_undo_move();
void nnue_do_null_move();
void nnue_undo_null_move();

const char* nnue_mirror_fen();

extern bool NNUE_USE;
extern char NNUE_EVAL_FILE[260];

#endif
