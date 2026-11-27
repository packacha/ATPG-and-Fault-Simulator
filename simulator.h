#ifndef SIMULATOR_H
#define SIMULATOR_H

#include <string>
#include <vector>
#include "circuit.h"


// Logic simulator: computes every gate's value from the primary inputs.
//
// Usage (from LOGICSIM in main.cpp):
//   1. circuit.resetNodeValues();           // optional: clear everything
//   2. set each PI with circuit.setNodeValue(pi_id, 0 / 1 / LOGIC_X);
//   3. LogicSimulator sim(circuit);
//      if (!sim.simulate()) std::cerr << sim.error() << "\n";
//   4. read POs with circuit.getNodeValue(po_id).
class LogicSimulator {
    public:
        explicit LogicSimulator(Circuit& circuit);

        // Evaluates all nodes from level 1 to max_level.
        // All PI values must be 0, 1 or LOGIC_X.
        // Returns false (and sets error()) if the circuit can't be simulated.
        bool simulate();

        // Gives output of specified gate and its inputs (0 / 1 / LOGIC_X)
        // AND/NAND/OR/NOR/XOR/XNOR can have any number of inputs
        // NOT, BUFF and BRCH require exactly one input.
        // Returns -1 for an invalid gate type or input count.
        static int evalGate(GateType type, const std::vector<int>& inputs);
        const std::string& error() const { return error_;}

    private:
        //check if all PI are 0, 1 or x. return False if not.
        bool checkPIs();

        // Clear old results so a second LOGICSIM run starts clean,
        // but keep the PI values the caller just set.
        void clearNonPIValues();

        Circuit& ckt_;
        std::string error_;
};

#endif // SIMULATOR_H