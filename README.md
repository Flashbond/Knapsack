# Knapsack Solver

A compact C++ implementation for solving the **0/1 Knapsack Problem** using a greedy starting solution, a localized brute-force permutation search, and multi-threaded execution.

The algorithm deliberately avoids searching the complete `2^n` solution space. Instead, it first orders items by **value-to-weight ratio** and constructs a greedy solution. The exhaustive search is then restricted to a configurable window around the point where the greedy solution reaches the capacity limit.

The core idea is:

```text
Sort by value / weight
        │
        ▼
Greedy solution
        │
        ▼
Find the capacity boundary
        │
        ▼
Select a local permutation window
        │
        ▼
Exhaustively search only that window
        │
        ▼
Best local solution
```

This makes it possible to work with datasets containing far more than 63 items while keeping the brute-force search space bounded by `permutLen`.

## Project Structure

```text
.
├── CMakeLists.txt
├── README.md
├── LICENSE
├── .gitignore
├── data.txt
└── src/
    └── main.cpp
    └── data.txt
```

## Input Format

The program reads its input from `data.txt`.

The file must contain **two comma-separated columns without a header**:

```text
weight,value
```

For example:

```text
120,340
80,290
250,600
40,150
175,410
```

Each line represents one item. The first column is the item's weight and the second column is its value.

The file should therefore contain only data rows. A header such as `weight,value` should **not** be included.

The program reads the values as `double`, so fractional weights and values are supported.

## Overview

The algorithm consists of three main stages:

1. Sort all items by their value-to-weight ratio.
2. Build a greedy starting solution.
3. Exhaustively search a limited permutation window around the greedy boundary.

The implementation uses multiple CPU threads to divide the permutation space between workers.

Unlike a conventional brute-force knapsack implementation, the program does **not** represent the complete item set as a single bit mask. The item count can therefore exceed 63.

The `uint64_t` permutation is only used for the **local search window**.

## Greedy Ordering

Every item is initially represented as:

```cpp
struct Item
{
    double weight;
    double value;
    double ratio;
};
```

where `value / weight` is used as the item's value density.

Items are then sorted in descending order:

```cpp
sort(
    data.begin(),
    data.end(),
    [](const Item& a, const Item& b)
    {
        if (a.ratio != b.ratio)
            return a.ratio > b.ratio;

        return a.weight > b.weight;
    }
);
```

This creates a list in which high-value, low-weight items appear first.

The algorithm then walks through the sorted list and takes items until the capacity boundary is reached.

This greedy solution forms the **base layer** of the final search.

## The Permutation Window

A complete brute-force search would require checking:

$$
2^n
$$

possible combinations for `n` items. That quickly becomes impractical.

This implementation instead assumes that the greedy solution is already close to a good solution. The potentially important decisions are concentrated around the point where the greedy solution reaches the capacity limit.

For example:

```text
High value/weight
       │
       ▼
A B C D E F G H I J K L M N O P Q R
                  ▲
                  │
             greedy boundary
```

Rather than permuting all items, the algorithm examines only a local window:

```text
          ┌───────────────┐
A B C D E [F G H I J K L] M N O P Q
          └───────────────┘
             permutation
```

The size of this window is controlled by:

```cpp
constexpr unsigned int permutLen = 32;
```

## Choosing `permutLen`

`permutLen` controls the size of the local brute-force search.

```text
permutLen = 8   →  2^8
permutLen = 16  →  2^16
permutLen = 24  →  2^24
permutLen = 30  →  2^30
permutLen = 32  →  2^32
```

The value can be selected according to the available CPU power.

The implementation supports values from **8 to 63**, with a practical recommended value of **around 30**.

This is a trade-off between the size of the local search space and the quality of the neighborhood being explored. Higher values can potentially examine a larger and more useful region around the greedy boundary, but the number of permutations grows exponentially.

For example:

```text
2^24  ≈ 16.7 million
2^30  ≈ 1.07 billion
2^32  ≈ 4.29 billion
```

Therefore increasing `permutLen` by only a few positions can dramatically increase execution time.

The `63` limit is **not an item-count limit**. It exists because the permutation counter is a `uint64_t` and the implementation uses:

```cpp
(1ULL << permutLen) - 1ULL
```

A 64-bit integer can safely represent permutation masks up to 63 bits in this formulation.

A dataset containing hundreds or thousands of items can still be processed, provided the local permutation window remains within the chosen range.

## Optimized Permutation Extraction

The original implementation used a floating-point expression similar to:

```cpp
int(
    r / (p / pow(2, k))
) % 2;
```

for every item in the permutation window.

This is relatively expensive because it involves floating-point exponentiation, division, conversion, and modulo operations.

The optimized implementation replaces it with direct bit extraction:

```cpp
selected =
    ((r >> (permutLen - k)) & 1ULL) != 0;
```

This keeps the same permutation concept while reducing the operation to integer bit manipulation.

The result is a significantly lighter inner loop.

## Fixed and Variable Portions

Another important optimization is that not every item is recalculated for every permutation.

