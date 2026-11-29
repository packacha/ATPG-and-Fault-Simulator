#ifndef FAULT_ORDER_H
#define FAULT_ORDER_H

#include <vector>
#include "circuit.h"
#include "io.h"
#include "TPG.h"

// Returns all single stuck-at faults ordered according to opts.fl_order:
//   "default"    : random shuffle (vanilla baseline)
//   "rfl"        : Fault Order 1 - collapsed RFL checkpoint faults first, then remaining faults
//   "scoap_hard" : Fault Order 2 - highest SCOAP detection cost (CC + CO) first
//   "scoap_easy" : Fault Order 2 - lowest SCOAP detection cost (CC + CO) first
//   "level_high" : Fault Order 2 - highest topological level (closest to PO) first
//   "level_low"  : Fault Order 2 - lowest topological level (closest to PI) first
std::vector<Fault> order_fault_list(const Circuit& ckt, const TpgOptions& opts);

#endif // FAULT_ORDER_H
