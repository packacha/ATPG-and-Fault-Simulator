// DTPFC <tp-file> <freq> <report-file>
// Fault coverage of the patterns in a file, reported every <freq> patterns and after the last.
// Report format is the Phase 2 TPFC one: one FC value (%, two decimals) per line.
// Counts all single stuck-at faults, so the last line matches the FC printed by TPG.

#include <fstream>
#include <iomanip>
#include <iostream>
#include <set>
#include "commands.h"

using namespace std;

bool cmdDTPFC(Circuit& ckt, const string& tpFile, int freq, const string& reportFile) {
    if (freq <= 0) {
        cout << "DTPFC: freq must be a positive integer\n";
        return false;
    }
    vector<int> ids;
    vector<vector<int>> pats;
    if (!readTP(tpFile, ids, pats)) return false;
    if (set<int>(ids.begin(), ids.end()) != set<int>(ckt.pi_ids.begin(), ckt.pi_ids.end())) {
        cout << "DTPFC: PIs in " << tpFile << " do not match the circuit\n";
        return false;
    }

    set<Fault> fl;
    for (int id : ckt.node_ids) {
        fl.insert({id, 0});
        fl.insert({id, 1});
    }
    const size_t total = fl.size();

    ofstream rpt(reportFile);
    rpt << fixed << setprecision(2);
    for (size_t i = 0; i < pats.size(); ++i) {
        for (const Fault& f : pfsDetect(ckt, ids, {pats[i]}, vector<Fault>(fl.begin(), fl.end())))
            fl.erase(f);
        if ((i + 1) % freq == 0 || i + 1 == pats.size())
            rpt << 100.0 * (total - fl.size()) / total << "\n";
    }
    rpt.close();
    if (rpt.fail()) {
        cout << "DTPFC: cannot write " << reportFile << "\n";
        return false;
    }
    cout << pats.size() << " TPs, FC " << 100.0 * (total - fl.size()) / total
         << "% (" << total - fl.size() << "/" << total << ")\n";
    return true;
}
