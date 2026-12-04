#include <iostream>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>
#include <algorithm>
#include <map>
#include "circuit.h"
#include "commands.h"
#include "TPG.h"

using namespace std;

static Circuit ckt;
static bool loaded = false;
static string ckt_name;  // file name without directory and .ckt

// Number of arguments each command needs
static const map<string, size_t> arg_count = {
    {"READ", 1}, {"LEV", 1}, {"LOGICSIM", 2}, {"RTPG", 3}, {"RFL", 1}, {"DFS", 2}, {"PFS", 3},
    {"TPFC", 4}, {"SCOAP", 1}, {"DALG", 3}, {"PODEM", 3}};

// LEV: circuit name, counts, then "<node-id> <level>" lines
static void cmdLEV(const string& outFile) {
    int gates = 0;  // POs count; primary inputs and branches do not
    for (int id : ckt.node_ids) {
        GateType t = ckt.nodes.at(id).gate_type;
        if (t != GateType::IPT && t != GateType::BRCH) ++gates;
    }
    ofstream fout(outFile);
    fout << ckt_name << "\n"
         << "#PI: " << ckt.pi_ids.size() << "\n"
         << "#PO: " << ckt.po_ids.size() << "\n"
         << "#Nodes: " << ckt.node_ids.size() << "\n"
         << "#Gates: " << gates << "\n";
    for (int id : ckt.node_ids)
        fout << id << " " << ckt.nodes.at(id).level << "\n";
    if (!fout) cout << "LEV: cannot write " << outFile << "\n";
}

// ./simulator [seed]   (seed for all random choices, default 658)
int main(int argc, char* argv[]) {
    unsigned seed = 658;
    if (argc > 1) {
        try {
            seed = static_cast<unsigned>(stoul(argv[1]));
        } catch (const exception&) {
            cerr << "Usage: ./simulator [seed]\n";
            return 1;
        }
    }
    tpg_seed(seed);

    string line;
    while (cout << "\nCommand>" && getline(cin, line)) {
        istringstream iss(line);
        string cmd;
        if (!(iss >> cmd)) continue;
        transform(cmd.begin(), cmd.end(), cmd.begin(), ::toupper);

        vector<string> a;
        for (string s; iss >> s;) a.push_back(s);
        const vector<string> args = a;  // full token list (TPG)
        a.resize(4);

        if (cmd == "QUIT") break;
        if (cmd == "DLAG") cmd = "DALG";  // spelling used in the Phase 3 spec
        // Phase 4 spec writes "TPFC <tp-fname> <freq> <report>" (3 args) for the pattern-file version
        if (cmd == "TPFC" && args.size() == 3) cmd = "DTPFC";
        auto need = arg_count.find(cmd);
        if (need != arg_count.end() && args.size() < need->second) {
            cout << cmd << " needs " << need->second << " argument(s), see HELP\n";
            continue;
        }
        if (cmd == "HELP") {
            cout << "READ <circuit-file>\n"
                    "PC\n"
                    "LEV <output-file>\n"
                    "LOGICSIM <input-file> <output-file>\n"
                    "RTPG <tp-count> <mode:b|t> <tp-file>\n"
                    "RFL <output-fl-file>\n"
                    "DFS <input-tp-file> <output-fl-file>\n"
                    "PFS <input-tp-file> <input-fl-file> <output-fl-file>\n"
                    "TPFC <tp-count> <freq> <output-tp-file> <report-file>\n"
                    "DTPFC <tp-file> <freq> <report-file>\n"
                    "SCOAP <output-file-name>\n"
                    "DALG <node-number> <fault-value 1/0> <output-file-name>\n"
                    "PODEM <node-number> <fault-value 1/0> <output-file-name>\n"
                    "TPG [options] <DALG|PODEM> <output-tp-file>   (options: see README)\n"
                    "QUIT\n";
            continue;
        }
        if (cmd == "READ") {
            ckt.clear();
            loaded = ckt.readNetlist(a[0]);
            if (loaded) ckt.levelize();
            ckt_name = a[0].substr(a[0].find_last_of("/\\") + 1);
            if (ckt_name.size() >= 4 && ckt_name.substr(ckt_name.size() - 4) == ".ckt")
                ckt_name.resize(ckt_name.size() - 4);
            continue;
        }
        if (!loaded) { cout << "Run READ first\n"; continue; }

        try {
            if (cmd == "PC") {
                ckt.printCircuit();
            } else if (cmd == "LEV") {
                cmdLEV(a[0]);
            } else if (cmd == "LOGICSIM") {
                cmdLogicSim(ckt, a[0], a[1]);
            } else if (cmd == "RTPG") {
                cmdRTPG(ckt, stoi(a[0]), a[1][0], a[2]);
            } else if (cmd == "RFL") {
                cmdRFL(ckt, a[0]);
            } else if (cmd == "DFS") {
                cmdDFS(ckt, a[0], a[1]);
            } else if (cmd == "PFS") {
                cmdPFS(ckt, a[0], a[1], a[2]);
            } else if (cmd == "TPFC") {
                cmdTPFC(ckt, stoi(a[0]), stoi(a[1]), a[2], a[3]);
            } else if (cmd == "DTPFC") {
                if (args.size() != 3 || args[1].find_first_not_of("0123456789") != string::npos || args[1].size() > 9)
                    cout << "Usage: DTPFC <tp-file> <freq> <report-file>\n";
                else
                    cmdDTPFC(ckt, args[0], stoi(args[1]), args[2]);
            } else if (cmd == "SCOAP") {
                cmdSCOAP(ckt, a[0]);
            } else if (cmd == "DALG") {
                cmdDALG(ckt, stoi(a[0]), stoi(a[1]), a[2]);
            } else if (cmd == "PODEM") {
                cmdPODEM(ckt, stoi(a[0]), stoi(a[1]), a[2]);
            } else if (cmd == "TPG") {
                TpgOptions opts;
                if (parseTpgArgs(args, opts)) cmdTPG(ckt, opts);
            } else {
                cout << "Unknown command: " << cmd << "\n";
            }
        } catch (const exception&) {  // e.g. text where a number is expected
            cout << cmd << ": invalid argument, see HELP\n";
        }
    }
    return 0;
}
