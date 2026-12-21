# ATPG & Fault Simulator (C++)

A C++ tool for testing digital circuits. It simulates logic and faults, generates test patterns automatically with the D-algorithm and PODEM, and builds full test sets for the ISCAS-85 benchmark circuits. Built over four phases as a 3-person team project.

*USC EE658 (Diagnosis and Design of Reliable Digital Systems), Fall 2026 · Team: Parker Chang, Yu-Hsuan Chang, Wan-Ying (Kevelyn) Lin*

## What it does

| Command | Function |
|---|---|
| `READ`, `LEV`, `PC` | Parse a `.ckt` netlist and levelize it |
| `LOGICSIM` | Event-driven logic simulation |
| `RFL` | Reduced (checkpoint) fault list: stuck-at faults on PIs and fanout branches |
| `DFS` / `PFS` | Deductive fault simulation, and parallel fault simulation (64 machines per word) |
| `RTPG`, `TPFC`, `DTPFC` | Random pattern generation, and fault coverage of a pattern set |
| `SCOAP` | Controllability and observability measures |
| `DALG` / `PODEM` | Single-fault ATPG: D-algorithm and PODEM, 5-valued logic |
| `TPG` | Full test-set generation: ATPG plus fault dropping, random-pattern pre-phase, and heuristics |

## Results (ISCAS-85, PODEM, seed 658)

**Baseline test generation**

| Circuit | Patterns | Fault coverage | Runtime |
|---|---|---|---|
| c1355 | 113 | 99.70% | 3.0 s |
| c1908 | 175 | 99.71% | 2.2 s |
| c3540 | 330 | 96.38% | 53.8 s |
| c5315 | 777 | 99.42% | 15.9 s |
| c6288 | 159 | 99.46% | 7.2 s |

Coverage was checked independently by re-simulating each pattern file (`DTPFC`), and it matches on every circuit.

**Heuristics (5-circuit totals vs. baseline, same fault coverage)**

| Heuristic | Patterns | Note |
|---|---|---|
| Random patterns first, keep best of 5 (`-rtp v4`) | **−53.0%** (1554 → 731) | biggest overall reduction |
| D-frontier: highest node first (`-df nh`) | −10.6% | c6288: 159 → 39 patterns |
| Justification by lowest SCOAP controllability (`-jf v0`) | −5.5% | PODEM aborts 120 → 109; c1355 aborts halved |
| Checkpoint faults first (`-fl rfl`) | −3.0% | |

**Key finding:** the same SCOAP-guided heuristics that help PODEM hurt the D-algorithm on c6288, a 16×16 multiplier. Its aborts went from 0 to 63–168, because reconvergent fanout breaks SCOAP's assumption that inputs are independent. PODEM decides only on primary inputs, so it isn't affected.

## My contribution

- **Phase 1:** the logic simulation engine (`LOGICSIM`)
- **Phase 2:** the reduced fault list (`RFL`) and deductive fault simulation (`DFS`), plus testing and Valgrind memory checks
- **Phase 3:** PODEM
- **Phase 4:** the D-algorithm and PODEM ATPG engines (`DALG.cpp`, `PODEM.cpp`), the D-frontier ordering heuristics (`-df nl/nh/lh/cc`), and SCOAP-guided justification (`-jf v0`)

Yu-Hsuan Chang built the TPG baseline, DTPFC and the random-pattern variants (`-rtp v1–v4`). Wan-Ying Lin built fault ordering (`-fl`), the DFS vs. PFS comparison, and the test-compaction design.

---

# Phase-4: Test Pattern Generation 

## Description

See the Phase 4 assignment in Brightspace for the specification and due date.
In addition to new functions, your previous functions also must work properly.

## Build & Run
```
mkdir build && cd build
cmake ..
make

./simulator
```

## Simulator Seed
```
./simulator [seed]
```
`seed` (default 658) sets all random choices. To reproduce or compare results, restart `./simulator [seed]` before each `TPG` run.

