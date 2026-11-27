#include <iostream>
#include <vector>
#include <unordered_map>
#include <algorithm>
#include <iterator>
#include <queue>
#include "commands.h"
#include "circuit.h"
#include "io.h"

using namespace std;

// A fault list is a sorted vector of keys (node * 2 + sa). Sorted vectors make
// union / intersection / difference linear-time, and the key order matches
// Fault::operator< (node first, then sa).
using FaultList = vector<int>;

static int faultKey(int node, int sa) { return node * 2 + sa; }
static Fault keyToFault(int key)      { return Fault{key / 2, key % 2}; }

static FaultList listUnion(const FaultList& a, const FaultList& b) {
    FaultList res;
    res.reserve(a.size() + b.size());
    set_union(a.begin(), a.end(), b.begin(), b.end(), back_inserter(res));
    return res;
}

static FaultList listIntersect(const FaultList& a, const FaultList& b) {
    FaultList res;
    set_intersection(a.begin(), a.end(), b.begin(), b.end(), back_inserter(res));
    return res;
}

static FaultList listMinus(const FaultList& a, const FaultList& b) {
    FaultList res;
    set_difference(a.begin(), a.end(), b.begin(), b.end(), back_inserter(res));
    return res;
}

//keeps elements that only appear once
static FaultList listXor(const FaultList& a, const FaultList& b) { 
    FaultList res;
    set_symmetric_difference(a.begin(), a.end(), b.begin(), b.end(), back_inserter(res));
    return res;
}

// Insert one key into a sorted list, keeping it sorted and unique
static void listInsert(FaultList& list, int key) {
    auto it = lower_bound(list.begin(), list.end(), key);
    if (it == list.end() || *it != key) list.insert(it, key);
}

// Binary gate evaluation
static int evalGateBinary(GateType type, const vector<int>& in_vals) {
    switch (type) {
        case GateType::BRCH:
        case GateType::BUFF:
            return in_vals[0];
        case GateType::NOT:
            return 1 - in_vals[0];
        case GateType::AND: {
            int res = 1;
            for (int v : in_vals) res &= v;
            return res;
        }
        case GateType::NAND: {
            int res = 1;
            for (int v : in_vals) res &= v;
            return 1 - res;
        }
        case GateType::OR: {
            int res = 0;
            for (int v : in_vals) res |= v;
            return res;
        }
        case GateType::NOR: {
            int res = 0;
            for (int v : in_vals) res |= v;
            return 1 - res;
        }
        case GateType::XOR: {
            int res = 0;
            for (int v : in_vals) res ^= v;
            return res;
        }
        case GateType::XNOR: {
            int res = 0;
            for (int v : in_vals) res ^= v;
            return 1 - res;
        }
        default:
            return -1;
    }
}

// Every node comes after all of its fanins
static vector<int> getTopologicalOrder(const Circuit& ckt) {
    unordered_map<int, int> in_degree;
    for (int id : ckt.node_ids) {
        in_degree[id] = static_cast<int>(ckt.nodes.at(id).fanin_ids.size());
    }

    queue<int> q;
    for (int pi_id : ckt.pi_ids) {
        q.push(pi_id);
    }

    vector<int> topo_order;
    topo_order.reserve(ckt.node_ids.size());

    while (!q.empty()) {
        int u = q.front();
        q.pop();
        topo_order.push_back(u);

        for (int v : ckt.nodes.at(u).fanout_ids) {
            auto it = in_degree.find(v);
            if (it != in_degree.end() && --it->second == 0) {
                q.push(v);
            }
        }
    }

    return topo_order;
}

// Fault list at a node's output, from its fanins' good values and fault lists:
static FaultList computeFaultList(const Node& node,
                                  const unordered_map<int, int>& good_vals,
                                  const unordered_map<int, FaultList>& lists) {
    FaultList out;

    switch (node.gate_type) {
        //   BRCH/BUFF/NOT: same list as the input
        case GateType::BRCH:
        case GateType::BUFF:
        case GateType::NOT:
            out = lists.at(node.fanin_ids[0]);
            break;

        //   XOR/XNOR: a fault flips the output iff it flips an odd number of inputs
        case GateType::XOR:
        case GateType::XNOR:
            for (int in_id : node.fanin_ids) {
                out = listXor(out, lists.at(in_id));
            }
            break;
        
        //   AND/NAND/OR/NOR:
        //       no input at the controlling value -> union of all input lists
        //       otherwise -> (intersection of controlling inputs' lists) minus (union of non-controlling inputs' lists)
        case GateType::AND:
        case GateType::NAND:
        case GateType::OR:
        case GateType::NOR: {
            int ctrl = (node.gate_type == GateType::AND || node.gate_type == GateType::NAND) ? 0 : 1;
            bool has_ctrl = false;
            FaultList ctrl_inter;
            FaultList nonctrl_union;

            for (int in_id : node.fanin_ids) {
                const FaultList& in_list = lists.at(in_id);
                if (good_vals.at(in_id) == ctrl) {
                    ctrl_inter = has_ctrl ? listIntersect(ctrl_inter, in_list) : in_list;
                    has_ctrl = true;
                } else {
                    nonctrl_union = listUnion(nonctrl_union, in_list);
                }
            }

            out = has_ctrl ? listMinus(ctrl_inter, nonctrl_union) : nonctrl_union;
            break;
        }

        default:
            break;
    }

    return out;
}

