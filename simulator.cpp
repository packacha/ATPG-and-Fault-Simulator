#include "simulator.h"
#include "io.h"

LogicSimulator::LogicSimulator(Circuit& circuit) : ckt_(circuit) {}

int LogicSimulator::evalGate(GateType type, const std::vector<int>& inputs){
    if(inputs.empty()) return -1;

    int ones = 0, zeros = 0, xs = 0;
    for (int v : inputs) {
        if (v == 1) ones++;
        else if (v == 0) zeros++;
        else xs++;
    }
    const int n = static_cast<int>(inputs.size());
    const int X = LOGIC_X;

    switch (type) {
        case GateType::AND:  return zeros ? 0 : (xs ? X : 1); // any 0 -> 0
        case GateType::NAND: return zeros ? 1 : (xs ? X : 0);
        case GateType::OR:   return ones ? 1 : (xs ? X : 0);  // any 1 -> 1
        case GateType::NOR:  return ones ? 0 : (xs ? X : 1);
        case GateType::XOR:  return xs ? X : ones % 2;        // any x -> x
        case GateType::XNOR: return xs ? X : 1 - ones % 2;
        case GateType::NOT:  return (n == 1) ? (xs ? X : 1 - inputs[0]) : -1;
        case GateType::BUFF: return (n == 1) ? inputs[0] : -1;
        case GateType::BRCH: return (n == 1) ? inputs[0] : -1;
        case GateType::IPT: return -1;
        default:             return -1;
    }

}

bool LogicSimulator::checkPIs() {
    for (int id : ckt_.pi_ids) {
        int v = ckt_.getNodeValue(id);
        if (v != 0 && v != 1 && v != LOGIC_X) {
            error_ = "Primary input " + std::to_string(id) + " has no value";
            return false;
        }
    }
    return true;
}

void LogicSimulator::clearNonPIValues() {
    for (auto& pair : ckt_.nodes) {
        if (pair.second.gate_type != GateType::IPT) {
            pair.second.value = -1;
        }
    }
}

bool LogicSimulator::simulate() {
    error_.clear();

    if (ckt_.max_level < 0 || ckt_.level_nodes.empty()) {
        error_ = "Circuit has not been levelized";
        return false;
    }
    if (!checkPIs()) return false;

    clearNonPIValues();

    std::vector<int> inputs;
    const int levels = static_cast<int>(ckt_.level_nodes.size());

    //loop each level from 0 to highest (level 0 include PI branches; PIs skipped)
    for (int L = 0; L <= ckt_.max_level && L < levels; ++L) {

        //Loop each node in this level. Skip if node is PI.
        //Pass 0 evaluates gates, pass 1 evaluates branches
        for (int pass = 0; pass < 2; ++pass) {
            for (int id : ckt_.level_nodes[L]) {
                Node& node = ckt_.nodes.at(id);
                if (node.gate_type == GateType::IPT) continue;
                if ((node.gate_type == GateType::BRCH) != (pass == 1)) continue;

                inputs.clear();
                //check if all fanin IDs has valid value
                for (int fid : node.fanin_ids) {
                    int v = ckt_.getNodeValue(fid);
                    if (v != 0 && v != 1 && v != LOGIC_X) {
                        error_ = "Node " + std::to_string(id) +
                                 ": fanin " + std::to_string(fid) +
                                 " has no value (check levelization)";
                        return false;
                    }
                    inputs.push_back(v);
                }

                //assign output value of node
                int out = evalGate(node.gate_type, inputs);
                if (out < 0) {
                    error_ = "Node " + std::to_string(id) +
                             ": invalid gate type or number of inputs";
                    return false;
                }
                node.value = out;
            }
        }
    }
    return true;
}