#include "circuit.h"
#include <fstream>
#include <sstream>
#include <iostream>
#include <queue>
#include <algorithm>
#include <iomanip>

static std::string gateTypeToString(GateType type) {
    switch (type) {
        case GateType::IPT:  return "PI";
        case GateType::BRCH: return "BRANCH";
        case GateType::XOR:  return "XOR";
        case GateType::OR:   return "OR";
        case GateType::NOR:  return "NOR";
        case GateType::NOT:  return "NOT";
        case GateType::NAND: return "NAND";
        case GateType::AND:  return "AND";
        case GateType::XNOR: return "XNOR";
        case GateType::BUFF: return "BUFF";
        default:             return "UNKNOWN";
    }
}

void Circuit::clear() {
    nodes.clear();
    node_ids.clear();
    pi_ids.clear();
    po_ids.clear();
    level_nodes.clear();
    max_level = -1;
}

bool Circuit::readNetlist(const std::string& filename) {
    clear();

    std::ifstream infile(filename);
    if (!infile.is_open()) {
        std::cerr << "Error: Cannot open circuit file: " << filename << "\n";
        return false;
    }

    std::string line;
    while (std::getline(infile, line)) {
        // Skip empty lines or pure whitespace
        if (line.find_first_not_of(" \t\r\n") == std::string::npos) {
            continue;
        }

        std::stringstream ss(line);
        int line_class = -1;
        if (!(ss >> line_class)) {
            continue;
        }

        if (line_class == 0) {
            // Internal Gate: 0 <id> <gate_type> <fanout> <fanin> <in1> <in2> ...
            int id = -1, gtype_raw = -1, fout = 0, fin = 0;
            if (!(ss >> id >> gtype_raw >> fout >> fin)) {
                continue;
            }

            Node& node = nodes[id];
            node.id = id;
            node.node_type = NodeType::GATE;
            node.gate_type = static_cast<GateType>(gtype_raw);
            node.level = -1;
            node.value = -1;

            node.fanin_ids.clear();
            for (int i = 0; i < fin; ++i) {
                int in_id = -1;
                if (ss >> in_id) {
                    node.fanin_ids.push_back(in_id);
                }
            }
            node_ids.push_back(id);

        } else if (line_class == 1) {
            // Primary Input: 1 <id> 0 <fanout> 0
            int id = -1, dummy_gtype = 0, fout = 0, fin = 0;
            if (!(ss >> id >> dummy_gtype >> fout >> fin)) {
                continue;
            }

            Node& node = nodes[id];
            node.id = id;
            node.node_type = NodeType::PI;
            node.gate_type = GateType::IPT;
            node.level = 0;
            node.value = -1;
            node.fanin_ids.clear();

            pi_ids.push_back(id);
            node_ids.push_back(id);

        } else if (line_class == 2) {
            // Fanout Branch: 2 <id> 1 <trunk_id>
            int id = -1, dummy_type = 1, trunk_id = -1;
            if (!(ss >> id >> dummy_type >> trunk_id)) {
                continue;
            }

            Node& node = nodes[id];
            node.id = id;
            node.node_type = NodeType::FB;
            node.gate_type = GateType::BRCH;
            node.level = -1;
            node.value = -1;

            node.fanin_ids.clear();
            node.fanin_ids.push_back(trunk_id);
            node_ids.push_back(id);

        } else if (line_class == 3) {
            // Primary Output: 3 <id> <gate_type> 0 <fanin> <in1> <in2> ...
            int id = -1, gtype_raw = -1, fout = 0, fin = 0;
            if (!(ss >> id >> gtype_raw >> fout >> fin)) {
                continue;
            }

            Node& node = nodes[id];
            node.id = id;
            node.node_type = NodeType::PO;
            node.gate_type = static_cast<GateType>(gtype_raw);
            node.level = -1;
            node.value = -1;

            node.fanin_ids.clear();
            for (int i = 0; i < fin; ++i) {
                int in_id = -1;
                if (ss >> in_id) {
                    node.fanin_ids.push_back(in_id);
                }
            }

            po_ids.push_back(id);
            node_ids.push_back(id);
        }
    }

    // Build downstream fanout connections
    for (int id : node_ids) {
        nodes[id].fanout_ids.clear();
    }

    for (int id : node_ids) {
        for (int in_id : nodes[id].fanin_ids) {
            if (nodes.find(in_id) != nodes.end()) {
                nodes[in_id].fanout_ids.push_back(id);
            }
        }
    }

    return true;
}

