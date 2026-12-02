// TPG:  TPG [-fl <mode>] [-df <mode>] [-jf <mode>] [-bt <n>] [-tl <ms>] [-xf <0|1|r>]
//           <DALG|PODEM> <output-tp-file>
//

// FL <- all single stuck-at faults (not yet detected), random target order
// for each target f still in FL:
//     tp <- ATPG(f); if none, count it (redundant or aborted) and keep f in FL
//     fill x bits (-xf, default 0)
//     DFs <- PFS(FL, tp); FL <- FL - DFs
//     keep tp only if it detected at least one new fault

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <iostream>
#include <set>
#include <stdexcept>
#include <string>
#include "TPG.h"
#include "commands.h"
#include "io.h"
#include "FAULT_ORDER.h"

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
    const string TP_TMP = "tpg_tmp.tp", FL_TMP = "tpg_tmp.fl", DET_TMP = "tpg_tmp_det.fl";
    auto cleanup = [&]() {
        remove(TP_TMP.c_str());
        remove(FL_TMP.c_str());
        remove(DET_TMP.c_str());
    };
    auto fail = [&](const string& msg) {
        cerr << "TPG: " << msg << "\n";
        cleanup();
        return false;
    };
    if (ckt.node_ids.empty()) return fail("no circuit loaded");
    auto t0 = chrono::steady_clock::now();

    // FL: all single stuck-at faults ordered by selected fault-ordering heuristic
    vector<Fault> order = order_fault_list(ckt, o);
    set<Fault> fl(order.begin(), order.end());

    vector<vector<int>> tps;
    size_t detected = 0;
    int redundant = 0, aborted = 0, target_missed = 0;
    long backtracks = 0;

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
        if (!writeTP(TP_TMP, ckt.pi_ids, {tp}) ||
            !writeFL(FL_TMP, vector<Fault>(fl.begin(), fl.end())))
            return fail("cannot write temp files for " + tag);
        remove(DET_TMP.c_str());  // so a stale result is never read
        vector<Fault> det;
        if (!cmdPFS(ckt, TP_TMP, FL_TMP, DET_TMP) || !readFL(DET_TMP, det))
            return fail("PFS failed for " + tag);

        if (find(det.begin(), det.end(), f) == det.end()) {
            ++target_missed;
            cerr << "TPG: warning: pattern for " << tag << " does not detect it\n";
        }
        size_t gain = 0;
        for (const Fault& d : det) gain += fl.erase(d);
        if (gain) {
            tps.push_back(tp);
            detected += gain;
        }
    }
    cleanup();

    if (!writeTP(o.out_file, ckt.pi_ids, tps)) return fail("cannot write " + o.out_file);

    double secs = chrono::duration<double>(chrono::steady_clock::now() - t0).count();
    cout << "TPG " << o.alg << ": " << tps.size() << " TPs, FC "
         << 100.0 * detected / order.size() << "% (" << detected << "/" << order.size()
         << "), remaining " << fl.size() << ", redundant " << redundant
         << ", aborted " << aborted << ", backtracks " << backtracks
         << ", target missed " << target_missed << ", " << secs << " s\n";
    return true;
}
