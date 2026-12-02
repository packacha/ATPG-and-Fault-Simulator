#include <iostream>
#include <vector>
#include <unordered_map>
#include <queue>
#include <algorithm>
#include <chrono>
#include "commands.h"
#include "circuit.h"
#include "io.h"
#include "atpg_types.h"
#include "TPG.h"
 
using namespace std;
 
static const int SCOAP_INF = 100000000;     // cap on SCOAP values
 
static bool isFaultEffect(Logic5 v) { return v == L5_D || v == L5_DBAR; }
 
// Fault-free value of a 5-valued signal (D -> 1, D_BAR -> 0)
static int goodValue(Logic5 v) {
    if (v == L5_ONE || v == L5_D) return 1;
    if (v == L5_ZERO || v == L5_DBAR) return 0;
    return -1;
}
 
struct PodemCircuit {
    int n = 0;
    vector<int> node_id;
    vector<int> gtype;
    vector<vector<int>> fanin;
    vector<vector<int>> fanout;
    vector<char> is_pi, is_po;
    vector<int> pis;
    vector<int> pos;
    vector<int> topo;
    vector<int> level;               // branch = stem level, gate = max(fanin) + 1
    vector<int> cc0, cc1, co;        // all 0 unless a mode needs SCOAP
    DfMode df = DfMode::BASE;
    JfMode jf = JfMode::BASE;
};
 
// Search state for one target fault
struct PodemState {
    int fault_node = -1;
    int fault_sa = 0;
    Logic5 site_good = L5_X;
    vector<Logic5> assign;          // PI assignments (L5_ZERO / L5_ONE / L5_X)
    vector<Logic5> val;
    vector<Logic5> fin_buf;
    vector<int> visit_mark;
    int visit_stamp = 0;
    long backtracks = 0;
    long backtrack_limit = 0;       // 0 = unlimited
    bool use_deadline = false;
    chrono::steady_clock::time_point deadline;
    bool aborted = false;
};
 
 
// Circuit setup
static bool buildPodemCircuit(const Circuit& ckt, PodemCircuit& pc) {
    unordered_map<int, int> idx;
    pc.n = static_cast<int>(ckt.node_ids.size());
    pc.node_id = ckt.node_ids;
    for (int i = 0; i < pc.n; ++i) idx[pc.node_id[i]] = i;
 
    pc.gtype.resize(pc.n);
    pc.fanin.assign(pc.n, {});
    pc.fanout.assign(pc.n, {});
    pc.is_pi.assign(pc.n, 0);
    pc.is_po.assign(pc.n, 0);
 
    for (int i = 0; i < pc.n; ++i) {
        const Node& node = ckt.nodes.at(pc.node_id[i]);
        pc.gtype[i] = static_cast<int>(node.gate_type);
        pc.is_pi[i] = (node.node_type == NodeType::PI);
        for (int in_id : node.fanin_ids) {
            auto it = idx.find(in_id);
            if (it == idx.end()) {
                cerr << "Error: Node " << node.id << " has unknown fanin " << in_id << "\n";
                return false;
            }
            pc.fanin[i].push_back(it->second);
            pc.fanout[it->second].push_back(i);
        }
    }
    for (int id : ckt.pi_ids) pc.pis.push_back(idx.at(id));
    for (int id : ckt.po_ids) {
        pc.pos.push_back(idx.at(id));
        pc.is_po[idx.at(id)] = 1;
    }
 
    // Topological order (Kahn's algorithm)
    vector<int> in_degree(pc.n);
    queue<int> q;
    for (int i = 0; i < pc.n; ++i) {
        in_degree[i] = static_cast<int>(pc.fanin[i].size());
        if (in_degree[i] == 0) q.push(i);
    }
    while (!q.empty()) {
        int u = q.front();
        q.pop();
        pc.topo.push_back(u);
        for (int v : pc.fanout[u]) {
            if (--in_degree[v] == 0) q.push(v);
        }
    }
    if (static_cast<int>(pc.topo.size()) != pc.n) {
        cerr << "Error: Circuit has a cycle or unreachable nodes\n";
        return false;
    }
 
    // Levels, computed here so -df lh works even if LEV was never run
    pc.level.assign(pc.n, 0);
    for (int v : pc.topo) {
        if (pc.fanin[v].empty()) continue;
        int m = 0;
        for (int u : pc.fanin[v]) m = max(m, pc.level[u]);
        pc.level[v] = (pc.gtype[v] == G_BRCH) ? m : m + 1;
    }
    return true;
}
 
