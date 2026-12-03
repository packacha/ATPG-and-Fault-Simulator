// Random test pattern phase of TPG (see RTP.h)

#include <deque>
#include "RTP.h"
#include "commands.h"

using namespace std;

static vector<int> randomPattern(size_t n) {
    vector<int> tp(n);
    for (int& v : tp) v = static_cast<int>(tpg_rng()() & 1u);
    return tp;
}

void runRTP(const Circuit& ckt, const TpgOptions& o, set<Fault>& fl, vector<vector<int>>& tps) {
    if (o.rtp == 0) return;
    const double total = 2.0 * ckt.node_ids.size();   // all single stuck-at faults
    const int candidates = (o.rtp == 4) ? o.rtp_q : 1;
    deque<double> last;                               // FC gain (%) of the last K patterns

    for (int n = 0; n < o.rtp_max && !fl.empty(); ++n) {
        if (o.rtp == 1 && 100.0 * (total - fl.size()) / total >= o.rtp_tfc) break;

        // Best of Q candidates (Q = 1 for v1-v3); first one wins a tie
        const vector<Fault> remaining(fl.begin(), fl.end());
        vector<int> best_tp;
        vector<Fault> best_det;
        for (int i = 0; i < candidates; ++i) {
            vector<int> tp = randomPattern(ckt.pi_ids.size());
            vector<Fault> det = pfsDetect(ckt, ckt.pi_ids, {tp}, remaining);
            if (i == 0 || det.size() > best_det.size()) {
                best_tp = tp;
                best_det = det;
            }
        }

        for (const Fault& f : best_det) fl.erase(f);
        if (o.rtp != 4 || !best_det.empty()) tps.push_back(best_tp);

        double gain = 100.0 * best_det.size() / total;
        if (o.rtp == 2 && gain < o.rtp_dfc) break;
        if (o.rtp >= 3) {
            last.push_back(gain);
            if (static_cast<int>(last.size()) > o.rtp_k) last.pop_front();
            double sum = 0;
            for (double g : last) sum += g;
            if (static_cast<int>(last.size()) == o.rtp_k && sum / o.rtp_k < o.rtp_dfc) break;
        }
    }
}
