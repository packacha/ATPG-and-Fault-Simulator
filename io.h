#ifndef IO_H
#define IO_H

#include <string>
#include <vector>
#include "atpg_types.h"

const int LOGIC_X = 2;

struct Fault {
    int node;
    int sa;
    bool operator<(const Fault& o) const { return node != o.node ? node < o.node : sa < o.sa; }
    bool operator==(const Fault& o) const { return node == o.node && sa == o.sa; }
};

// tp: ids -> patterns (0/1/x, x = LOGIC_X)
//   1,2,3,6,7    -> ids  = {1,2,3,6,7}
//   0,1,1,0,0    -> pats = {{0,1,1,0,0},
//   1,x,0,1,x                {1,2,0,1,2}}
bool readTP(const std::string& file, std::vector<int>& ids, std::vector<std::vector<int>>& pats);
bool writeTP(const std::string& file, const std::vector<int>& ids,
             const std::vector<std::vector<int>>& pats);

// fl: node@sa
//   22@0         -> faults = {{22,0},
//   23@1                      {23,1}}
bool readFL(const std::string& file, std::vector<Fault>& faults);
bool writeFL(const std::string& file, const std::vector<Fault>& faults);

// Write SCOAP metrics: each line "<node>,<CC0>,<CC1>,<CO>"
bool write_scoap_file(const std::string& filename, const std::vector<ScoapMetrics>& metrics);

// Write a single ternary ATPG test pattern for DALG / PODEM, or an empty file if untestable/redundant
bool write_atpg_tp_file(
    const std::string& filename,
    const std::vector<int>& pi_node_ids,
    const std::vector<Logic5>& pi_values,
    bool fault_is_testable
);

#endif
