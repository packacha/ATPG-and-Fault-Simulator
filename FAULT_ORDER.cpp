#include "FAULT_ORDER.h"
#include "commands.h"
#include "atpg_types.h"
#include <algorithm>
#include <set>
#include <unordered_map>

namespace {

constexpr int FO_SCOAP_INF = 1000000000;

inline int sat_add_cost(int a, int b) {
    if (a >= FO_SCOAP_INF || b >= FO_SCOAP_INF) return FO_SCOAP_INF;
    return a + b;
}

std::vector<Fault> build_all_faults(const Circuit& ckt) {
    std::vector<Fault> all_faults;
    all_faults.reserve(ckt.node_ids.size() * 2);
    for (int id : ckt.node_ids) {
        all_faults.push_back({id, 0});
        all_faults.push_back({id, 1});
    }
    return all_faults;
}

} // namespace

std::vector<Fault> order_fault_list(const Circuit& ckt, const TpgOptions& opts) {
    std::vector<Fault> all_faults = build_all_faults(ckt);
    const std::string& mode = opts.fl_order;

    // -------------------------------------------------------------------------
    // Baseline ("default"): uniform random fault ordering
    // -------------------------------------------------------------------------
    if (mode.empty() || mode == "default") {
        std::shuffle(all_faults.begin(), all_faults.end(), tpg_rng());
        return all_faults;
    }

    // -------------------------------------------------------------------------
    // Fault Order 1 ("rfl"): Collapsed RFL checkpoint faults first
    // Intuition: PIs and fanout branches dominate/equate to internal faults;
    // targeting RFL faults first drops most non-RFL faults via PFS early.
    // -------------------------------------------------------------------------
    if (mode == "rfl") {
        std::vector<Fault> rfl_faults = computeRFL(ckt);
        std::set<Fault> rfl_set(rfl_faults.begin(), rfl_faults.end());

        std::vector<Fault> non_rfl_faults;
        non_rfl_faults.reserve(all_faults.size());
        for (const Fault& f : all_faults) {
            if (!rfl_set.count(f)) {
                non_rfl_faults.push_back(f);
            }
        }

        // Shuffle within each partition using the seeded RNG for fair comparison
        std::shuffle(rfl_faults.begin(), rfl_faults.end(), tpg_rng());
        std::shuffle(non_rfl_faults.begin(), non_rfl_faults.end(), tpg_rng());

        std::vector<Fault> ordered;
        ordered.reserve(all_faults.size());
        ordered.insert(ordered.end(), rfl_faults.begin(), rfl_faults.end());
        ordered.insert(ordered.end(), non_rfl_faults.begin(), non_rfl_faults.end());
        return ordered;
    }

    // -------------------------------------------------------------------------
    // Fault Order 2a ("scoap_hard" / "scoap_easy"): SCOAP detection difficulty
    // Cost(node@0) = CC1(node) + CO(node); Cost(node@1) = CC0(node) + CO(node)
    // -------------------------------------------------------------------------
    if (mode == "scoap_hard" || mode == "scoap_easy") {
        std::unordered_map<int, ScoapMetrics> scoap_map;
        std::vector<ScoapMetrics> metrics = compute_scoap(ckt);
        scoap_map.reserve(metrics.size());
        for (const ScoapMetrics& m : metrics) {
            scoap_map[m.node_id] = m;
        }

        auto fault_cost = [&](const Fault& f) -> int {
            auto it = scoap_map.find(f.node);
            if (it == scoap_map.end()) return FO_SCOAP_INF;
            int cc = (f.sa == 0) ? it->second.cc1 : it->second.cc0;
            return sat_add_cost(cc, it->second.co);
        };

        // Randomize tie-breaking before stable_sort
        std::shuffle(all_faults.begin(), all_faults.end(), tpg_rng());
        if (mode == "scoap_hard") {
            std::stable_sort(all_faults.begin(), all_faults.end(),
                             [&](const Fault& a, const Fault& b) {
                                 return fault_cost(a) > fault_cost(b);
                             });
        } else {
            std::stable_sort(all_faults.begin(), all_faults.end(),
                             [&](const Fault& a, const Fault& b) {
                                 return fault_cost(a) < fault_cost(b);
                             });
        }
        return all_faults;
    }

    // -------------------------------------------------------------------------
    // Fault Order 2b ("level_high" / "level_low"): Topological level ordering
    // -------------------------------------------------------------------------
    if (mode == "level_high" || mode == "level_low") {
        auto node_level = [&](int id) -> int {
            auto it = ckt.nodes.find(id);
            return (it != ckt.nodes.end()) ? it->second.level : -1;
        };

        std::shuffle(all_faults.begin(), all_faults.end(), tpg_rng());
        if (mode == "level_high") {
            std::stable_sort(all_faults.begin(), all_faults.end(),
                             [&](const Fault& a, const Fault& b) {
                                 return node_level(a.node) > node_level(b.node);
                             });
        } else {
            std::stable_sort(all_faults.begin(), all_faults.end(),
                             [&](const Fault& a, const Fault& b) {
                                 return node_level(a.node) < node_level(b.node);
                             });
        }
        return all_faults;
    }

    // Fallback to baseline shuffle
    std::shuffle(all_faults.begin(), all_faults.end(), tpg_rng());
    return all_faults;
}
