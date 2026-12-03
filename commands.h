#ifndef COMMANDS_H
#define COMMANDS_H

#include <string>
#include <vector>
#include "circuit.h"
#include "atpg_types.h"
#include "io.h"

bool cmdLogicSim(Circuit& ckt, const std::string& inFile, const std::string& outFile);
bool cmdRTPG(Circuit& ckt, int count, char mode, const std::string& outFile);


bool cmdRFL(Circuit& ckt, const std::string& outFile);
std::vector<Fault> computeRFL(const Circuit& ckt);

bool cmdDFS(Circuit& ckt, const std::string& tpFile, const std::string& outFile);


bool cmdPFS(Circuit& ckt, const std::string& tpFile, const std::string& flFile,
            const std::string& outFile);
// PFS without file I/O (used by TPG and DTPFC)
std::vector<Fault> pfsDetect(const Circuit& ckt, const std::vector<int>& tp_ids,
                             const std::vector<std::vector<int>>& pats,
                             const std::vector<Fault>& target_faults);
bool cmdTPFC(Circuit& ckt, int count, int freq, const std::string& tpFile,
             const std::string& reportFile);
// TPFC report for the patterns in tpFile, over all single stuck-at faults
bool cmdDTPFC(Circuit& ckt, const std::string& tpFile, int freq, const std::string& reportFile);

// Compute SCOAP metrics in-memory so DALG and PODEM can also call it for heuristics
std::vector<ScoapMetrics> compute_scoap(const Circuit& ckt);

// Phase 3 CLI command handlers
bool cmdSCOAP(const Circuit& ckt, const std::string& output_filename);
// heuristic = true: Phase 3 behavior (SCOAP / level ordering), used by the DALG / PODEM commands.
// heuristic = false: base mode for TPG baseline, every choice in fixed node / fanin order.
bool cmdDALG(const Circuit& ckt, int target_node, int fault_val, const std::string& output_filename,
             bool heuristic = true);
bool cmdPODEM(const Circuit& ckt, int target_node, int fault_val, const std::string& output_filename,
              bool heuristic = true);

// Phase 4: ATPG solvers for TPG (no file I/O). Settings come from TpgOptions
// (-df, -jf, -bt, -tl; see TPG.h).
struct TpgOptions;
struct AtpgResult {
    bool found = false;            // a test pattern is in `pattern`
    bool aborted = false;          // hit -bt / -tl; fault status unknown
    long backtracks = 0;
    double ms = 0;
    std::vector<Logic5> pattern;   // one value per PI, in ckt.pi_ids order; L5_X = don't care
};
// found == false && aborted == false  ->  the fault is redundant
AtpgResult run_dalg(const Circuit& ckt, int node, int sa, const TpgOptions& opt);
AtpgResult run_podem(const Circuit& ckt, int node, int sa, const TpgOptions& opt);

#endif
