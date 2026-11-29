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
bool cmdTPFC(Circuit& ckt, int count, int freq, const std::string& tpFile,
             const std::string& reportFile);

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

#endif