The items before the permutation window are considered fixed. Their weight and value contribution is calculated once as:

```cpp
fixedWeight
fixedValue
```

Every permutation then only evaluates the items inside the local window.

Conceptually:

```text
Fixed section             Search section
───────────────┬─────────────────────────
               │
               ▼
             window
               │
               ▼
        2^permutLen searches
```

This is especially important when the dataset contains many hundreds of items while the permutation window remains relatively small.

## Multi-Threading

The permutation space is divided between multiple worker threads.

The number of threads defaults to:

```cpp
thread::hardware_concurrency()
```

Each thread searches its own range:

```text
Thread 0 → permutations 0 ... A
Thread 1 → permutations A ... B
Thread 2 → permutations B ... C
...
```

Each thread maintains its own local optimum and only publishes its final result after completing its assigned range.

This avoids frequent synchronization inside the hottest portion of the algorithm.

## Atomic Global Best

The threads use an atomic index to publish which thread currently owns the best result:

```cpp
atomic<unsigned int> bestIndex;
```

The actual `Result` structures remain thread-local until the worker has finished.

This avoids putting a large solution structure behind an atomic synchronization mechanism.

After all threads have joined, the final result is obtained from the winning thread.

## Capacity Check

A candidate solution is accepted only when:

```cpp
totalWeight <= maxWeight
```

and its value is better than the current local optimum:

```cpp
totalValue > local.value
```

The resulting solution therefore always satisfies the requested capacity.

The program also reports the final total weight explicitly so that it is easy to see how much of the capacity was actually used.

## Core Algorithm

Conceptually, the entire process is:

```text
Read items
    │
    ▼
Calculate value / weight
    │
    ▼
Sort descending by ratio
    │
    ▼
Construct greedy solution
    │
    ▼
Locate capacity boundary
    │
    ▼
Create local permutation window
    │
    ▼
Divide 2^permutLen permutations between threads
    │
    ▼
Evaluate each local combination
    │
    ▼
Keep the best feasible solution
    │
    ▼
Reconstruct final item list
```

The important distinction is that this is **not a full brute-force search over the entire dataset**.

It is a brute-force search over a strategically selected neighborhood of a greedy solution.

## Why This Approach?

The implementation is deliberately based on a simple observation:

> The greedy solution is usually already close to a useful solution, and much of the uncertainty is concentrated around the capacity boundary.

Instead of spending computational effort reconsidering every item, the algorithm concentrates the exhaustive search where substitutions are most likely to matter.

This provides a useful middle ground between:

```text
Pure greedy
    │
    └── very fast, but not guaranteed optimal
```

and:

```text
Full brute force
    │
    └── exact, but exponential in the total item count
```

The implementation uses:

```text
Greedy approximation
        +
Localized exhaustive search
        +
Multithreading
```

## Complexity

The total dataset does not directly determine the brute-force search space.

The dominant term is approximately:

$$
O(2^{permutLen} \times permutLen)
$$

for the permutation search, distributed across multiple threads.

For example, with `permutLen = 30`, the search considers approximately:

```text
1,073,741,824
```

permutations.

With `permutLen = 24`, it considers approximately:

```text
16,777,216
```

permutations.

This exponential relationship is the main reason `permutLen` should be chosen according to available CPU performance.

## Example Output

A typical run looks like:

```text
What is your maximum capacity?

Items: 500
Permutation window: 32 items
Window: [236, 268)

Items list:
1250 3480
890 2710
...

Total weight will be: 1506038
Total value will be: 298309
Time elapsed: 2.481 seconds
Item count: 127
```

The final item count refers to the number of items actually selected in the resulting knapsack.

## Exact Capacity

The program reports the total weight explicitly:

```text
Total weight will be: 1506038
```

This makes it immediately visible how much capacity remains unused.

A solution whose total weight is equal to the requested capacity represents a **full-capacity hit**.

This is useful when the goal is not merely to maximize value, but also to determine whether the available capacity can be filled exactly by the selected combination.

## Implementation Notes

The program uses `uint64_t` only for the local permutation counter:

```cpp
using u64 = uint64_t;
```

The number of items itself is not restricted to 63.

The important distinction is:

```text
Number of items
    ≠
Permutation window size
```

A dataset can therefore contain:

```text
100 items
500 items
1000 items
```

while still using, for example:

```cpp
permutLen = 30;
```

Only the local 30-item region is represented by the 64-bit permutation.

## Limitations

- This is not a mathematically guaranteed global optimization method for arbitrary datasets.
- The quality of the result depends on how well the greedy ordering identifies the important neighborhood around the capacity boundary.
- The exhaustive portion remains exponential in `permutLen`.
- `permutLen` is limited to 63 because the permutation space is represented by `uint64_t`.
- Large `permutLen` values can become computationally expensive very quickly.
- Floating-point weights and values introduce the usual precision considerations associated with `double`.
- The algorithm is primarily intended as an exploration of how a greedy solution can be combined with localized brute-force search rather than as a replacement for specialized exact knapsack solvers.

## License

See [LICENSE](LICENSE) for details.
