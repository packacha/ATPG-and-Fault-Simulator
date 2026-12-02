// DALG.cpp -- D-Algorithm ATPG
// Usage: DALG <node> <fault-value 0/1> <output-file>
// Each line keeps a (good, faulty) value pair; D = (1,0), D_BAR = (0,1)
// Flow: activate fault -> D-drive -> justification
// Writes PI values (0/1/x) on success, or an empty file if the fault is redundant
//
// Phase 4: heuristics come from TpgOptions (TPG.h)
//   -df base|nl|nh|lh|cc  order in which D-frontier gates are tried
//   -jf base|v0           which X input justifies a gate (v0: lowest SCOAP CC)
//   -bt / -tl             backtrack / time limits per fault
 
#include "commands.h"
#include "io.h"
#include "atpg_types.h"
#include "TPG.h"
 
#include <algorithm>
#include <chrono>
#include <queue>
#include <iostream>
#include <unordered_map>
#include <utility>
#include <vector>
 
namespace {
 
const uint8_t V0 = 0;
const uint8_t V1 = 1;
const uint8_t VX = 2;
 
const int GOOD = 0;
const int FAULT = 1;
 
class DAlgorithm {
public:
    DAlgorithm(const Circuit& ckt, int fault_node, int fault_val, const TpgOptions& opt)
        : ckt_(ckt), sa_(fault_val), df_(opt.df), jf_(opt.jf),
          bt_limit_(opt.backtrack_limit) {
        build();
        fsite_ = idx_.count(fault_node) ? idx_[fault_node] : -1;
        if (opt.time_limit_ms > 0) {
            use_deadline_ = true;
            deadline_ = std::chrono::steady_clock::now() +
                        std::chrono::microseconds(static_cast<long long>(opt.time_limit_ms * 1000));
        }
    }
 
    long backtracks() const { return backtracks_; }
    bool aborted() const { return aborted_; }
 
    bool validFault() const { return fsite_ >= 0 && (sa_ == 0 || sa_ == 1); }
 
    // Runs the D-algorithm, true if a test was found
    bool run() {
        markFaultCone();
        if (df_ == DfMode::CC || jf_ != JfMode::BASE) loadScoap();
 
        // Fault activation: good value = !sa, faulty value = sa
        if (!assign(fsite_, GOOD, static_cast<uint8_t>(1 - sa_))) return false;
        if (!assign(fsite_, FAULT, static_cast<uint8_t>(sa_))) return false;
        return dalg();
    }
 
    // Return PI test values (0/1/x) in pi_ids order
    std::vector<Logic5> piValues() const {
        std::vector<Logic5> out;
        out.reserve(ckt_.pi_ids.size());
        for (int id : ckt_.pi_ids) {
            uint8_t g = val_[GOOD][idx_.at(id)];
            out.push_back(g == V0 ? L5_ZERO : g == V1 ? L5_ONE : L5_X);
        }
        return out;
    }
 
private:
    const Circuit& ckt_;
    int sa_;
    DfMode df_;
    JfMode jf_;
    long bt_limit_;                 // 0 = unlimited
    long backtracks_ = 0;
    bool aborted_ = false;
    bool use_deadline_ = false;
    std::chrono::steady_clock::time_point deadline_;
    int fsite_ = -1;
    int n_ = 0;
 
    std::unordered_map<int, int> idx_;
    std::vector<int> gtype_; // Gate Type
    std::vector<int> level_;
    std::vector<char> is_pi_, is_po_, in_cone_;
    std::vector<std::vector<int>> fin_, fout_;
 
    std::vector<uint8_t> val_[2]; // [GOOD/FAULT][node]
    std::vector<int> trail_; // assigned vars (node*2 + circuit)
    std::vector<int> pending_; // imply queue
 
    bool has_scoap_ = false;
    std::vector<int> cc0_, cc1_, co_;
 
