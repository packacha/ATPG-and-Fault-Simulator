#include "io.h"
#include <cstdio>
#include <cerrno>
#include <fstream>
#include <iostream>
#include <sstream>
#include <sys/stat.h>
#include <sys/types.h>

using namespace std;

static vector<string> split(const string& line) {
    vector<string> out;
    stringstream ss(line);
    for (string t; getline(ss, t, ',');) out.push_back(t);
    return out;
}

bool readTP(const string& file, vector<int>& ids, vector<vector<int>>& pats) {
    ifstream fin(file);
    if (!fin) { cout << "Cannot open " << file << "\n"; return false; }
    ids.clear();
    pats.clear();

    string line;
    getline(fin, line); 
    for (const string& t : split(line)) ids.push_back(stoi(t)); // line = 1,2,3,6,7

    while (getline(fin, line)) {
        if (line.find_first_not_of(" \r") == string::npos) continue;
        vector<int> p;
        for (const string& t : split(line))
            p.push_back(t[0] == 'x' || t[0] == 'X' ? LOGIC_X : stoi(t));
        pats.push_back(p);
    }
    return true;
}

bool writeTP(const string& file, const vector<int>& ids, const vector<vector<int>>& pats) {
    ofstream fout(file);
    for (size_t i = 0; i < ids.size(); ++i)
        fout << (i ? "," : "") << ids[i];
    fout << "\n";
    for (const vector<int>& p : pats) {
        for (size_t i = 0; i < p.size(); ++i)
            fout << (i ? "," : "") << (p[i] == LOGIC_X ? "x" : to_string(p[i]));
        fout << "\n";
    }
    fout.close();
    return !fout.fail();
}

bool readFL(const string& file, vector<Fault>& faults) {
    ifstream fin(file);
    if (!fin) { cout << "Cannot open " << file << "\n"; return false; }
    faults.clear();
    int node, sa;
    for (string line; getline(fin, line);)
        if (sscanf(line.c_str(), "%d@%d", &node, &sa) == 2)
            faults.push_back({node, sa});
    return true;
}

bool writeFL(const string& file, const vector<Fault>& faults) {
    ofstream fout(file);
    for (const Fault& f : faults)
        fout << f.node << "@" << f.sa << "\n";
    fout.close();
    return !fout.fail();
}

static void ensure_parent_dir(const std::string& filename) {
    size_t pos = 0;
    while ((pos = filename.find('/', pos + 1)) != std::string::npos) {
        std::string sub = filename.substr(0, pos);
        if (!sub.empty()) {
            mkdir(sub.c_str(), 0755);
        }
    }
}

bool write_scoap_file(const std::string& filename, const std::vector<ScoapMetrics>& metrics) {
    ensure_parent_dir(filename);
    std::ofstream ofs(filename, std::ios::out | std::ios::trunc);
    if (!ofs.is_open()) {
        return false;
    }
    for (const auto& m : metrics) {
        ofs << m.node_id << "," << m.cc0 << "," << m.cc1 << "," << m.co << "\n";
    }
    ofs.close();
    return true;
}

bool write_atpg_tp_file(
    const std::string& filename,
    const std::vector<int>& pi_node_ids,
    const std::vector<Logic5>& pi_values,
    bool fault_is_testable
) {
    ensure_parent_dir(filename);
    std::ofstream ofs(filename, std::ios::out | std::ios::trunc);
    if (!ofs.is_open()) {
        return false;
    }

    // Spec Sec. 2 & 3: "For redundant faults, an empty tp file should be generated."
    if (!fault_is_testable) {
        ofs.close();
        return true;
    }

    // Line 1: Comma-separated Primary Input node numbers (matches c17_tp_input.txt)
    for (size_t i = 0; i < pi_node_ids.size(); ++i) {
        if (i > 0) ofs << ",";
        ofs << pi_node_ids[i];
    }
    ofs << "\n";

    // Line 2: Comma-separated ternary values ('0', '1', 'x')
    for (size_t i = 0; i < pi_values.size(); ++i) {
        if (i > 0) ofs << ",";
        ofs << l5_to_ternary_char(pi_values[i]);
    }
    ofs << "\n";

    ofs.close();
    return true;
}