// DFS for one binary test pattern. Detected faults are unioned into (detected).
static bool dfsSingle(const Circuit& ckt, const vector<int>& topo_order,
                      const unordered_map<int, size_t>& pi_col_map,
                      const vector<int>& pat, FaultList& detected) {
    unordered_map<int, int> good_vals;
    unordered_map<int, FaultList> lists;
    good_vals.reserve(topo_order.size());
    lists.reserve(topo_order.size());

    // Evaluate strictly in topological order
    for (int node_id : topo_order) {
        const Node& node = ckt.nodes.at(node_id);
        int val;
        FaultList list;

        if (node.node_type == NodeType::PI) {
            auto it = pi_col_map.find(node_id);
            if (it == pi_col_map.end()) {
                cerr << "Error: PI " << node_id << " is missing from the TP file\n";
                return false;
            }
            val = pat[it->second];
            if (val != 0 && val != 1) {
                cerr << "Error: DFS only accepts binary patterns (found x on PI " << node_id << ")\n";
                return false;
            }
        } else {
            vector<int> in_vals;
            in_vals.reserve(node.fanin_ids.size());
            for (int in_id : node.fanin_ids) {
                in_vals.push_back(good_vals.at(in_id));
            }
            val = evalGateBinary(node.gate_type, in_vals);
            if (val < 0) {
                cerr << "Error: Node " << node_id << " has an unsupported gate type\n";
                return false;
            }
            list = computeFaultList(node, good_vals, lists);
        }

        // Add the node's own fault: stuck at the opposite of its good value
        listInsert(list, faultKey(node_id, 1 - val));

        good_vals[node_id] = val;
        lists[node_id] = move(list);
    }

    // Detected faults = union of the fault lists at the Primary Outputs
    for (int po_id : ckt.po_ids) {
        detected = listUnion(detected, lists.at(po_id));
    }

    return true;
}

// DFS for every pattern; returns the union of detected faults
static bool dfsMulti(const Circuit& ckt, const vector<int>& tp_ids,
                     const vector<vector<int>>& pats, vector<Fault>& detected_faults) {
    const vector<int> topo_order = getTopologicalOrder(ckt);
    if (topo_order.size() != ckt.node_ids.size()) {
        cerr << "Error: Circuit has nodes unreachable from the PIs\n";
        return false;
    }

    unordered_map<int, size_t> pi_col_map;
    for (size_t col = 0; col < tp_ids.size(); ++col) {
        pi_col_map[tp_ids[col]] = col;
    }

    FaultList all_detected;
    for (size_t p = 0; p < pats.size(); ++p) {
        if (pats[p].size() != tp_ids.size()) {
            cerr << "Error: Pattern " << p + 1 << " has " << pats[p].size()
                 << " values, expected " << tp_ids.size() << "\n";
            return false;
        }
        if (!dfsSingle(ckt, topo_order, pi_col_map, pats[p], all_detected)) {
            return false;
        }
    }

    detected_faults.clear();
    detected_faults.reserve(all_detected.size());
    for (int key : all_detected) {
        detected_faults.push_back(keyToFault(key));
    }
    return true;
}

bool cmdDFS(Circuit& ckt, const string& tpFile, const string& outFile) {
    if (ckt.nodes.empty()) {
        cerr << "Error: No circuit loaded (run READ first)\n";
        return false;
    }

    vector<int> tp_ids;
    vector<vector<int>> pats;
    if (!readTP(tpFile, tp_ids, pats)) {
        cerr << "Error: Failed to read TP file: " << tpFile << "\n";
        return false;
    }

    vector<Fault> detected_faults;
    if (!dfsMulti(ckt, tp_ids, pats, detected_faults)) {
        return false;
    }

    if (!writeFL(outFile, detected_faults)) {
        cerr << "Error: Failed to write FL file: " << outFile << "\n";
        return false;
    }

    return true;
}