    // ---- setup
    void build() {
        n_ = static_cast<int>(ckt_.node_ids.size());
        for (int i = 0; i < n_; ++i) idx_[ckt_.node_ids[i]] = i;
 
        gtype_.assign(n_, G_IPT);
        level_.assign(n_, 0);
        is_pi_.assign(n_, 0);
        is_po_.assign(n_, 0);
        in_cone_.assign(n_, 0);
        fin_.assign(n_, std::vector<int>());
        fout_.assign(n_, std::vector<int>());
        val_[GOOD].assign(n_, VX);
        val_[FAULT].assign(n_, VX);
 
        for (int i = 0; i < n_; ++i) {
            const Node& nd = ckt_.nodes.at(ckt_.node_ids[i]);
            gtype_[i] = static_cast<int>(nd.gate_type);
            is_pi_[i] = (nd.node_type == NodeType::PI);
            for (int f : nd.fanin_ids) {
                auto it = idx_.find(f);
                if (it != idx_.end()) fin_[i].push_back(it->second);
            }
            for (int f : nd.fanout_ids) {
                auto it = idx_.find(f);
                if (it != idx_.end()) fout_[i].push_back(it->second);
            }
        }
        for (int id : ckt_.po_ids) {
            auto it = idx_.find(id);
            if (it != idx_.end()) is_po_[it->second] = 1;
        }
        computeLevels();
    }
 
    // Levels computed here (branch = stem level, gate = max fanin + 1), so
    // -df lh works even if LEV was never run
    void computeLevels() {
        std::vector<int> deg(n_);
        std::queue<int> q;
        for (int i = 0; i < n_; ++i) {
            deg[i] = static_cast<int>(fin_[i].size());
            if (deg[i] == 0) q.push(i);
        }
        while (!q.empty()) {
            int u = q.front();
            q.pop();
            int m = 0;
            for (int k : fin_[u]) m = std::max(m, level_[k]);
            level_[u] = fin_[u].empty() ? 0 : (gtype_[u] == G_BRCH ? m : m + 1);
            for (int v : fout_[u])
                if (--deg[v] == 0) q.push(v);
        }
    }
 
    // Backtrack / time limits; once hit, every dalg() call returns false
    bool hitLimit() {
        if (bt_limit_ > 0 && backtracks_ > bt_limit_) aborted_ = true;
        if (use_deadline_ && std::chrono::steady_clock::now() > deadline_) aborted_ = true;
        return aborted_;
    }
 
    void markFaultCone() {
        std::vector<int> stack(1, fsite_);
        in_cone_[fsite_] = 1;
        while (!stack.empty()) {
            int n = stack.back();
            stack.pop_back();
            for (int m : fout_[n]) {
                if (!in_cone_[m]) {
                    in_cone_[m] = 1;
                    stack.push_back(m);
                }
            }
        }
    }
 
    // Uses SCOAP if available; otherwise level ordering
    void loadScoap() {
        std::vector<ScoapMetrics> m = compute_scoap(ckt_);
        if (m.empty()) return;
        cc0_.assign(n_, 1);
        cc1_.assign(n_, 1);
        co_.assign(n_, 0);
        int found = 0;
        for (const ScoapMetrics& s : m) {
            auto it = idx_.find(s.node_id);
            if (it == idx_.end()) continue;
            cc0_[it->second] = s.cc0;
            cc1_[it->second] = s.cc1;
            co_[it->second] = s.co;
            ++found;
        }
        has_scoap_ = (found > 0);
    }
 
    // ---- 3-valued gate eval
    static uint8_t inv(uint8_t v) { return v == VX ? VX : static_cast<uint8_t>(1 - v); }
 
    uint8_t evalGate(int n, int c) const {
        const std::vector<int>& in = fin_[n];
        const std::vector<uint8_t>& v = val_[c];
        switch (gtype_[n]) {
            case G_BRCH:
            case G_BUF:
                return in.empty() ? VX : v[in[0]];
            case G_NOT:
                return in.empty() ? VX : inv(v[in[0]]);
            case G_AND:
            case G_NAND: {
                bool anyX = false;
                uint8_t r = V1;
                for (int k : in) {
                    if (v[k] == V0) { r = V0; break; }
                    if (v[k] == VX) anyX = true;
                }
                if (r != V0 && anyX) r = VX;
                return gtype_[n] == G_NAND ? inv(r) : r;
            }
            case G_OR:
            case G_NOR: {
                bool anyX = false;
                uint8_t r = V0;
                for (int k : in) {
                    if (v[k] == V1) { r = V1; break; }
                    if (v[k] == VX) anyX = true;
                }
                if (r != V1 && anyX) r = VX;
                return gtype_[n] == G_NOR ? inv(r) : r;
            }
            case G_XOR:
            case G_XNOR: {
                uint8_t p = 0;
                for (int k : in) {
                    if (v[k] == VX) return VX;
                    p ^= v[k];
                }
                return gtype_[n] == G_XNOR ? inv(p) : p;
            }
            default:
                return VX;
        }
    }
 
