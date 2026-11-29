// TPG baseline:  TPG <DALG|PODEM> <output-tp-file>
//
// FL <- all single stuck-at faults (not yet detected), random target order
// for each target f still in FL:
//     tp <- ATPG(f); if none, count it and keep f in FL
//     x -> 0
//     DFs <- PFS(FL, tp); FL <- FL - DFs
//     keep tp only if it detected at least one new fault

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <iostream>
#include <set>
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

bool parseTpgArgs(const vector<string>& args, TpgOptions& o) {
    o = TpgOptions{};
    vector<string> positional;

    for (size_t i = 0; i < args.size(); ++i) {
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
        cout << "Usage: TPG [-fl <default|rfl|scoap_hard|scoap_easy|level_high|level_low>] <DALG|PODEM> <output-tp-file>\n";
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
    int no_pattern = 0, target_missed = 0;

    for (const Fault& f : order) {
        if (!fl.count(f)) continue;  // already detected
        string tag = to_string(f.node) + "@" + to_string(f.sa);

        // ATPG writes one ternary pattern, or an empty file if it finds none
        // base mode: no SCOAP / level ordering inside the ATPG
        bool ok = (o.alg == "DALG") ? cmdDALG(ckt, f.node, f.sa, TP_TMP, false)
                                    : cmdPODEM(ckt, f.node, f.sa, TP_TMP, false);
        if (!ok) return fail(o.alg + " failed on " + tag);
        vector<int> ids;
        vector<vector<int>> pat;
        if (!readTP(TP_TMP, ids, pat)) return fail("cannot read ATPG output for " + tag);
        if (pat.empty()) {
            ++no_pattern;  // untestable or aborted; f stays in FL
            continue;
        }
        if (pat[0].size() != ids.size()) return fail("bad ATPG pattern for " + tag);

        for (int& v : pat[0])
            if (v == LOGIC_X) v = 0;

        // PFS on the remaining faults
        if (!writeTP(TP_TMP, ids, {pat[0]}) ||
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
            tps.push_back(pat[0]);
            detected += gain;
        }
    }
    cleanup();

    if (!writeTP(o.out_file, ckt.pi_ids, tps)) return fail("cannot write " + o.out_file);

    double secs = chrono::duration<double>(chrono::steady_clock::now() - t0).count();
    cout << "TPG " << o.alg << ": " << tps.size() << " TPs, FC "
         << 100.0 * detected / order.size() << "% (" << detected << "/" << order.size()
         << "), remaining " << fl.size() << ", no pattern " << no_pattern
         << ", target missed " << target_missed << ", " << secs << " s\n";
    return true;
}
