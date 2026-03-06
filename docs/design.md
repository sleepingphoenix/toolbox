# DAT-AC Design Document

## 1. Overview

DAT-AC is a multi-pattern string matching engine that fuses two classic data structures:

1. **Double-Array Trie (DAT)** — a compact, cache-friendly representation of a trie using two parallel integer arrays.
2. **Aho-Corasick (AC) Automaton** — augments the trie with failure links and output links to achieve linear-time multi-pattern matching.

The result is an automaton that can find all occurrences of a set of patterns in a text in **O(n + z)** time, where *n* is the text length and *z* is the number of matches.

---

## 2. Data Structures

### 2.1 Double-Array Trie

A standard trie maps `(state, character) → child_state`. Naively this costs O(|states| × |alphabet|) memory. The Double-Array Trie compresses this to two integer arrays:

```
base[s] — base offset for state s
check[t] — parent verification for position t
```

A transition from state `s` on character `c` succeeds if and only if:

```
t = base[s] + c
check[t] == s
```

This representation is extremely compact — only positions that correspond to actual trie edges consume space. Unused positions have `check[t] = -1` (empty).

**Construction**: We build a temporary trie in memory (using `std::array<int32_t, 256>` children per node), then convert it to the double-array form via BFS. For each trie node, we find a `base` value such that `check[base + c]` is empty for every child character `c`. A `next_check_pos_` cursor avoids rescanning from position 0 each time.

### 2.2 Aho-Corasick Failure Links

After building the DAT, we compute AC failure links using BFS from the root's children:

```
fail[s] — on mismatch at state s, fall back to fail[s]
```

For each state `v` reached by going from parent `u` on character `c`:

```
fail[v] = goto(fail[u], c)
```

where `goto(s, c)` follows failure links until a valid transition on `c` is found, or returns the root.

### 2.3 Output

Each state may be the endpoint of one or more patterns. We also inherit outputs from the failure chain:

```
output[v] = direct_patterns[v] ∪ output[fail[v]]
```

This is merged during failure link construction. The final output is flattened into a pool for cache efficiency:

```
out_begin[s] — start index in out_pool
out_count[s] — number of pattern IDs
out_pool[]   — flat array of pattern IDs
```

### 2.4 Precomputed Goto Table (SPEED mode)

In SPEED mode, we precompute a full `goto_table[s * 256 + c]` array. This eliminates the failure-link loop during search, reducing each character to a single array lookup. The table is built in BFS order:

```
goto_table[root * 256 + c] = base[root] + c  if valid, else root
goto_table[s * 256 + c]    = base[s] + c     if valid, else goto_table[fail[s] * 256 + c]
```

**Trade-off**: This uses `|states| × 256 × 4` bytes (≈1 KB per state). For a 10,000-state automaton, that is ~10 MB — usually acceptable. For 50K+ states, the table exceeds typical L2 cache sizes and COMPACT mode may be faster.

---

## 3. Construction Pipeline

```
Input patterns
      │
      ▼
┌──────────────┐
│ Phase 1:     │  Build temporary in-memory trie
│ Trie Build   │  O(Σ|pattern_i|)
└──────┬───────┘
       │
       ▼
┌──────────────┐
│ Phase 2:     │  Convert trie → DAT via BFS
│ DAT Convert  │  find_base() for each node
└──────┬───────┘
       │
       ▼
┌──────────────┐
│ Phase 3:     │  Compute fail[] via BFS
│ Failure Links│  Merge output chains
└──────┬───────┘
       │
       ▼
┌──────────────┐
│ Phase 4:     │  Flatten per-state output into pool
│ Output Pool  │  (cache-friendly flat array)
└──────┬───────┘
       │
       ▼ (SPEED mode only)
┌──────────────┐
│ Phase 5:     │  Precompute goto_table[]
│ Goto Table   │  O(|states| × 256)
└──────────────┘
```

### Complexity

| Phase | Time | Space |
|---|---|---|
| Trie build | O(M) | O(M) temporary |
| DAT convert | O(M × α) amortised* | O(S) |
| Failure links | O(S × 256) | O(S) |
| Output flatten | O(S + Z_pool) | O(Z_pool) |
| Goto table | O(S × 256) | O(S × 256) |

Where M = total pattern length, S = number of states, α = cost of find_base (amortised small).

---

## 4. Search Algorithm

### SPEED Mode

```
state ← root
for each byte c in text:
    state ← goto_table[state * 256 + c]
    if out_count[state] > 0:
        report all matches at this state
```

One array lookup + one branch per byte. Extremely branch-predictor friendly.

### COMPACT Mode

```
state ← root
for each byte c in text:
    while state ≠ root and no transition on c:
        state ← fail[state]
    if transition on c exists:
        state ← base[state] + c
    if out_count[state] > 0:
        report all matches
```

The inner `while` loop follows failure links; its total work across the entire text is bounded by O(n) (amortised), giving O(n + z) overall.

---

## 5. Serialization

The automaton supports binary serialization for fast reload. Format:

```
[4B magic "DATA"] [4B version=1] [4B mode]
[base array] [check array] [fail array]
[out_begin array] [out_count array] [out_pool array]
[goto_table array] [pattern_lengths array]
[4B pattern_count] [patterns...]
```

Each array is prefixed with a `uint64_t` element count. Patterns are stored as `[4B length][bytes]`.

---

## 6. Thread Safety

- **After `build()`**: all data is immutable. `search()` is safe to call from multiple threads concurrently (no shared mutable state).
- **`build()` and `clear()`**: must not be called concurrently with any other method.

---

## 7. Performance Characteristics

### Search Throughput

With 100 patterns of length 5–10 on a 4-core x86_64 (single thread):

- **SPEED mode**: ~246 MB/s (stable across text sizes 1–16 MB)
- **COMPACT mode**: ~112–135 MB/s

### Speedup vs Naive

AC achieves **~34× speedup** over naive `string::find` per-pattern search with 100 patterns. The speedup grows linearly with pattern count (AC is O(n+z), naive is O(n×k+z)).

### Cache Effects

The SPEED mode's goto table uses 1 KB per state. Beyond ~30K states (~30 MB table), L2/L3 cache thrashing reduces throughput below COMPACT mode. **Recommendation**: use COMPACT mode when state count exceeds 30,000, or profile with your specific hardware.

### Build Time

Build time scales roughly linearly with total pattern bytes and state count. For 50,000 patterns (average length 10): ~550 ms in COMPACT mode, ~850 ms in SPEED mode.

---

## 8. Limitations and Future Work

1. **find_base() optimisation**: The current implementation uses a linear scan with a cursor hint. A free-cell linked list (as in the "cedar" library) would improve worst-case build time for adversarial inputs.
2. **SIMD search**: The SPEED mode's inner loop is a candidate for AVX2/NEON vectorisation of the output check.
3. **Streaming API**: Currently the full text must be available as a `string_view`. A stateful streaming API would support incremental input.
4. **Case-insensitive mode**: Could be added as a build option that folds characters during trie construction.
5. **Replacement API**: A `replace()` method that substitutes matched patterns would be a useful extension.
