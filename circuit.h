#ifndef CIRCUIT_H
#define CIRCUIT_H

#include <string>
#include <vector>
#include <unordered_map>
#include <iostream>

// Gate types matching the self format (extending Phase 0)
enum class GateType {
    IPT = 0,    // 0: Input / PI
    BRCH = 1,   // 1: Fanout Branch
    XOR = 2,    // 2: XOR
    OR = 3,     // 3: OR
    NOR = 4,    // 4: NOR
    NOT = 5,    // 5: NOT / Inverter
    NAND = 6,   // 6: NAND
    AND = 7,    // 7: AND
    XNOR = 8,   // 8: XNOR (Added in Phase 1)
    BUFF = 9    // 9: BUFFER (Added in Phase 1)
};

// Node classification
enum class NodeType {
    GATE = 0,
    PI = 1,
    FB = 2,
    PO = 3
};

struct Node {
    int id = -1;              // Unique line number / node ID from netlist
    int index = -1;           // Array/vector index
    NodeType node_type = NodeType::GATE;
    GateType gate_type = GateType::IPT;
    
    int level = -1;           // Computed topological level (-1 if unassigned)
    int value = -1;           // Logic state: -1 (unassigned), 0, 1
    
    std::vector<int> fanin_ids;   // Upstream node IDs (supports >2 inputs)
    std::vector<int> fanout_ids;  // Downstream node IDs
};

class Circuit {
public:
    // Core data structures
    std::unordered_map<int, Node> nodes; // Map from Node ID -> Node object
    std::vector<int> node_ids;           // Preserves order of node IDs
    std::vector<int> pi_ids;             // Node IDs of Primary Inputs
    std::vector<int> po_ids;             // Node IDs of Primary Outputs

    // level_nodes[L] holds all node IDs at level L
    // level_nodes[0] are PIs
    std::vector<std::vector<int>> level_nodes;
    int max_level = -1;

    // Phase 0 / Person 1 methods
    bool readNetlist(const std::string& filename);
    void levelize();
    void printCircuit() const;
    void clear();

    // Helper methods for teammates (Person 2 & 3)
    void resetNodeValues() {
        for (auto& pair : nodes) {
            pair.second.value = -1;
        }
    }

    void setNodeValue(int node_id, int val) {
        if (nodes.find(node_id) != nodes.end()) {
            nodes[node_id].value = val;
        }
    }

    int getNodeValue(int node_id) const {
        auto it = nodes.find(node_id);
        if (it != nodes.end()) {
            return it->second.value;
        }
        return -1;
    }
};

#endif // CIRCUIT_H