// Fill CC0 / CC1 / CO from compute_scoap(), only if a mode uses them
static void loadScoap(const Circuit& ckt, PodemCircuit& pc) {
    pc.cc0.assign(pc.n, 0);
    pc.cc1.assign(pc.n, 0);
    pc.co.assign(pc.n, 0);
    if (pc.df != DfMode::CC && pc.jf == JfMode::BASE) return;
 
    unordered_map<int, int> idx;
    for (int i = 0; i < pc.n; ++i) idx[pc.node_id[i]] = i;
 
    for (const ScoapMetrics& m : compute_scoap(ckt)) {
        auto it = idx.find(m.node_id);
        if (it == idx.end()) continue;
        pc.cc0[it->second] = min(m.cc0, SCOAP_INF);
        pc.cc1[it->second] = min(m.cc1, SCOAP_INF);
        pc.co[it->second]  = min(m.co, SCOAP_INF);
    }
}
 
 
// 5-valued forward simulation from the current PI assignments
static void imply(const PodemCircuit& pc, PodemState& st) {
    for (int v : pc.topo) {
        Logic5 out;
        if (pc.is_pi[v]) {
            out = st.assign[v];
        } else {
            st.fin_buf.clear();
            for (int u : pc.fanin[v]) st.fin_buf.push_back(st.val[u]);
            out = eval_gate_l5(pc.gtype[v], st.fin_buf);
        }
        if (v == st.fault_node) {
            st.site_good = out;
            out = inject_fault_l5(out, st.fault_sa);  // 1 -> D for s-a-0, 0 -> D_BAR for s-a-1
        }
        st.val[v] = out;
    }
}
 
 
// Status checks
static bool faultAtPO(const PodemCircuit& pc, const PodemState& st) {
    for (int p : pc.pos) {
        if (isFaultEffect(st.val[p])) return true;
    }
    return false;
}
 
// D-frontier: gates whose output is still X and that have a D/D_BAR input
static vector<int> getDFrontier(const PodemCircuit& pc, const PodemState& st) {
    vector<int> frontier;
    for (int v = 0; v < pc.n; ++v) {
        if (pc.is_pi[v] || st.val[v] != L5_X) continue;
        for (int u : pc.fanin[v]) {
            if (isFaultEffect(st.val[u])) { frontier.push_back(v); break; }
        }
    }
    return frontier;
}
 
// X-path check: can a fault effect at `start` still reach a PO through
// nodes that are still X? If not, this branch can never succeed.
static bool hasXPath(const PodemCircuit& pc, PodemState& st, int start) {
    st.visit_stamp++;
    vector<int> stack = {start};
    st.visit_mark[start] = st.visit_stamp;
    while (!stack.empty()) {
        int v = stack.back();
        stack.pop_back();
        if (pc.is_po[v]) return true;
        for (int w : pc.fanout[v]) {
            if (st.visit_mark[w] != st.visit_stamp && st.val[w] == L5_X) {
                st.visit_mark[w] = st.visit_stamp;
                stack.push_back(w);
            }
        }
    }
    return false;
}
 
enum class Status { SUCCESS, FAILURE, CONTINUE };
 
static Status checkStatus(const PodemCircuit& pc, PodemState& st, vector<int>& dfrontier) {
    if (faultAtPO(pc, st)) return Status::SUCCESS;
 
    // Good value at the site equals the stuck value: fault can't be activated
    if (goodValue(st.site_good) == st.fault_sa) return Status::FAILURE;
 
    if (st.site_good == L5_X) {
        // Not activated yet: the fault site itself must still see a PO
        return hasXPath(pc, st, st.fault_node) ? Status::CONTINUE : Status::FAILURE;
    }
 
    // Activated: need a D-frontier gate with an X-path to a PO
    dfrontier = getDFrontier(pc, st);
    for (int g : dfrontier) {
        if (hasXPath(pc, st, g)) return Status::CONTINUE;
    }
    return Status::FAILURE;
}
 
 
// -df: order the D-frontier. The search tries gates in this order.
static void orderDFrontier(const PodemCircuit& pc, vector<int>& df) {
    switch (pc.df) {
        case DfMode::BASE:   // node order
            break;
        case DfMode::NL:
            stable_sort(df.begin(), df.end(), [&](int a, int b) { return pc.node_id[a] < pc.node_id[b]; });
            break;
        case DfMode::NH:
            stable_sort(df.begin(), df.end(), [&](int a, int b) { return pc.node_id[a] > pc.node_id[b]; });
            break;
        case DfMode::LH:
            stable_sort(df.begin(), df.end(), [&](int a, int b) { return pc.level[a] > pc.level[b]; });
            break;
        case DfMode::CC:   // std::sort keeps tie order identical to the Phase 3 PODEM command
            sort(df.begin(), df.end(), [&](int a, int b) { return pc.co[a] < pc.co[b]; });
            break;
    }
}
 