    // True if line n's value is not set by its inputs (PI or stuck fault site)
    bool isFreeLine(int n, int c) const {
        return is_pi_[n] || (c == FAULT && n == fsite_);
    }
 
    // ---- assign / undo
    bool assignOne(int n, int c, uint8_t v) {
        uint8_t& cur = val_[c][n];
        if (cur == v) return true;
        if (cur != VX) return false;  // conflict
        cur = v;
        trail_.push_back(n * 2 + c);
        pending_.push_back(n * 2 + c);
        return true;
    }
 
    bool assign(int n, int c, uint8_t v) {
        if (!assignOne(n, c, v)) return false;
        // Outside the fault cone the faulty circuit = good circuit
        if (!in_cone_[n]) return assignOne(n, 1 - c, v);
        return true;
    }
 
    void undo(size_t mark) {
        while (trail_.size() > mark) {
            int var = trail_.back();
            trail_.pop_back();
            val_[var & 1][var >> 1] = VX;
        }
        pending_.clear();
    }
 
    // ---- implication
    // Forward + Backward
    bool checkGate(int n, int c) {
        if (isFreeLine(n, c)) return true;
 
        uint8_t o = evalGate(n, c);
        if (o != VX) return assign(n, c, o);  // Forward
 
        uint8_t out = val_[c][n];
        if (out == VX) return true;
 
        // Backward: output known but not implied by the inputs
        const std::vector<int>& in = fin_[n];
        const std::vector<uint8_t>& v = val_[c];
        int t = gtype_[n];
        switch (t) {
            case G_BRCH:
            case G_BUF:
                return in.empty() || assign(in[0], c, out);
            case G_NOT:
                return in.empty() || assign(in[0], c, inv(out));
            case G_AND:
            case G_NAND:
            case G_OR:
            case G_NOR: {
                uint8_t cv = static_cast<uint8_t>(get_controlling_value(t));
                uint8_t ncv = inv(cv);
                uint8_t core = (t == G_NAND || t == G_NOR) ? inv(out) : out;
                if (core == ncv) {
                    // AND=1 / OR=0: non-controlling
                    for (int k : in)
                        if (v[k] == VX && !assign(k, c, ncv)) return false;
                } else {
                    // AND=0 / OR=1: if only one X input remains it must be controlling
                    int lastX = -1, nX = 0;
                    for (int k : in)
                        if (v[k] == VX) { ++nX; lastX = k; }
                    if (nX == 1) return assign(lastX, c, cv);
                }
                return true;
            }
            case G_XOR:
            case G_XNOR: {
                uint8_t core = (t == G_XNOR) ? inv(out) : out;
                int lastX = -1, nX = 0;
                uint8_t p = 0;
                for (int k : in) {
                    if (v[k] == VX) { ++nX; lastX = k; }
                    else p ^= v[k];
                }
                if (nX == 1) return assign(lastX, c, static_cast<uint8_t>(core ^ p));
                return true;
            }
            default:
                return true;
        }
    }
 
    bool imply_and_check() {
        while (!pending_.empty()) {
            int var = pending_.back();
            pending_.pop_back();
            int n = var >> 1, c = var & 1;
            bool ok = checkGate(n, c);
            for (size_t i = 0; ok && i < fout_[n].size(); ++i)
                ok = checkGate(fout_[n][i], c);
            if (!ok) {
                pending_.clear();
                return false;
            }
        }
        return true;
    }
 
    // ---- frontiers
    bool isError(int n) const {
        uint8_t g = val_[GOOD][n], f = val_[FAULT][n];
        return g != VX && f != VX && g != f;
    }
 
    bool errorAtPO() const {
        for (int i = 0; i < n_; ++i)
            if (is_po_[i] && isError(i)) return true;
        return false;
    }
 
