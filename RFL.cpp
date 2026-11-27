#include <iostream>
#include "commands.h"
#include "io.h"
#include <algorithm>
#include <iostream>
using namespace std;

// TODO (B)

std::vector<Fault> computeRFL(const Circuit& ckt) {
    std::vector<Fault> faults;
    for (int id : ckt.node_ids) {
        const Node& n = ckt.nodes.at(id);
        //keeps primary inputs and fanout branches
        if (n.node_type == NodeType::PI || n.node_type == NodeType::FB) {
            faults.push_back({id, 0});
            faults.push_back({id, 1});
        }
    }
    std::sort(faults.begin(), faults.end());
    return faults;
}

bool cmdRFL(Circuit& ckt, const string& outFile) {
        if (ckt.nodes.empty()) {
        std::cerr << "RFL: no circuit loaded (run READ first)\n";
        return false;
    }
    if (!writeFL(outFile, computeRFL(ckt))) {
        std::cerr << "RFL: cannot write " << outFile << "\n";
        return false;
    }
    return true;

}
