# Sensirion's gas index algorithm

`sensirion_gas_index_algorithm.c` and `.h` as Sensirion publishes them, version 3.2.2 of
https://github.com/Sensirion/gas-index-algorithm, unchanged, under their BSD 3-Clause licence (`LICENSE`). They turn the
raw signal of the SGP40 into the VOC index. `src/air.cpp` uses them.
