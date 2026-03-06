# C++ Toolbox

本仓库新增了一个生产可用的 **双数组 Trie Aho-Corasick (DAT-AC)** 多模式匹配组件。

## 目录

- 核心实现：`include/ac/double_array_aho_corasick.h` / `src/double_array_aho_corasick.cpp`
- 功能测试：`tests/test_main.cpp`
- 性能基准：`benchmarks/benchmark.cpp`
- 设计与测试报告：`docs/datrie_ac.md`

## 构建

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DCMAKE_CXX_COMPILER=g++
cmake --build build -j
```

## 运行测试

```bash
ctest --test-dir build --output-on-failure
```

## 运行性能基准

```bash
./build/dat_ac_bench
```
