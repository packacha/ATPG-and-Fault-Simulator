#include <algorithm>
#include <cstdlib>
#include <ctime>
#include "commands.h"
#include "io.h"
using namespace std;

// RTPG: random patterns -> write tp file (PI ids -> patterns)
// b: 0/1    t: 0/1/x
bool cmdRTPG(Circuit& ckt, int count, char mode, const string& outFile) {
    // seed once (same second -> same patterns)
    static bool seeded = false;
    if (!seeded) { srand(time(0)); seeded = true; }

    // PI ids increasing order
    vector<int> pi_sorted = ckt.pi_ids;
    sort(pi_sorted.begin(), pi_sorted.end());

    // count x #PI table, random 0/1 (b) or 0/1/x (t)
    int range = (mode == 't') ? 3 : 2;
    vector<vector<int>> pats(count, vector<int>(pi_sorted.size()));
    for (vector<int>& p : pats)
        for (int& v : p) v = rand() % range; // b: 0~1, t: 0~2 (2 = x)

    return writeTP(outFile, pi_sorted, pats);
}
