#ifndef TPG_H
#define TPG_H

// Phase 4 TPG interface.

#include <random>
#include <string>
#include <vector>
#include "circuit.h"

// ATPG heuristic settings (Member 2)
enum class DfMode { BASE, NL, NH, LH, CC };   // -df base|nl|nh|lh|cc
enum class JfMode { BASE, V0, CLASSIC };      // -jf base|v0 (CLASSIC = Phase 3 DALG/PODEM commands)
enum class XFill { ZERO, ONE, RANDOM };       // -xf 0|1|r

// Everything the TPG command line can set.
// Defaults = the baseline (vanilla) TPG.
struct TpgOptions {
    std::string alg = "PODEM";          // DALG | PODEM
    std::string out_file;               // output test-pattern file
    std::string fl_order = "default";   // default | rfl | scoap_hard | scoap_easy | level_high | level_low

    // Random test patterns before ATPG (see RTP.h). FC values are in percent.
    int rtp = 0;                        // -rtp v0..v4, 0 = off
    double rtp_tfc = 80;                // -tfc, v1 target FC
    double rtp_dfc = 0.1;               // -dfc, v2-v4 minimum FC improvement
    int rtp_k = 10;                     // -k, v3/v4 window
    int rtp_q = 5;                      // -q, v4 candidates per pattern
    int rtp_max = 1000;                 // -rmax, safety limit on random rounds

    DfMode df = DfMode::BASE;
    JfMode jf = JfMode::BASE;
    XFill xfill = XFill::ZERO;
    long backtrack_limit = 10000;   // -bt, per fault, 0 = unlimited
    double time_limit_ms = 0;       // -tl, per fault, 0 = unlimited
};

// Parses the tokens after "TPG":  TPG <DALG|PODEM> <output-tp-file>
// Returns false (and prints why) on a bad command.
bool parseTpgArgs(const std::vector<std::string>& args, TpgOptions& opts);

// Runs TPG on the loaded circuit and writes the test patterns to opts.out_file
bool cmdTPG(Circuit& ckt, const TpgOptions& opts);

// One random generator for TPG, seeded from ./simulator <seed> (default 658)
std::mt19937& tpg_rng();
void tpg_seed(unsigned seed);

#endif // TPG_H