## TPG
```
TPG [options] <DALG/PODEM> <output-tp-file>
```
Run `./simulator` from `build/` and `READ` a circuit first. Options can be combined in any order. Without options, `TPG` runs the baseline: random fault order, base DALG/PODEM, X filled with 0, and PFS fault dropping. Only patterns that detect new faults are saved.

It prints the number of patterns, FC, remaining/redundant/aborted faults, backtracks, missed targets and runtime. Redundant = no pattern exists; aborted = search limit reached. FC is over all single stuck-at faults, in percent.

Example (baseline, then several options together):
```
READ ../ckts/c17.ckt
TPG PODEM c17_base.tp
TPG -rtp v4 -fl scoap_hard -df cc -jf v0 PODEM c17_all.tp
QUIT
```

### Fault Order, D-Frontier, J-Frontier, Limits and X Filling
| Option | Values (default first) |
|---|---|
| `-fl` fault order | `default`: random<br>`rfl` (Fault Order 1): checkpoint faults (PIs and fanout branches) first, then the rest<br>`scoap_hard` / `scoap_easy` (Fault Order 2a): highest / lowest SCOAP cost first; cost = CC1+CO for s-a-0, CC0+CO for s-a-1<br>`level_high` / `level_low` (Fault Order 2b): highest (near POs) / lowest (near PIs) level first |
| `-df` D-frontier order | `base`: circuit file order<br>`nl` / `nh`: lowest / highest node ID first<br>`lh`: highest level first (near POs)<br>`cc`: lowest SCOAP observability (CO) first |
| `-jf` gate input order (DALG justification, PODEM backtrace) | `base`: fanin order<br>`v0`: lowest SCOAP controllability (CC0/CC1) for the needed value first; for XOR/XNOR, the easiest input and value |
| `-bt <n>` | maximum backtracks per fault (default 10000), 0 = unlimited |
| `-tl <ms>` | time limit per fault (default 0 = unlimited); results depend on machine speed |
| `-xf` X fill | `0`, `1`, or `r` (random) |

Use the same `-bt` and `-xf` in every run of a comparison.

Details of `-fl`:
- Every fault order uses the simulator seed, so the same seed gives the same order.
- `default`: all single stuck-at faults in a uniformly random order.
- `rfl`: the checkpoint group and the remaining group are each shuffled randomly; the checkpoint group goes first.
- `scoap_*` and `level_*`: faults with equal cost / level are ordered randomly.
- Faults detected earlier by PFS (or by `-rtp`) are skipped when their turn comes.

```
TPG -fl rfl PODEM output.tp
TPG -fl level_high PODEM output.tp
TPG -df lh -jf v0 DALG output.tp
TPG -bt 1000 -xf r PODEM output.tp
```

### Random Patterns Before ATPG (`-rtp`)
| Mode | Stops when | Parameters (default) |
|---|---|---|
| `v0` (default) | no random patterns | |
| `v1` | FC reaches the target | `-tfc` (80) |
| `v2` | one pattern improves FC by less than `-dfc` | `-dfc` (0.1; 0.02 recommended) |
| `v3` | average improvement of the last `-k` patterns is less than `-dfc` | `-k` (10), `-dfc` (0.1) |
| `v4` | same as `v3`; each pattern is the best of `-q` random candidates | `-q` (5), `-k` (10), `-dfc` (0.1) |

`-rmax` (1000) limits the number of random rounds. `v4` drops patterns that detect no new fault.
```
TPG -rtp v1 -tfc 80 PODEM output.tp
TPG -rtp v2 -dfc 0.02 PODEM output.tp
TPG -rtp v3 -k 10 -dfc 0.1 PODEM output.tp
TPG -rtp v4 -q 5 -k 10 -dfc 0.1 PODEM output.tp
```

## DTPFC
```
DTPFC <tp-file> <freq> <report-file>
TPFC <tp-file> <freq> <report-file>    # Use only when TPFC runs with 3 parameters
```
Reports the fault coverage of an existing binary pattern file every `freq` patterns and after the last one, one FC value (%) per line. The last line matches the FC printed by `TPG`.
```
READ ../ckts/c17.ckt
TPG PODEM c17_base.tp
DTPFC c17_base.tp 2 c17_report.csv
QUIT
```

