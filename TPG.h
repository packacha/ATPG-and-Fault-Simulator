#ifndef TPG_H
#define TPG_H

// Phase 4 TPG interface.

#include <random>
#include <string>
#include <vector>
#include "circuit.h"

// Everything the TPG command line can set.
// Defaults = the baseline (vanilla) TPG.
struct TpgOptions {
    std::string alg = "PODEM";          // DALG | PODEM
    std::string out_file;               // output test-pattern file
    std::string fl_order = "default";   // default | rfl | scoap_hard | scoap_easy | level_high | level_low
};

// Parses the tokens after "TPG":  TPG <DALG|PODEM> <output-tp-file>
// Returns false (and prints why) on a bad command.
bool parseTpgArgs(const std::vector<std::string>& args, TpgOptions& opts);

// Runs TPG on the loaded circuit and writes the test patterns to opts.out_file.
bool cmdTPG(Circuit& ckt, const TpgOptions& opts);

// One random generator for TPG, seeded from ./simulator <seed> (default 658).
std::mt19937& tpg_rng();
void tpg_seed(unsigned seed);

#endif // TPG_H