    // Unblocked path from n to a PO?
    bool xPathToPO(int n, std::vector<char>& seen) const {
        if (is_po_[n]) return true;
        seen[n] = 1;
        for (int m : fout_[n]) {
            if (seen[m]) continue;
            bool blocked = val_[GOOD][m] != VX && val_[FAULT][m] != VX &&
                           val_[GOOD][m] == val_[FAULT][m];
            if (!blocked && xPathToPO(m, seen)) return true;
        }
        return false;
    }
 
    // D-frontier
    std::vector<int> dFrontier() const {
        std::vector<int> df;
        for (int n = 0; n < n_; ++n) {
            if (!in_cone_[n] || is_pi_[n]) continue;
            if (val_[GOOD][n] != VX && val_[FAULT][n] != VX) continue;  // decided
            for (int k : fin_[n]) {
                if (isError(k)) {
                    df.push_back(n);
                    break;
                }
            }
        }
        // Prune gates that can no longer reach a PO through open lines
        std::vector<int> keep;
        for (int n : df) {
            std::vector<char> seen(n_, 0);
            if (xPathToPO(n, seen)) keep.push_back(n);
        }
        switch (df_) {
            case DfMode::BASE:  // node order
                break;
            case DfMode::NL:
                std::stable_sort(keep.begin(), keep.end(), [this](int a, int b) {
                    return ckt_.node_ids[a] < ckt_.node_ids[b];
                });
                break;
            case DfMode::NH:
                std::stable_sort(keep.begin(), keep.end(), [this](int a, int b) {
                    return ckt_.node_ids[a] > ckt_.node_ids[b];
                });
                break;
            case DfMode::LH:
                std::stable_sort(keep.begin(), keep.end(),
                                 [this](int a, int b) { return level_[a] > level_[b]; });
                break;
            case DfMode::CC:  // lowest observability (level if SCOAP is missing)
                if (has_scoap_)
                    std::stable_sort(keep.begin(), keep.end(),
                                     [this](int a, int b) { return co_[a] < co_[b]; });
                else
                    std::stable_sort(keep.begin(), keep.end(),
                                     [this](int a, int b) { return level_[a] > level_[b]; });
                break;
        }
        return keep;
    }
 
    // J-frontier
    bool pickJ(int& jn, int& jc) const {
        jn = -1;
        for (int c = 0; c < 2; ++c) {
            for (int n = 0; n < n_; ++n) {
                if (isFreeLine(n, c)) continue;
                if (c == FAULT && !in_cone_[n]) continue;  // same as GOOD
                if (val_[c][n] == VX || evalGate(n, c) != VX) continue;
                // Phase 3 command: justify gates closest to the outputs first.
                // Otherwise: first one found.
                if (jn < 0 || (jf_ == JfMode::CLASSIC && level_[n] > level_[jn])) {
                    jn = n;
                    jc = c;
                }
            }
        }
        return jn >= 0;
    }
 
    int ccOf(int n, uint8_t v) const {
        if (!has_scoap_) return level_[n];
        return v == V0 ? cc0_[n] : cc1_[n];
    }
 
    // D or D_BAR to try first at gate g (X inputs = non-controlling)
    Logic5 preferredError(int g) const {
        int t = gtype_[g];
        Logic5 nc = get_non_controlling_value(t);
        if (nc == L5_X) nc = L5_ZERO;  // XOR/XNOR/BUF/NOT
        std::vector<Logic5> ins;
        for (int k : fin_[g]) {
            uint8_t a = val_[GOOD][k], b = val_[FAULT][k];
            if (a == VX || b == VX) ins.push_back(nc);
            else if (a == b) ins.push_back(a == V1 ? L5_ONE : L5_ZERO);
            else ins.push_back(a == V1 ? L5_D : L5_DBAR);
        }
        Logic5 r = eval_gate_l5(t, ins);
        return r == L5_DBAR ? L5_DBAR : L5_D;
    }
 
