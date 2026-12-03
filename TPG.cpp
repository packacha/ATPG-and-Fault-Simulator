// TPG:  TPG [-fl <mode>] [-df <mode>] [-jf <mode>] [-bt <n>] [-tl <ms>] [-xf <0|1|r>]
//           [-rtp <v0..v4>] [-tfc <%>] [-dfc <%>] [-k <n>] [-q <n>] [-rmax <n>]
//           <DALG|PODEM> <output-tp-file>
//

// FL <- all single stuck-at faults (not yet detected), random target order
// -rtp: random patterns first (RTP.cpp), dropping detected faults
// for each target f still in FL:
//     tp <- ATPG(f); if none, count it (redundant or aborted) and keep f in FL
//     fill x bits (-xf, default 0)
//     DFs <- PFS(FL, tp); FL <- FL - DFs
//     keep tp only if it detected at least one new fault

#include <algorithm>
#include <chrono>
#include <iostream>
#include <set>
#include <stdexcept>
#include <string>
#include "TPG.h"
#include "commands.h"
#include "io.h"
#include "FAULT_ORDER.h"
#include "RTP.h"

using namespace std;

mt19937& tpg_rng() {
    static mt19937 rng(658);
    return rng;
}

void tpg_seed(unsigned seed) { tpg_rng().seed(seed); }

// Value after a flag, lowercased; false if missing
static bool flagValue(const vector<string>& args, size_t& i, string& v) {
    if (i + 1 >= args.size()) {
        cout << "TPG: " << args[i] << " requires a value\n";
        return false;
    }
    v = args[++i];
    transform(v.begin(), v.end(), v.begin(), ::tolower);
    return true;
}
 
// Non-negative number after a flag
static bool flagNumber(const vector<string>& args, size_t& i, double& num) {
    string v;
    if (!flagValue(args, i, v)) return false;
    try {
        size_t used = 0;
        num = stod(v, &used);
        if (used != v.size() || num < 0) throw invalid_argument(v);
    } catch (...) {
        cout << "TPG: " << args[i - 1] << " needs a non-negative number\n";
        return false;
    }
    return true;
}

// Positive integer after a flag
static bool flagCount(const vector<string>& args, size_t& i, int& n) {
    double num;
    if (!flagNumber(args, i, num)) return false;
    if (!(num >= 1 && num <= 1e9) || num != static_cast<int>(num)) {
        cout << "TPG: " << args[i - 1] << " needs a positive integer\n";
        return false;
    }
    n = static_cast<int>(num);
    return true;
}

bool parseTpgArgs(const vector<string>& args, TpgOptions& o) {
    o = TpgOptions{};
    vector<string> positional;

    for (size_t i = 0; i < args.size(); ++i) {
        string v;
        double num;
        if (args[i] == "-df") {
            if (!flagValue(args, i, v)) return false;
            if (v == "base") o.df = DfMode::BASE;
            else if (v == "nl") o.df = DfMode::NL;
            else if (v == "nh") o.df = DfMode::NH;
            else if (v == "lh") o.df = DfMode::LH;
            else if (v == "cc") o.df = DfMode::CC;
            else { cout << "TPG: -df must be base, nl, nh, lh or cc\n"; return false; }
            continue;
        }
        if (args[i] == "-jf") {
            if (!flagValue(args, i, v)) return false;
            if (v == "base") o.jf = JfMode::BASE;
            else if (v == "v0" || v == "vo") o.jf = JfMode::V0;
            else { cout << "TPG: -jf must be base or v0\n"; return false; }
            continue;
        }
        if (args[i] == "-xf") {
            if (!flagValue(args, i, v)) return false;
            if (v == "0") o.xfill = XFill::ZERO;
            else if (v == "1") o.xfill = XFill::ONE;
            else if (v == "r") o.xfill = XFill::RANDOM;
            else { cout << "TPG: -xf must be 0, 1 or r\n"; return false; }
            continue;
        }
        if (args[i] == "-bt") {
            if (!flagNumber(args, i, num)) return false;
            o.backtrack_limit = static_cast<long>(num);
            continue;
        }
        if (args[i] == "-tl") {
            if (!flagNumber(args, i, num)) return false;
            o.time_limit_ms = num;
            continue;
        }
        if (args[i] == "-rtp") {
            if (!flagValue(args, i, v)) return false;
            if (v.size() != 2 || v[0] != 'v' || v[1] < '0' || v[1] > '4') {
                cout << "TPG: -rtp must be v0, v1, v2, v3 or v4\n";
                return false;
            }
            o.rtp = v[1] - '0';
            continue;
        }
        if (args[i] == "-tfc" || args[i] == "-dfc") {
            bool target = (args[i] == "-tfc");
            if (!flagNumber(args, i, num)) return false;
            if (!(num <= 100)) { cout << "TPG: " << args[i - 1] << " must be 0 to 100\n"; return false; }
            (target ? o.rtp_tfc : o.rtp_dfc) = num;
            continue;
        }
        if (args[i] == "-k" || args[i] == "-q" || args[i] == "-rmax") {
            int& n = (args[i] == "-k") ? o.rtp_k : (args[i] == "-q") ? o.rtp_q : o.rtp_max;
            if (!flagCount(args, i, n)) return false;
            continue;
        }
        if (args[i] == "-fl") {
            if (i + 1 >= args.size()) {
                cout << "TPG: -fl requires a mode (default|rfl|scoap_hard|scoap_easy|level_high|level_low)\n";
                return false;
            }
            o.fl_order = args[++i];
            transform(o.fl_order.begin(), o.fl_order.end(), o.fl_order.begin(), ::tolower);
            if (o.fl_order != "default" && o.fl_order != "rfl" &&
                o.fl_order != "scoap_hard" && o.fl_order != "scoap_easy" &&
                o.fl_order != "level_high" && o.fl_order != "level_low") {
                cout << "TPG: invalid -fl mode '" << o.fl_order << "'\n";
                return false;
            }
        } 
        else {
            positional.push_back(args[i]);
        }
    }
    
    if (positional.size() != 2) {
        cout << "Usage: TPG [-fl <default|rfl|scoap_hard|scoap_easy|level_high|level_low>]\n"
                "           [-df <base|nl|nh|lh|cc>] [-jf <base|v0>] [-bt <n>] [-tl <ms>] [-xf <0|1|r>]\n"
                "           [-rtp <v0|v1|v2|v3|v4>] [-tfc <%>] [-dfc <%>] [-k <n>] [-q <n>] [-rmax <n>]\n"
                "           <DALG|PODEM> <output-tp-file>\n";
        return false;
    }
    
    o.alg = positional[0];
    transform(o.alg.begin(), o.alg.end(), o.alg.begin(), ::toupper);
    if (o.alg != "DALG" && o.alg != "PODEM") {
        cout << "TPG: algorithm must be DALG or PODEM\n";
        return false;
    }
    o.out_file = positional[1];
    return true;
}

