#include <iostream>
#include <vector>
#include <unordered_map>
#include <queue>
#include <algorithm>
#include "commands.h"
#include "circuit.h"
#include "io.h"
#include "atpg_types.h"
 
using namespace std;
 
// Person A's SCOAP (scoap.cpp)
std::vector<ScoapMetrics> compute_scoap(const Circuit& ckt);
 

static const int SCOAP_INF = 100000000;     // cap on SCOAP values
static const long BACKTRACK_LIMIT = 200000; // give up (aborted) past this
 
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
    vector<int> cc0, cc1, co;    
    bool heur = true;   // false: base mode, no SCOAP ordering (all SCOAP values stay 0)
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
    return true;
}
 
// Fill CC0 / CC1 / CO from Person A's compute_scoap().
static void loadScoap(const Circuit& ckt, PodemCircuit& pc) {
    pc.cc0.assign(pc.n, 0);
    pc.cc1.assign(pc.n, 0);
    pc.co.assign(pc.n, 0);
    if (!pc.heur) return;  // base: equal costs -> backtrace takes the first X input
 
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
 

// Returns false if no objective can be formed (treated as a dead branch).
static bool objective(const PodemCircuit& pc, const PodemState& st,
                      const vector<int>& dfrontier, int& obj_node, int& obj_val) {
    // Activate the fault
    if (st.site_good == L5_X) {
        obj_node = st.fault_node;
        obj_val = 1 - st.fault_sa;
        return true;
    }
 
    // Propagate
    vector<int> order = dfrontier;
    if (pc.heur)  // base: D-frontier in node order
        sort(order.begin(), order.end(), [&](int a, int b) { return pc.co[a] < pc.co[b]; });
 
    for (int g : order) {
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
 
// Walk from the objective back to an unassigned PI through X nodes.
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
            // Easiest X input; set it so the known inputs give the right parity (other X inputs are treated as 0 for now)
            int parity = 0;
            for (int u : pc.fanin[v]) {
                if (st.val[u] != L5_X) parity ^= goodValue(st.val[u]);
            }
            int best = SCOAP_INF + 1;
            for (int u : pc.fanin[v]) {
                if (st.val[u] != L5_X) continue;
                int cost = min(pc.cc0[u], pc.cc1[u]);
                if (cost < best) { best = cost; next = u; }
            }
            next_val = core ^ parity;
        } else if (get_controlling_value(t) != L5_X) {
            int c = (get_controlling_value(t) == L5_ONE) ? 1 : 0;
            bool need_one = (core == c);    // a single controlling input is enough
            int best = need_one ? SCOAP_INF + 1 : -1;
            for (int u : pc.fanin[v]) {
                if (st.val[u] != L5_X) continue;
                int cost = core ? pc.cc1[u] : pc.cc0[u];
                if (need_one ? cost < best : cost > best) { best = cost; next = u; }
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

// PODEM decision tree
static bool podemRecursive(const PodemCircuit& pc, PodemState& st) {
    if (st.aborted) return false;
 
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
 
    if (++st.backtracks > BACKTRACK_LIMIT) {
        st.aborted = true;
        return false;
    }
 
    st.assign[pi] = pi_val ? L5_ZERO : L5_ONE;
    if (podemRecursive(pc, st)) return true;
 
    st.assign[pi] = L5_X;   // undo: this PI is free again for the caller
    return false;
}
 

// PODEM <node> <fault-value> <output-tp-file>
// Writes one ternary test pattern (0/1/x over all PIs) that detects
// <node> stuck-at <fault-value>, or an empty file if the fault is redundant.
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
 
    PodemCircuit pc;
    pc.heur = heuristic;
    if (!buildPodemCircuit(ckt, pc)) return false;
    loadScoap(ckt, pc);
 
    PodemState st;
    for (int i = 0; i < pc.n; ++i) {
        if (pc.node_id[i] == target_node) st.fault_node = i;
    }
    st.fault_sa = fault_val;
    st.assign.assign(pc.n, L5_X);
    st.val.assign(pc.n, L5_X);
    st.visit_mark.assign(pc.n, 0);
 
    bool found = podemRecursive(pc, st);
 
    if (!found && st.aborted) {
        cerr << "Warning: PODEM aborted on " << target_node << "@" << fault_val
             << " after " << BACKTRACK_LIMIT << " backtracks\n";
    }
 
    // Read the test off the PI assignments; unassigned PIs stay L5_X (written as x).
    vector<Logic5> pattern;
    if (found) {
        for (int p : pc.pis) pattern.push_back(st.assign[p]);
    }
 
    if (!write_atpg_tp_file(output_filename, ckt.pi_ids, pattern, found)) {
        cerr << "Error: Failed to write TP file: " << output_filename << "\n";
        return false;
    }
    return true;
}
 