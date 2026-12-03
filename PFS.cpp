#include <iostream>
#include <vector>
#include <unordered_map>
#include <utility>
#include <queue>
#include "commands.h"
#include "circuit.h"
#include "io.h"

using namespace std;
using BitWord = unsigned long;

static BitWord evalGateParallel(GateType type, const vector<BitWord>& in_vals) {
    switch (type) {
        case GateType::IPT:
            return in_vals.empty() ? 0UL : in_vals[0];
        case GateType::BRCH:
        case GateType::BUFF:
            return in_vals.empty() ? 0UL : in_vals[0];
        case GateType::NOT:
            return in_vals.empty() ? 0UL : ~in_vals[0];
        case GateType::AND: {
            BitWord res = ~0UL;
            for (BitWord v : in_vals) res &= v;
            return res;
        }
        case GateType::NAND: {
            BitWord res = ~0UL;
            for (BitWord v : in_vals) res &= v;
            return ~res;
        }
        case GateType::OR: {
            BitWord res = 0UL;
            for (BitWord v : in_vals) res |= v;
            return res;
        }
        case GateType::NOR: {
            BitWord res = 0UL;
            for (BitWord v : in_vals) res |= v;
            return ~res;
        }
        case GateType::XOR: {
            BitWord res = 0UL;
            for (BitWord v : in_vals) res ^= v;
            return res;
        }
        case GateType::XNOR: {
            BitWord res = 0UL;
            for (BitWord v : in_vals) res ^= v;
            return ~res;
        }
        default:
            return 0UL;
    }
}

static vector<int> getStrictTopologicalOrder(const Circuit& ckt) {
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

        const Node& u_node = ckt.nodes.at(u);
        for (int v : u_node.fanout_ids) {
            auto it = in_degree.find(v);
            if (it != in_degree.end()) {
                it->second--;
                if (it->second == 0) {
                    q.push(v);
                }
            }
        }
    }

    // Fallback safety if disconnected nodes exist
    if (topo_order.size() < ckt.node_ids.size()) {
        for (int id : ckt.node_ids) {
            bool found = false;
            for (int t_id : topo_order) {
                if (t_id == id) { 
                    found = true; 
                    break; 
                }
            }
            if (!found) topo_order.push_back(id);
        }
    }

    return topo_order;
}

// PFS without file I/O: faults of target_faults detected by any pattern
vector<Fault> pfsDetect(const Circuit& ckt, const vector<int>& tp_ids,
                        const vector<vector<int>>& pats, const vector<Fault>& target_faults) {
    const vector<int> topo_order = getStrictTopologicalOrder(ckt);

    const size_t W = sizeof(BitWord) * 8;
    const size_t FAULTS_PER_PASS = W - 1;

    unordered_map<int, size_t> pi_col_map;
    for (size_t col = 0; col < tp_ids.size(); ++col) {
        pi_col_map[tp_ids[col]] = col;
    }

    vector<Fault> detected_faults;
    vector<bool> is_detected(target_faults.size(), false);

    for (const auto& pat : pats) {
        size_t fault_ptr = 0;

        while (fault_ptr < target_faults.size()) {
            vector<size_t> batch_indices;
            while (fault_ptr < target_faults.size() && batch_indices.size() < FAULTS_PER_PASS) {
                if (!is_detected[fault_ptr]) {
                    batch_indices.push_back(fault_ptr);
                }
                fault_ptr++;
            }

            if (batch_indices.empty()) {
                break;
            }

            unordered_map<int, BitWord> bit_vals;

            // Map faults to their target nodes for this pass
            unordered_map<int, vector<pair<size_t, int>>> node_fault_map;
            for (size_t b = 0; b < batch_indices.size(); ++b) {
                size_t bit_pos = b + 1;
                const Fault& f = target_faults[batch_indices[b]];
                node_fault_map[f.node].push_back({bit_pos, f.sa});
            }

            // Evaluate strictly in topological order
            for (int node_id : topo_order) {
                const Node& node = ckt.nodes.at(node_id);
                BitWord val = 0UL;

                if (node.node_type == NodeType::PI) {
                    auto it = pi_col_map.find(node_id);
                    if (it != pi_col_map.end() && it->second < pat.size()) {
                        int logic_val = pat[it->second];
                        val = (logic_val == 1) ? ~0UL : 0UL;
                    }
                } else {
                    vector<BitWord> in_vals;
                    in_vals.reserve(node.fanin_ids.size());
                    for (int in_id : node.fanin_ids) {
                        auto bit_it = bit_vals.find(in_id);
                        in_vals.push_back(bit_it != bit_vals.end() ? bit_it->second : 0UL);
                    }
                    val = evalGateParallel(node.gate_type, in_vals);
                }

                // Inject fault if current node is targeted in this batch
                auto f_it = node_fault_map.find(node_id);
                if (f_it != node_fault_map.end()) {
                    for (const auto& item : f_it->second) {
                        size_t bit = item.first;
                        int sa = item.second;
                        if (sa == 1) {
                            val |= (1UL << bit);
                        } else {
                            val &= ~(1UL << bit);
                        }
                    }
                }

                bit_vals[node_id] = val;
            }

            // Check detection at Primary Outputs
            BitWord detected_mask = 0UL;
            for (int po_id : ckt.po_ids) {
                auto po_it = bit_vals.find(po_id);
                if (po_it == bit_vals.end()) continue;

                BitWord po_val = po_it->second;
                BitWord good_val = (po_val & 1UL) ? ~0UL : 0UL;
                detected_mask |= (po_val ^ good_val);
            }

            // Record newly detected faults and drop them
            for (size_t b = 0; b < batch_indices.size(); ++b) {
                size_t bit_pos = b + 1;
                if (detected_mask & (1UL << bit_pos)) {
                    size_t orig_idx = batch_indices[b];
                    if (!is_detected[orig_idx]) {
                        is_detected[orig_idx] = true;
                        detected_faults.push_back(target_faults[orig_idx]);
                    }
                }
            }
        }
    }

    return detected_faults;
}

bool cmdPFS(Circuit& ckt, const string& tpFile, const string& flFile, const string& outFile) {
    vector<int> tp_ids;
    vector<vector<int>> pats;
    if (!readTP(tpFile, tp_ids, pats)) {
        cerr << "Error: Failed to read TP file: " << tpFile << "\n";
        return false;
    }

    vector<Fault> target_faults;
    if (!readFL(flFile, target_faults)) {
        cerr << "Error: Failed to read FL file: " << flFile << "\n";
        return false;
    }

    vector<Fault> detected_faults = pfsDetect(ckt, tp_ids, pats, target_faults);

    if (!outFile.empty() && !writeFL(outFile, detected_faults)) {
        cerr << "Error: Failed to write FL file: " << outFile << "\n";
        return false;
    }

    return true;
}
