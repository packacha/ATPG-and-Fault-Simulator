cmake_minimum_required(VERSION 3.10)
project(Phase4)
set(CMAKE_CXX_FLAGS "-std=c++11 -O2")

# Here, create an executable file named 'simulator'
add_executable(simulator
    main.cpp
    circuit.cpp
    simulator.cpp
    io.cpp
    LOGICSIM.cpp
    RTPG.cpp
    RFL.cpp
    DFS.cpp
    PFS.cpp
    TPFC.cpp
    DTPFC.cpp
    SCOAP.cpp
    DALG.cpp
    PODEM.cpp
    FAULT_ORDER.cpp
    RTP.cpp
    TPG.cpp
)