// Returns false if no objective can be formed (treated as a dead branch).
static bool objective(const PodemCircuit& pc, const PodemState& st,
                      vector<int>& dfrontier, int& obj_node, int& obj_val) {
    // Activate the fault
    if (st.site_good == L5_X) {
        obj_node = st.fault_node;
        obj_val = 1 - st.fault_sa;
        return true;
    }
 
    // Propagate through the first D-frontier gate (in -df order)
    orderDFrontier(pc, dfrontier);
    for (int g : dfrontier) {
        Logic5 nc = get_non_controlling_value(pc.gtype[g]);
        int want = (nc == L5_ONE) ? 1 : 0;   // XOR/XNOR have none, any known value works
        for (int u : pc.fanin[g]) {
            if (st.val[u] == L5_X) {
                obj_node = u;
                obj_val = want;
                return true;
            }
        }
    }
    return false;
}
 
static int ccOf(const PodemCircuit& pc, int u, int b) { return b ? pc.cc1[u] : pc.cc0[u]; }
 
// Walk from the objective back to an unassigned PI through X nodes.
// Which X input to follow depends on -jf:
//   BASE     first X input in fanin order
//   V0       X input with the lowest controllability for the value it needs
//   CLASSIC  lowest when one controlling input is enough, highest when all
//            inputs must be non-controlling (Phase 3 PODEM command)
static void backtrace(const PodemCircuit& pc, const PodemState& st,
                      int obj_node, int obj_val, int& pi, int& pi_val) {
    int v = obj_node, val = obj_val;
 
    while (!pc.is_pi[v]) {
        int t = pc.gtype[v];
        // atpg_types.h's parity helper doesn't count XNOR, so handle it here
        int inv = get_inversion_parity(t) | (t == G_XNOR ? 1 : 0);
        int core = val ^ inv;
        int next = -1, next_val = core;
 
        if (t == G_XOR || t == G_XNOR) {
            int parity = 0, num_x = 0;
            for (int u : pc.fanin[v]) {
                if (st.val[u] != L5_X) parity ^= goodValue(st.val[u]);
                else ++num_x;
            }
            int forced = core ^ parity;   // value needed if the other X inputs end up 0
            if (pc.jf != JfMode::V0 || num_x == 1) {
                // BASE: first X input; CLASSIC: easiest X input (Phase 3);
                // only one X input: the value is forced
                int best = SCOAP_INF + 1;
                for (int u : pc.fanin[v]) {
                    if (st.val[u] != L5_X) continue;
                    int cost = (pc.jf == JfMode::BASE) ? 0
                             : (pc.jf == JfMode::CLASSIC) ? min(pc.cc0[u], pc.cc1[u])
                             : ccOf(pc, u, forced);
                    if (cost < best) { best = cost; next = u; }
                }
                next_val = forced;
            } else {
                // Several X inputs: the rest can still fix the parity, so pick the
                // (input, value) pair that is easiest to control
                int best = SCOAP_INF + 1;
                for (int u : pc.fanin[v]) {
                    if (st.val[u] != L5_X) continue;
                    for (int b = 0; b < 2; ++b) {
                        if (ccOf(pc, u, b) < best) { best = ccOf(pc, u, b); next = u; next_val = b; }
                    }
                }
            }
        } else if (get_controlling_value(t) != L5_X) {
            int c = (get_controlling_value(t) == L5_ONE) ? 1 : 0;
            bool need_one = (core == c);    // a single controlling input is enough
            bool pick_hardest = (pc.jf == JfMode::CLASSIC && !need_one);
            int best = pick_hardest ? -1 : SCOAP_INF + 1;
            for (int u : pc.fanin[v]) {
                if (st.val[u] != L5_X) continue;
                int cost = (pc.jf == JfMode::BASE) ? 0 : ccOf(pc, u, core);
                if (pick_hardest ? cost > best : cost < best) { best = cost; next = u; }
            }
            next_val = core;                // AND/OR core: input value = output value
        } else {
            // single input
            next = pc.fanin[v][0];
            next_val = core;
        }
 
        // An X gate always has an X input, so next is set; guard anyway
        if (next < 0) next = pc.fanin[v][0];
        v = next;
        val = next_val;
    }
    pi = v;
    pi_val = val;
}
 
// Backtrack / time limits
static bool hitLimit(PodemState& st) {
    if (st.backtrack_limit > 0 && st.backtracks > st.backtrack_limit) st.aborted = true;
    if (st.use_deadline && chrono::steady_clock::now() > st.deadline) st.aborted = true;
    return st.aborted;
}
 
