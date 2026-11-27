#include <iostream>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>
#include <algorithm>
#include "circuit.h"
#include "commands.h"
#include "TPG.h"

using namespace std;

static Circuit ckt;
static bool loaded = false;

// ./simulator [seed]   (seed for TPG's random choices, default 658)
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
                    "SCOAP <output-file-name>\n"
                    "DALG <node-number> <fault-value 1/0> <output-file-name>\n"
                    "PODEM <node-number> <fault-value 1/0> <output-file-name>\n"
                    "TPG <DALG|PODEM> <output-tp-file>\n"
                    "QUIT\n";
            continue;
        }
        if (cmd == "READ") {
            ckt.clear();
            loaded = ckt.readNetlist(a[0]);
            if (loaded) ckt.levelize();
            continue;
        }
        if (!loaded) { cout << "Run READ first\n"; continue; }

        if (cmd == "PC") {
            ckt.printCircuit();
        } else if (cmd == "LEV") {
            ofstream fout(a[0]);
            for (int id : ckt.node_ids)
                fout << id << "," << ckt.nodes[id].level << "\n";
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
    }
    return 0;
}