// ATPG pattern -> binary test pattern (-xf: x bits become 0, 1 or random)
static vector<int> fillXBits(const vector<Logic5>& pattern, XFill mode) {
    vector<int> out;
    out.reserve(pattern.size());
    for (Logic5 v : pattern) {
        if (v == L5_ONE || v == L5_D) out.push_back(1);
        else if (v == L5_ZERO || v == L5_DBAR) out.push_back(0);
        else if (mode == XFill::ONE) out.push_back(1);
        else if (mode == XFill::RANDOM) out.push_back(static_cast<int>(tpg_rng()() & 1u));
        else out.push_back(0);
    }
    return out;
}

bool cmdTPG(Circuit& ckt, const TpgOptions& o) {
    auto fail = [&](const string& msg) {
        cerr << "TPG: " << msg << "\n";
        return false;
    };
    if (ckt.node_ids.empty()) return fail("no circuit loaded");
    auto t0 = chrono::steady_clock::now();

    // FL: all single stuck-at faults ordered by selected fault-ordering heuristic
    vector<Fault> order = order_fault_list(ckt, o);
    set<Fault> fl(order.begin(), order.end());

    vector<vector<int>> tps;
    int redundant = 0, aborted = 0, target_missed = 0;
    long backtracks = 0;

    auto seconds = [&]() { return chrono::duration<double>(chrono::steady_clock::now() - t0).count(); };
    if (o.rtp) {
        runRTP(ckt, o, fl, tps);
        cout << "RTP v" << o.rtp << ": " << tps.size() << " TPs, FC "
             << 100.0 * (order.size() - fl.size()) / order.size() << "%, " << seconds() << " s\n";
    }

    for (const Fault& f : order) {
        if (!fl.count(f)) continue;  // already detected
        string tag = to_string(f.node) + "@" + to_string(f.sa);

        // ATPG with the -df / -jf / -bt / -tl settings in o
        AtpgResult r = (o.alg == "DALG") ? run_dalg(ckt, f.node, f.sa, o)
                                         : run_podem(ckt, f.node, f.sa, o);
        backtracks += r.backtracks;
        if (!r.found) {
            if (r.aborted) ++aborted;    // gave up; f stays in FL
            else ++redundant;            // proven untestable; f stays in FL
            continue;
        }
        if (r.pattern.size() != ckt.pi_ids.size()) return fail("bad ATPG pattern for " + tag);
        vector<int> tp = fillXBits(r.pattern, o.xfill);
 
        // PFS on the remaining faults
        vector<Fault> det = pfsDetect(ckt, ckt.pi_ids, {tp}, vector<Fault>(fl.begin(), fl.end()));

        if (find(det.begin(), det.end(), f) == det.end()) {
            ++target_missed;
            cerr << "TPG: warning: pattern for " << tag << " does not detect it\n";
        }
        for (const Fault& d : det) fl.erase(d);
        if (!det.empty()) tps.push_back(tp);
    }

    if (!writeTP(o.out_file, ckt.pi_ids, tps)) return fail("cannot write " + o.out_file);

    size_t detected = order.size() - fl.size();
    cout << "TPG " << o.alg << ": " << tps.size() << " TPs, FC "
         << 100.0 * detected / order.size() << "% (" << detected << "/" << order.size()
         << "), remaining " << fl.size() << ", redundant " << redundant
         << ", aborted " << aborted << ", backtracks " << backtracks
         << ", target missed " << target_missed << ", " << seconds() << " s\n";
    return true;
}