    // ---- search
    bool dalg() {
        if (aborted_ || hitLimit()) return false;
        if (!imply_and_check()) return false;
 
        // D-drive: push error toward a PO
        if (!errorAtPO()) {
            std::vector<int> df = dFrontier();
            if (df.empty()) return false;
            for (int g : df) {
                Logic5 first = preferredError(g);
                Logic5 order[2] = {first, first == L5_D ? L5_DBAR : L5_D};
                for (Logic5 e : order) {
                    size_t mark = trail_.size();
                    uint8_t gv = (e == L5_D) ? V1 : V0;
                    if (assign(g, GOOD, gv) && assign(g, FAULT, inv(gv)) && dalg())
                        return true;
                    undo(mark);
                    ++backtracks_;
                }
            }
            return false;
        }
 
        // Line justification
        int j = -1, c = 0;
        if (!pickJ(j, c)) return true;  // done
 
        int t = gtype_[j];
        std::vector<int> xs;
        for (int k : fin_[j])
            if (val_[c][k] == VX) xs.push_back(k);
 
        if (t == G_AND || t == G_NAND || t == G_OR || t == G_NOR) {
            // Try each X input as controlling
            uint8_t cv = static_cast<uint8_t>(get_controlling_value(t));
            if (jf_ != JfMode::BASE)  // -jf v0: lowest controllability first; base: fanin order
                std::stable_sort(xs.begin(), xs.end(), [this, cv](int a, int b) {
                    return ccOf(a, cv) < ccOf(b, cv);
                });
            for (int k : xs) {
                // Already justified by implication
                if (evalGate(j, c) != VX) return dalg();
                if (val_[c][k] != VX) continue;
                size_t mark = trail_.size();
                if (assign(k, c, cv) && dalg()) return true;
                undo(mark);
                ++backtracks_;
                if (aborted_) return false;
                // Failed -> set non-controlling
                if (!assign(k, c, inv(cv)) || !imply_and_check()) return false;
            }
            return false;
        }
 
        // XOR/XNOR: try 0 and 1 on one X input
        // base: first X input, 0 first; classic: first X input, easiest value first;
        // -jf v0: easiest input, easiest value first
        if (xs.empty()) return false;
        int k = xs.front();
        if (jf_ == JfMode::V0)
            for (int x : xs)
                if (std::min(ccOf(x, V0), ccOf(x, V1)) < std::min(ccOf(k, V0), ccOf(k, V1))) k = x;
        uint8_t first = (jf_ == JfMode::BASE || ccOf(k, V0) <= ccOf(k, V1)) ? V0 : V1;
        uint8_t order[2] = {first, inv(first)};
        for (uint8_t v : order) {
            size_t mark = trail_.size();
            if (assign(k, c, v) && dalg()) return true;
            undo(mark);
            ++backtracks_;
        }
        return false;
    }
};
 
}  // namespace
 
// Solver entry point for TPG (no file I/O)
AtpgResult run_dalg(const Circuit& ckt, int target_node, int fault_val, const TpgOptions& opt) {
    auto t0 = std::chrono::steady_clock::now();
    AtpgResult res;
    DAlgorithm dalg(ckt, target_node, fault_val, opt);
    if (!dalg.validFault()) {
        std::cerr << "DALG: invalid fault " << target_node << "@" << fault_val << "\n";
        return res;
    }
    res.found = dalg.run();
    res.aborted = !res.found && dalg.aborted();
    res.backtracks = dalg.backtracks();
    if (res.found) res.pattern = dalg.piValues();
    res.ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    return res;
}
 
// heuristic = true: Phase 3 behavior (CO-ordered D-frontier, level-ordered J-frontier,
// easiest-input justification). heuristic = false: base mode.
bool cmdDALG(const Circuit& ckt, int target_node, int fault_val, const std::string& output_filename,
             bool heuristic) {
    TpgOptions opt;
    opt.df = heuristic ? DfMode::CC : DfMode::BASE;
    opt.jf = heuristic ? JfMode::CLASSIC : JfMode::BASE;
    opt.backtrack_limit = 0;   // Phase 3 DALG command had no limit
 
    if (ckt.nodes.find(target_node) == ckt.nodes.end() || (fault_val != 0 && fault_val != 1)) {
        std::cout << "DALG: invalid fault " << target_node << "@" << fault_val << "\n";
        return write_atpg_tp_file(output_filename, {}, {}, false);
    }
 
    AtpgResult res = run_dalg(ckt, target_node, fault_val, opt);
    if (!res.found) {
        // Redundant -> empty file
        return write_atpg_tp_file(output_filename, {}, {}, false);
    }
    return write_atpg_tp_file(output_filename, ckt.pi_ids, res.pattern, true);
}
 