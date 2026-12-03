#ifndef RTP_H
#define RTP_H

#include <set>
#include <vector>
#include "circuit.h"
#include "io.h"
#include "TPG.h"

// Random test patterns before ATPG (-rtp v1..v4). Removes detected faults from fl
// and appends the kept patterns (ckt.pi_ids order) to tps.
//   v1: until FC >= -tfc
//   v2: until one pattern improves FC by less than -dfc
//   v3: until the average FC improvement of the last -k patterns is less than -dfc
//   v4: v3 stop rule, but each pattern is the best of -q random candidates,
//       and a pattern that detects nothing new is not kept
// v1-v3 keep every random pattern.
void runRTP(const Circuit& ckt, const TpgOptions& o, std::set<Fault>& fl,
            std::vector<std::vector<int>>& tps);

#endif // RTP_H