## Experiment Scripts
Run from the project root after building (`build/simulator` must exist). Results go to `exp_results/`.
```
./run_fault_order_exp.sh        # -fl default / rfl / scoap_hard / level_high with PODEM on c1355, c1908, c3540, c5315, c6288
python3 run_dfs_pfs_exp.py      # DFS vs PFS runtime and FC for 1 to 2000 random patterns on c1908, c3540, c5315, c6288
```

## Testing
The provided tests below cover the Phase 0-3 commands only; they do not test `TPG` or `DTPFC`.
To check those, run the `DTPFC` example above and compare the last report line with the FC printed by `TPG`.

You can test your code with simple test cases provided for you. 
```
python3 test_main.py --func atpg -alg dalg 
python3 test_main.py --func atpg -alg podem 
python3 test_main.py --func scoap

python3 test_main.py --func rtpg
python3 test_main.py --func rfl
python3 test_main.py --func pfs
python3 test_main.py --func dfs
python3 test_main.py --func logicsim
python3 test_main.py --func all
```

You can modify your test using these arguments: 
```
-tlim : Time-limit set for simulation of each test-case in seconds. 
        Default value is 1 second  
-tb :   Choose the downloadable testbench version. Options are: 
        "EZ" (easy): ckts with <1000 lines, simple simulation setup
        "IM" (intermediate): NA 
        "HD" (hard): NA
-dnC :  If set, the script will neither remove the build directories nor compile/build. 
-dnD :  If set, the script will not download any testbenches 
-dnR :  If set, the script will not remove the results after simulation is concluded. 
```

## Checking Memory Leak Using Valgrind
As you allocate memory dynamically and do not deallocate it correctly, it results in memory leak. This means when the program is finished, there is still some allocated memory in the RAM while it is inaccessible and you cannot free it. To detect this, here's a tool you can use.


First, install [Valgrind](https://valgrind.org/). Here is the script for Ubuntu:
```
sudo apt-get install valgrind
```

To use it, when running program, use this command:
```
valgrind --leak-check=yes ./simulator
```

Here is a quick guide to how to read leak logs:

* if you see something like below in the log, it means that no memory leak has occurred:

    ```
    ==96617== HEAP SUMMARY:
    ==96617==     in use at exit: 0 bytes in 0 blocks
    ==96617==   total heap usage: 552 allocs, 552 frees, 123,266 bytes allocated
    ==96617== 
    ==96617== All heap blocks were freed -- no leaks are possible
    ```
* Otherwise, you will see a summary like this at the end of the log:
    ```
    ==92649== HEAP SUMMARY:
    ==92649==     in use at exit: 2,820 bytes in 70 blocks
    ==92649==   total heap usage: 181 allocs, 111 frees, 108,768 bytes allocated
    ==92649== 
    ==92649== 92 bytes in 1 blocks are definitely lost in loss record 4 of 8
    ==92649==    at 0x4841888: malloc (vg_replace_malloc.c:393)
    ==92649==    by 0x12F042: cread() (readckt.cpp:350)
    ==92649==    by 0x136501: main (main.cpp:21)
    ==92649== 
    ==92649== LEAK SUMMARY:
    ==92649==    definitely lost: 92 bytes in 1 blocks
    ==92649==    indirectly lost: 0 bytes in 0 blocks
    ==92649==      possibly lost: 0 bytes in 0 blocks
    ==92649==    still reachable: 2,728 bytes in 69 blocks
    ==92649==         suppressed: 0 bytes in 0 blocks
    ```
**SUMMARY**: 


`definitely lost`: The allocated memory has no longer a pointer.

`indirectly lost`: The pointer to the place where the variable's pointer was saved, is lost.

`possible lost`: The memory is not freed and Valgrind cannot be sure whether there is a pointer or not.

`still reachable`: Possibly a global variable is not freed but still has a pointer.

`suppressed lost`: You can safely ignore this one.

<br>

[Read more here.](https://web.stanford.edu/class/archive/cs/cs107/cs107.1174/guide_valgrind.html#:~:text=That%20block%20was%20allocated%20by,since%20lost%20track%20of%20it.)
