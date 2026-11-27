#include <algorithm>
#include <iostream>
#include "commands.h"
#include "io.h"
#include "simulator.h"
using namespace std;

// LEV: node -> level vs. LOGICSIM: node -> value (0/1/x, needs LEV levels)
// LOGICSIM: compute PO values
//   in : PI ids -> patterns    1,2,3,6,7 / 0,1,1,0,0
//   out: PO ids -> results     22,23 / 1,1
bool cmdLogicSim(Circuit& ckt, const string& inFile, const string& outFile) {
    vector<int> pi_ids;
    vector<vector<int>> pats;
    if (!readTP(inFile, pi_ids, pats)) return false;

    // PO ids increasing
    vector<int> po_sorted = ckt.po_ids;
    sort(po_sorted.begin(), po_sorted.end());

    LogicSimulator sim(ckt);
    vector<vector<int>> results;
    for (const vector<int>& p : pats) {
        // set PI values for this pattern
        ckt.resetNodeValues();
        for (size_t i = 0; i < pi_ids.size(); ++i)
            ckt.setNodeValue(pi_ids[i], p[i]);

        if (!sim.simulate()) {
            cout << sim.error() << "\n";
            return false;
        }

        // collect PO values
        vector<int> out;
        for (int id : po_sorted) out.push_back(ckt.getNodeValue(id));
        results.push_back(out);
    }

    return writeTP(outFile, po_sorted, results);
}
