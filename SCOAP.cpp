#include "commands.h"
#include "io.h"
#include "atpg_types.h"
#include <algorithm>
#include <limits>
#include <unordered_map>
#include <vector>

namespace {

constexpr int SCOAP_INF = 1000000000;

inline int sat_add(int a, int b) {
    if (a >= SCOAP_INF || b >= SCOAP_INF) return SCOAP_INF;
    return a + b;
}

} // namespace

std::vector<ScoapMetrics> compute_scoap(const Circuit& ckt) {
    std::unordered_map<int, int> cc0;
    std::unordered_map<int, int> cc1;
    std::unordered_map<int, int> co;

    cc0.reserve(ckt.nodes.size());
    cc1.reserve(ckt.nodes.size());
    co.reserve(ckt.nodes.size());

    for (int id : ckt.node_ids) {
        cc0[id] = SCOAP_INF;
        cc1[id] = SCOAP_INF;
        co[id]  = SCOAP_INF;
    }

    // Forward Pass: Controllability (CC0, CC1) in topological level order
    for (int lvl = 0; lvl <= ckt.max_level; ++lvl) {
        if (lvl >= static_cast<int>(ckt.level_nodes.size())) break;

        for (int id : ckt.level_nodes[lvl]) {
            auto it = ckt.nodes.find(id);
            if (it == ckt.nodes.end()) continue;
            const Node& node = it->second;

            if (node.gate_type == GateType::IPT || node.node_type == NodeType::PI || node.fanin_ids.empty()) {
                cc0[id] = 1;
                cc1[id] = 1;
                continue;
            }

            switch (node.gate_type) {
                case GateType::BRCH: {
                    int fin = node.fanin_ids[0];
                    cc0[id] = cc0[fin];
                    cc1[id] = cc1[fin];
                    break;
                }

                case GateType::BUFF: {
                    int fin = node.fanin_ids[0];
                    cc0[id] = sat_add(cc0[fin], 1);
                    cc1[id] = sat_add(cc1[fin], 1);
                    break;
                }

                case GateType::NOT: {
                    int fin = node.fanin_ids[0];
                    cc0[id] = sat_add(cc1[fin], 1);
                    cc1[id] = sat_add(cc0[fin], 1);
                    break;
                }

                case GateType::AND: {
                    int min_c0 = SCOAP_INF;
                    int sum_c1 = 0;
                    for (int fin : node.fanin_ids) {
                        min_c0 = std::min(min_c0, cc0[fin]);
                        sum_c1 = sat_add(sum_c1, cc1[fin]);
                    }
                    cc0[id] = sat_add(min_c0, 1);
                    cc1[id] = sat_add(sum_c1, 1);
                    break;
                }

                case GateType::NAND: {
                    int min_c0 = SCOAP_INF;
                    int sum_c1 = 0;
                    for (int fin : node.fanin_ids) {
                        min_c0 = std::min(min_c0, cc0[fin]);
                        sum_c1 = sat_add(sum_c1, cc1[fin]);
                    }
                    cc0[id] = sat_add(sum_c1, 1);
                    cc1[id] = sat_add(min_c0, 1);
                    break;
                }

                case GateType::OR: {
                    int sum_c0 = 0;
                    int min_c1 = SCOAP_INF;
                    for (int fin : node.fanin_ids) {
                        sum_c0 = sat_add(sum_c0, cc0[fin]);
                        min_c1 = std::min(min_c1, cc1[fin]);
                    }
                    cc0[id] = sat_add(sum_c0, 1);
                    cc1[id] = sat_add(min_c1, 1);
                    break;
                }

                case GateType::NOR: {
                    int sum_c0 = 0;
                    int min_c1 = SCOAP_INF;
                    for (int fin : node.fanin_ids) {
                        sum_c0 = sat_add(sum_c0, cc0[fin]);
                        min_c1 = std::min(min_c1, cc1[fin]);
                    }
                    cc0[id] = sat_add(min_c1, 1);
                    cc1[id] = sat_add(sum_c0, 1);
                    break;
                }

                case GateType::XOR:
                case GateType::XNOR: {
                    int first = node.fanin_ids[0];
                    int cur0 = cc0[first];
                    int cur1 = cc1[first];
                    for (size_t i = 1; i < node.fanin_ids.size(); ++i) {
                        int fin = node.fanin_ids[i];
                        int next0 = std::min(sat_add(cur0, cc0[fin]), sat_add(cur1, cc1[fin]));
                        int next1 = std::min(sat_add(cur0, cc1[fin]), sat_add(cur1, cc0[fin]));
                        cur0 = next0;
                        cur1 = next1;
                    }
                    if (node.gate_type == GateType::XOR) {
                        cc0[id] = sat_add(cur0, 1);
                        cc1[id] = sat_add(cur1, 1);
                    } else {
                        cc0[id] = sat_add(cur1, 1);
                        cc1[id] = sat_add(cur0, 1);
                    }
                    break;
                }

                default:
                    break;
            }
        }
    }

    // Backward Pass: Observability (CO) in reverse topological level order
    for (int po : ckt.po_ids) {
        co[po] = 0;
    }

    auto propagate_node_co = [&](const Node& node) {
        int id = node.id;
        if (node.node_type == NodeType::PO) {
            co[id] = 0;
        }
        if (node.fanin_ids.empty() || co[id] >= SCOAP_INF) return;

        switch (node.gate_type) {
            case GateType::BRCH: {
                int stem = node.fanin_ids[0];
                co[stem] = std::min(co[stem], co[id]);
                break;
            }

            case GateType::BUFF:
            case GateType::NOT: {
                int fin = node.fanin_ids[0];
                co[fin] = std::min(co[fin], sat_add(co[id], 1));
                break;
            }

            case GateType::AND:
            case GateType::NAND: {
                int total_c1 = 0;
                for (int fin : node.fanin_ids) {
                    total_c1 = sat_add(total_c1, cc1[fin]);
                }
                for (int fin : node.fanin_ids) {
                    int other_c1 = total_c1 - cc1[fin];
                    int cand = sat_add(sat_add(co[id], other_c1), 1);
                    co[fin] = std::min(co[fin], cand);
                }
                break;
            }

            case GateType::OR:
            case GateType::NOR: {
                int total_c0 = 0;
                for (int fin : node.fanin_ids) {
                    total_c0 = sat_add(total_c0, cc0[fin]);
                }
                for (int fin : node.fanin_ids) {
                    int other_c0 = total_c0 - cc0[fin];
                    int cand = sat_add(sat_add(co[id], other_c0), 1);
                    co[fin] = std::min(co[fin], cand);
                }
                break;
            }

            case GateType::XOR:
            case GateType::XNOR: {
                int total_min_c = 0;
                for (int fin : node.fanin_ids) {
                    total_min_c = sat_add(total_min_c, std::min(cc0[fin], cc1[fin]));
                }
                for (int fin : node.fanin_ids) {
                    int other_min_c = total_min_c - std::min(cc0[fin], cc1[fin]);
                    int cand = sat_add(sat_add(co[id], other_min_c), 1);
                    co[fin] = std::min(co[fin], cand);
                }
                break;
            }

            default:
                break;
        }
    };

    for (int lvl = ckt.max_level; lvl >= 0; --lvl) {
        if (lvl >= static_cast<int>(ckt.level_nodes.size())) continue;

        // Propagate all fanout branches at this level to their stems first
        for (int id : ckt.level_nodes[lvl]) {
            auto it = ckt.nodes.find(id);
            if (it == ckt.nodes.end()) continue;
            if (it->second.gate_type == GateType::BRCH) {
                propagate_node_co(it->second);
            }
        }

        // Propagate all gates at this level now that stem COs are resolved
        for (int id : ckt.level_nodes[lvl]) {
            auto it = ckt.nodes.find(id);
            if (it == ckt.nodes.end()) continue;
            if (it->second.gate_type != GateType::BRCH) {
                propagate_node_co(it->second);
            }
        }
    }

    std::vector<ScoapMetrics> result;
    result.reserve(ckt.node_ids.size());
    for (int id : ckt.node_ids) {
        result.push_back({id, cc0[id], cc1[id], co[id]});
    }
    return result;
}

bool cmdSCOAP(const Circuit& ckt, const std::string& output_filename) {
    std::vector<ScoapMetrics> metrics = compute_scoap(ckt);
    return write_scoap_file(output_filename, metrics);
}
