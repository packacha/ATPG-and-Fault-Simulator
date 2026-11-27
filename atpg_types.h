#ifndef ATPG_TYPES_H
#define ATPG_TYPES_H

#include <vector>
#include <string>
#include <cstdint>
#include <stdexcept>

// 5-Valued Logic Encoding for D-Algorithm (DALG) and PODEM
// D     represents 1 in good circuit, 0 in faulty circuit (1/0) -> activates s-a-0
// D_BAR represents 0 in good circuit, 1 in faulty circuit (0/1) -> activates s-a-1
enum Logic5 : uint8_t {
    L5_ZERO = 0,
    L5_ONE  = 1,
    L5_X    = 2,
    L5_D    = 3,
    L5_DBAR = 4
};

// SCOAP metrics per node: Combinational 0-Controllability, 1-Controllability, Observability
struct ScoapMetrics {
    int node_id;
    int cc0;
    int cc1;
    int co;
};

// Standard EE658 Gate Type Constants (matches readckt / circuit.h e_gtype)
enum AtpgGateType : int {
    G_IPT  = 0,
    G_BRCH = 1,
    G_XOR  = 2,
    G_OR   = 3,
    G_NOR  = 4,
    G_NOT  = 5,
    G_NAND = 6,
    G_AND  = 7,
    G_XNOR = 8,
    G_BUF  = 9
};

// Invert a 5-valued logic signal
inline Logic5 l5_not(Logic5 v) {
    switch (v) {
        case L5_ZERO: return L5_ONE;
        case L5_ONE:  return L5_ZERO;
        case L5_D:    return L5_DBAR;
        case L5_DBAR: return L5_D;
        default:      return L5_X;
    }
}

// 2-input 5-valued AND
inline Logic5 l5_and2(Logic5 a, Logic5 b) {
    if (a == L5_ZERO || b == L5_ZERO) return L5_ZERO;
    if (a == L5_ONE) return b;
    if (b == L5_ONE) return a;
    if (a == b) return a; // (D, D) -> D; (DBAR, DBAR) -> DBAR; (X, X) -> X
    if ((a == L5_D && b == L5_DBAR) || (a == L5_DBAR && b == L5_D)) return L5_ZERO;
    return L5_X;
}

// 2-input 5-valued OR
inline Logic5 l5_or2(Logic5 a, Logic5 b) {
    if (a == L5_ONE || b == L5_ONE) return L5_ONE;
    if (a == L5_ZERO) return b;
    if (b == L5_ZERO) return a;
    if (a == b) return a; // (D, D) -> D; (DBAR, DBAR) -> DBAR; (X, X) -> X
    if ((a == L5_D && b == L5_DBAR) || (a == L5_DBAR && b == L5_D)) return L5_ONE;
    return L5_X;
}

// 2-input 5-valued XOR
inline Logic5 l5_xor2(Logic5 a, Logic5 b) {
    if (a == L5_X || b == L5_X) return L5_X;
    if (a == L5_ZERO) return b;
    if (a == L5_ONE)  return l5_not(b);
    if (b == L5_ZERO) return a;
    if (b == L5_ONE)  return l5_not(a);
    if (a == b)       return L5_ZERO; // D ^ D = 0, DBAR ^ DBAR = 0
    return L5_ONE;                    // D ^ DBAR = 1
}

// Evaluate any multi-input gate in 5-valued logic
inline Logic5 eval_gate_l5(int gtype, const std::vector<Logic5>& fin_vals) {
    if (fin_vals.empty()) return L5_X;

    switch (gtype) {
        case G_IPT:
        case G_BRCH:
        case G_BUF:
            return fin_vals[0];

        case G_NOT:
            return l5_not(fin_vals[0]);

        case G_AND: {
            Logic5 acc = fin_vals[0];
            for (size_t i = 1; i < fin_vals.size(); ++i) {
                acc = l5_and2(acc, fin_vals[i]);
            }
            return acc;
        }

        case G_NAND: {
            Logic5 acc = fin_vals[0];
            for (size_t i = 1; i < fin_vals.size(); ++i) {
                acc = l5_and2(acc, fin_vals[i]);
            }
            return l5_not(acc);
        }

        case G_OR: {
            Logic5 acc = fin_vals[0];
            for (size_t i = 1; i < fin_vals.size(); ++i) {
                acc = l5_or2(acc, fin_vals[i]);
            }
            return acc;
        }

        case G_NOR: {
            Logic5 acc = fin_vals[0];
            for (size_t i = 1; i < fin_vals.size(); ++i) {
                acc = l5_or2(acc, fin_vals[i]);
            }
            return l5_not(acc);
        }

        case G_XOR: {
            Logic5 acc = fin_vals[0];
            for (size_t i = 1; i < fin_vals.size(); ++i) {
                acc = l5_xor2(acc, fin_vals[i]);
            }
            return acc;
        }

        case G_XNOR: {
            Logic5 acc = fin_vals[0];
            for (size_t i = 1; i < fin_vals.size(); ++i) {
                acc = l5_xor2(acc, fin_vals[i]);
            }
            return l5_not(acc);
        }

        default:
            return L5_X;
    }
}

// Inject fault on a line: if good_val conflicts with stuck-at-fault, produce D or DBAR
inline Logic5 inject_fault_l5(Logic5 good_val, int fault_val) {
    if (fault_val == 0) {
        // Stuck-at-0: good=1 -> D, good=0 -> 0
        if (good_val == L5_ONE)  return L5_D;
        if (good_val == L5_ZERO) return L5_ZERO;
        if (good_val == L5_D)    return L5_D;
        if (good_val == L5_DBAR) return L5_ZERO;
        return L5_X;
    } else {
        // Stuck-at-1: good=0 -> DBAR, good=1 -> 1
        if (good_val == L5_ZERO) return L5_DBAR;
        if (good_val == L5_ONE)  return L5_ONE;
        if (good_val == L5_DBAR) return L5_DBAR;
        if (good_val == L5_D)    return L5_ONE;
        return L5_X;
    }
}

// Convert 5-valued logic at a Primary Input into ternary char ('0', '1', 'x') for output files
inline char l5_to_ternary_char(Logic5 v) {
    switch (v) {
        case L5_ZERO:
        case L5_DBAR: // At a PI/good circuit, DBAR has good-circuit value 0
            return '0';
        case L5_ONE:
        case L5_D:    // At a PI/good circuit, D has good-circuit value 1
            return '1';
        default:
            return 'x';
    }
}

// Helper for PODEM / D-Algorithm: Controlling value of a gate (returns L5_X if none)
inline Logic5 get_controlling_value(int gtype) {
    switch (gtype) {
        case G_AND:
        case G_NAND:
            return L5_ZERO;
        case G_OR:
        case G_NOR:
            return L5_ONE;
        default:
            return L5_X;
    }
}

// Helper for PODEM / D-Algorithm: Non-controlling value of a gate (returns L5_X if none)
inline Logic5 get_non_controlling_value(int gtype) {
    switch (gtype) {
        case G_AND:
        case G_NAND:
            return L5_ONE;
        case G_OR:
        case G_NOR:
            return L5_ZERO;
        default:
            return L5_X;
    }
}

// Helper for PODEM backtrace: Inversion parity of a gate (1 if inverting, 0 otherwise)
inline int get_inversion_parity(int gtype) {
    switch (gtype) {
        case G_NAND:
        case G_NOR:
        case G_NOT:
            return 1;
        default:
            return 0;
    }
}

#endif // ATPG_TYPES_H