void Circuit::levelize() {
    level_nodes.clear();
    max_level = 0;

    std::unordered_map<int, int> unresolved_fanins;
    std::queue<int> q;

    // Reset levels and initialize queue with Primary Inputs
    for (int id : node_ids) {
        Node& n = nodes[id];
        if (n.node_type == NodeType::PI) {
            n.level = 0;
            q.push(id);
        } else {
            n.level = -1;
            unresolved_fanins[id] = static_cast<int>(n.fanin_ids.size());
        }
    }

    while (!q.empty()) {
        int curr_id = q.front();
        q.pop();

        int curr_level = nodes[curr_id].level;
        if (curr_level > max_level) {
            max_level = curr_level;
        }

        for (int downstream_id : nodes[curr_id].fanout_ids) {
            if (unresolved_fanins.find(downstream_id) == unresolved_fanins.end()) {
                continue;
            }

            unresolved_fanins[downstream_id]--;

            if (unresolved_fanins[downstream_id] == 0) {
                Node& child = nodes[downstream_id];
                
                if (child.node_type == NodeType::FB) {
                    // Fanout branches are zero-delay connections: share trunk level
                    int parent_id = child.fanin_ids.front();
                    child.level = nodes[parent_id].level;
                } else {
                    // Logic gates: level = max(fanin levels) + 1
                    int max_in_lvl = 0;
                    for (int in_id : child.fanin_ids) {
                        max_in_lvl = std::max(max_in_lvl, nodes[in_id].level);
                    }
                    child.level = max_in_lvl + 1;
                }

                q.push(downstream_id);
            }
        }
    }

    // Populate level_nodes array
    level_nodes.resize(max_level + 1);
    for (int id : node_ids) {
        int lvl = nodes[id].level;
        if (lvl >= 0 && lvl <= max_level) {
            level_nodes[lvl].push_back(id);
        }
    }
}

void Circuit::printCircuit() const {
    std::cout << "\n================ Circuit Summary ================\n";
    std::cout << "Total Nodes: " << nodes.size() << "\n";
    std::cout << "Primary Inputs (" << pi_ids.size() << "): ";
    for (int id : pi_ids) std::cout << id << " ";
    std::cout << "\nPrimary Outputs (" << po_ids.size() << "): ";
    for (int id : po_ids) std::cout << id << " ";
    std::cout << "\nMax Topological Level: " << max_level << "\n";
    std::cout << "-------------------------------------------------\n";
    std::cout << std::left << std::setw(8) << "ID"
              << std::setw(10) << "Type"
              << std::setw(10) << "Gate"
              << std::setw(8) << "Level"
              << std::setw(16) << "Fan-ins"
              << "Fan-outs\n";
    std::cout << "-------------------------------------------------\n";

    for (int id : node_ids) {
        const Node& n = nodes.at(id);
        std::string ntype_str = (n.node_type == NodeType::PI) ? "PI" :
                                (n.node_type == NodeType::PO) ? "PO" :
                                (n.node_type == NodeType::FB) ? "FB" : "GATE";

        std::string fin_str = "";
        for (size_t i = 0; i < n.fanin_ids.size(); ++i) {
            fin_str += std::to_string(n.fanin_ids[i]) + (i + 1 < n.fanin_ids.size() ? "," : "");
        }
        if (fin_str.empty()) fin_str = "-";

        std::string fout_str = "";
        for (size_t i = 0; i < n.fanout_ids.size(); ++i) {
            fout_str += std::to_string(n.fanout_ids[i]) + (i + 1 < n.fanout_ids.size() ? "," : "");
        }
        if (fout_str.empty()) fout_str = "-";

        std::cout << std::left << std::setw(8) << n.id
                  << std::setw(10) << ntype_str
                  << std::setw(10) << gateTypeToString(n.gate_type)
                  << std::setw(8) << n.level
                  << std::setw(16) << fin_str
                  << fout_str << "\n";
    }
    std::cout << "=================================================\n\n";
}
