# DATAC: Double-Array Trie Aho-Corasick

一个面向生产环境的 C++17 Aho-Corasick 工具，核心词典结构基于双数组 trie（Double-Array Trie, DAT），支持：

- 静态模式串批量构建
- 字节级多模式匹配（可直接处理二进制数据 / UTF-8 原始字节流）
- 稳定的 fail / output link 匹配流程
- 可选 dense DFA 缓存模式
- 详细功能测试、鲁棒性测试和性能基准

## 特性概览

- **核心结构是双数组 trie**：`base/check` 保存静态 trie 拓扑。
- **生产导向默认配置**：默认使用稀疏转移 + fail 跳转，实测在当前环境下比全量 byte DFA 更快且更省内存。
- **支持重复模式串**：重复模式会保留独立 `pattern_id`，匹配结果也分别返回。
- **支持二进制输入**：模式串与文本均按 `std::string` / `std::string_view` 的字节序列处理，允许包含 `'\0'`。
- **只读运行时**：构建完成后自动机为只读对象，适合并发只读场景。
- **内置结构校验**：`Validate()` 可验证 DAT、fail、output link 与 dense DFA 的一致性。

## 目录结构

```text
include/datac/double_array_aho_corasick.h   # 公共头文件
src/double_array_aho_corasick.cpp           # 实现
tests/test_double_array_aho_corasick.cpp    # 功能/鲁棒性测试
benchmarks/benchmark_double_array_aho_corasick.cpp
docs/double_array_ac.md                     # 设计与性能分析文档
```

## 构建

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DCMAKE_CXX_COMPILER=g++
cmake --build build -j
```

## 运行测试

```bash
ctest --test-dir build --output-on-failure
```

## 运行基准

```bash
./build/datac_ac_bench
```

## 快速使用

```cpp
#include "datac/double_array_aho_corasick.h"

#include <iostream>
#include <vector>

int main() {
    std::vector<std::string> patterns = {"he", "she", "his", "hers"};
    datac::DoubleArrayAhoCorasick ac =
        datac::DoubleArrayAhoCorasick::Build(patterns);

    for (const auto& match : ac.FindAll("ushers")) {
        std::cout << "pattern_id=" << match.pattern_id
                  << " start=" << match.start
                  << " end=" << match.end << '\n';
    }
}
```

## 默认性能策略

`BuildOptions::enable_dense_dfa` 默认关闭。这不是“保守”，而是基于实测后的更优默认值：

- 稀疏 DAT + fail 跳转：更好的缓存局部性，显著更低的内存占用
- 全量 byte DFA：适合极少数状态数较小、且经 profiling 证明更快的场景

更详细的设计、测试矩阵和性能分析请见：

- [`docs/double_array_ac.md`](docs/double_array_ac.md)
