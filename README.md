# Phase 5 — HFT Order Book Implementation & Performance Optimization

## Overview

A high-performance, two-sided limit order book designed to process millions of
orders per second with sub-microsecond per-operation latency.  Two
implementations are provided and compared side-by-side:

| Variant | Key features |
|---------|--------------|
| **Basic** `OrderBook` | `std::map` + `std::unordered_map`, standard `std::hash` |
| **Optimised** `OptimizedOrderBook` | FNV-1a hash, memory pool slab, atomic counter, loop-unrolled batch API |

---

## Project Structure

```
Phase-5-HFT-OB-Implementation-and-Performance-Optimization/
├── CMakeLists.txt
├── PerformanceReport.md          ← analysis report (fill tables after benchmarking)
├── include/
│   ├── Order.hpp                 ← Order + Trade structs
│   ├── OrderBook.hpp             ← basic order book declaration
│   ├── OptimizedOrderBook.hpp    ← optimised order book declaration
│   ├── MemoryPool.hpp            ← fixed-capacity slab allocator
│   └── Benchmark.hpp            ← Timer + BenchResult helpers
├── src/
│   ├── OrderBook.cpp             ← basic order book implementation
│   ├── OptimizedOrderBook.cpp    ← optimised implementation
│   ├── Benchmark.cpp             ← multi-scale benchmark (hft_benchmark)
│   └── main.cpp                 ← interactive demo (hft_main)
├── test/
│   ├── test_orderbook.cpp        ← 30 unit tests (hft_tests)
│   └── stress_test.cpp          ← 5-phase stress test (hft_stress)
├── scripts/
│   └── plot_performance.py      ← matplotlib chart from benchmark CSV
└── results/                     ← auto-created; holds benchmark.csv + performance.png
```

---

## Build & Run

### Requirements

- C++20 compiler (GCC ≥ 11 or Clang ≥ 13)
- CMake ≥ 3.16
- Python 3 with `matplotlib`, `pandas`, `numpy` (chart only)

### Build (Release — full optimisations)

```bash
cd Phase-5-HFT-OB-Implementation-and-Performance-Optimization
mkdir build && cd build
cmake .. -DCMAKE_BUILD_TYPE=Release
make -j$(nproc)
```

### Build (Debug — AddressSanitizer + UBSan)

```bash
cmake .. -DCMAKE_BUILD_TYPE=Debug
make -j$(nproc)
```

### Run demo

```bash
./hft_main
```

### Run unit tests

```bash
./hft_tests
```

### Run stress tests

```bash
./hft_stress
```

### Run full benchmark + generate chart

```bash
./hft_benchmark                        # writes results/benchmark.csv
python3 ../scripts/plot_performance.py # writes results/performance.png
```

---

## Design Decisions

### Data structures (Basic)

```
bids  : map<double, unordered_map<string, Order>, greater<double>>
asks  : map<double, unordered_map<string, Order>>
lookup: unordered_map<string, Order*>
```

- `std::map` gives O(log P) sorted price-level access; iterating from
  `begin()` always yields the best bid or ask.
- The inner `unordered_map` gives O(1) order access within a price level.
- The flat `lookup_` table enables O(1) retrieval by ID without touching the
  price-level maps.

### Optimisations (Optimised)

1. **FNV-1a hash** — branch-free 64-bit multiply-xor; 2–4× faster than SipHash
   for short "ORD…" strings.
2. **MemoryPool slab** — pre-reserves `capacity` `Order` objects in one
   contiguous block at construction; `emplace()` is a pointer bump + possible
   free-list pop, never a `malloc`.
3. **`std::atomic<int>` counter** — `fetch_add(1, relaxed)` is a single CPU
   instruction; no mutex, no cache-line ping-pong.
4. **2-wide loop unrolling** (`processOrderBatch`) — two independent call
   streams per iteration; the out-of-order core can overlap them at no extra
   programmer cost.
5. **`[[likely]]`/`[[unlikely]]`** — guides branch predictor on the fast
   (new-order) vs. slow (duplicate-ID) path.

### Matching engine

Price-time priority:

- Buy order → crosses against the **lowest asks** first.
- Sell order → crosses against the **highest bids** first.
- Partial fills leave a residual resting order.
- Empty price levels are pruned immediately to keep map iteration fast.

---

## Performance Summary

See [PerformanceReport.md](PerformanceReport.md) for the full analysis.  
After running `hft_benchmark`, fill in the execution-time tables and the chart
is generated automatically.

---

## Testing

### Unit tests (30 cases)

| Category | Count |
|----------|-------|
| Add (both books) | 5 |
| Modify | 4 |
| Delete | 5 |
| Best bid / ask / spread | 5 |
| Matching (full, partial, no-cross, sweep) | 4 |
| OptimisedOrderBook extras | 7 |

### Stress tests (5 phases)

| Phase | Scale |
|-------|-------|
| Heavy insert | 500 000 orders |
| Mixed workload (add/modify/delete) | 200 000 operations |
| Churn (add → delete) | 100 000 pairs |
| Matching storm (crossing orders) | 100 000 orders |
| Optimised scalability | 1 000 000 orders |