// PODEM decision tree
static bool podemRecursive(const PodemCircuit& pc, PodemState& st) {
    if (st.aborted || hitLimit(st)) return false;
 
    imply(pc, st);
    vector<int> dfrontier;
    Status s = checkStatus(pc, st, dfrontier);
    if (s == Status::SUCCESS) return true;
    if (s == Status::FAILURE) return false;
 
    int obj_node, obj_val;
    if (!objective(pc, st, dfrontier, obj_node, obj_val)) return false;
 
    int pi, pi_val;
    backtrace(pc, st, obj_node, obj_val, pi, pi_val);
 
    // Try the backtraced value, then flip it on failure
    st.assign[pi] = pi_val ? L5_ONE : L5_ZERO;
    if (podemRecursive(pc, st)) return true;
 
    ++st.backtracks;
    if (hitLimit(st)) return false;
 
    st.assign[pi] = pi_val ? L5_ZERO : L5_ONE;
    if (podemRecursive(pc, st)) return true;
 
    st.assign[pi] = L5_X;   // undo: this PI is free again for the caller
    return false;
}
 
 
// Solver entry point for TPG (no file I/O)
AtpgResult run_podem(const Circuit& ckt, int target_node, int fault_val, const TpgOptions& opt) {
    auto t0 = chrono::steady_clock::now();
    AtpgResult res;
    if (ckt.nodes.find(target_node) == ckt.nodes.end() || (fault_val != 0 && fault_val != 1)) {
        cerr << "PODEM: invalid fault " << target_node << "@" << fault_val << "\n";
        return res;
    }
 
    PodemCircuit pc;
    pc.df = opt.df;
    pc.jf = opt.jf;
    if (!buildPodemCircuit(ckt, pc)) return res;
    loadScoap(ckt, pc);
 
    PodemState st;
    for (int i = 0; i < pc.n; ++i) {
        if (pc.node_id[i] == target_node) st.fault_node = i;
    }
    st.fault_sa = fault_val;
    st.assign.assign(pc.n, L5_X);
    st.val.assign(pc.n, L5_X);
    st.visit_mark.assign(pc.n, 0);
    st.backtrack_limit = opt.backtrack_limit;
    if (opt.time_limit_ms > 0) {
        st.use_deadline = true;
        st.deadline = t0 + chrono::microseconds(static_cast<long long>(opt.time_limit_ms * 1000));
    }
 
    res.found = podemRecursive(pc, st);
    res.aborted = !res.found && st.aborted;
    res.backtracks = st.backtracks;
    if (res.found) {
        for (int p : pc.pis) res.pattern.push_back(st.assign[p]);
    }
    res.ms = chrono::duration<double, milli>(chrono::steady_clock::now() - t0).count();
    return res;
}
 
 
// PODEM <node> <fault-value> <output-tp-file>
// Writes one ternary test pattern (0/1/x over all PIs) that detects
// <node> stuck-at <fault-value>, or an empty file if the fault is redundant.
// heuristic = true: Phase 3 behavior (CO-ordered D-frontier, classic backtrace)
// heuristic = false: base mode (node order, first X input)
bool cmdPODEM(const Circuit& ckt, int target_node, int fault_val, const string& output_filename,
              bool heuristic) {
    if (ckt.nodes.empty()) {
        cerr << "Error: No circuit loaded (run READ first)\n";
        return false;
    }
    if (ckt.nodes.find(target_node) == ckt.nodes.end()) {
        cerr << "Error: Node " << target_node << " does not exist\n";
        return false;
    }
    if (fault_val != 0 && fault_val != 1) {
        cerr << "Error: Fault value must be 0 or 1\n";
        return false;
    }
 
    TpgOptions opt;
    opt.df = heuristic ? DfMode::CC : DfMode::BASE;
    opt.jf = heuristic ? JfMode::CLASSIC : JfMode::BASE;
    opt.backtrack_limit = 200000;
 
    AtpgResult res = run_podem(ckt, target_node, fault_val, opt);
    if (res.aborted) {
        cerr << "Warning: PODEM aborted on " << target_node << "@" << fault_val
             << " after " << res.backtracks << " backtracks\n";
    }
 
    // Unassigned PIs stay L5_X (written as x). Redundant / aborted: empty file.
    if (!write_atpg_tp_file(output_filename, ckt.pi_ids, res.pattern, res.found)) {
        cerr << "Error: Failed to write TP file: " << output_filename << "\n";
        return false;
    }
    return true;
}
 