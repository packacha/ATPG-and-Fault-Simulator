// TPFC <tp-count> <freq> <output-tp-file> <report-file>
// Random patterns -> output-tp-file, then the same FC report as DTPFC

#include <iostream>
#include "commands.h"

using namespace std;

bool cmdTPFC(Circuit& ckt, int count, int freq, const string& tpFile, const string& reportFile) {
    if (count <= 0 || freq <= 0) {
        cout << "TPFC: tp-count and freq must be positive integers\n";
        return false;
    }
    return cmdRTPG(ckt, count, 'b', tpFile) && cmdDTPFC(ckt, tpFile, freq, reportFile);
}
