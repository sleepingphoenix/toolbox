# Double-Array Trie Aho-Corasick (DAT-AC) 设计与测试报告

## 1. 目标

实现一个可用于生产环境的多模式匹配组件，满足：

- 高吞吐：在大文本流上稳定的线性扫描性能。
- 稳定性：支持重复构建、随机对照验证、Sanitizer 检查。
- 可维护：CMake 工程化、清晰 API、可复现实验基准。

实现位置：

- 头文件：`include/ac/double_array_aho_corasick.h`
- 实现：`src/double_array_aho_corasick.cpp`
- 功能测试：`tests/test_main.cpp`
- 性能基准：`benchmarks/benchmark.cpp`

---

## 2. 算法与数据结构

### 2.1 核心结构

本实现采用 **双数组 Trie** 与 **Aho-Corasick 失配链接** 结合：

- `base[]` / `check[]`：压缩存储状态转移（Double-Array Trie）。
- `fail[]`：AC 失配指针。
- `output_link[]`：输出链（最近可输出后缀状态），减少扫描时对失败链的遍历。
- `outputs[state]`：该状态直接对应的模式 ID 列表。

字符域为字节（0~255），内部编码为 `1~256`（保留 0 作为空值）。

### 2.2 构建流程

1. 构建普通 Trie（支持重复模式，空模式拒绝）。
2. BFS 将 Trie 节点映射到 DAT 状态位。
3. 对每个状态通过 `FindBase` 选择可放置位置，避免冲突。
4. BFS 构建 `fail[]` 和 `output_link[]`。

### 2.3 查询流程

对文本逐字节扫描：

1. 当前状态无转移时沿 `fail` 回退。
2. 命中转移则进入下一状态，否则回根。
3. 输出当前状态 `outputs`，再沿 `output_link` 输出后缀模式。

时间复杂度：

- 构建：近似 `O(total_pattern_bytes + placement_cost)`
- 查询：`O(text_bytes + match_count)`（典型线性）

---

## 3. API 摘要

`ac::DoubleArrayAhoCorasick` 提供：

- `bool Build(const std::vector<std::string>& patterns, std::string* error_message = nullptr)`
- `std::vector<Match> FindAll(std::string_view text) const`
- `std::size_t PatternCount() / StateCount() / TransitionCount() / MemoryBytes()`

`Match` 字段：

- `pattern_id`
- `start`
- `end`（右开区间）

---

## 4. 功能测试（详细）

测试文件：`tests/test_main.cpp`

覆盖维度如下：

1. **经典 AC 样例**  
   模式：`he/she/his/hers`，文本：`ahishers`，验证重叠与后缀匹配正确性。

2. **重叠模式高密度输出**  
   模式：`a/aa/aaa`，文本：`aaaaa`，验证输出数量为 12。

3. **重复模式 ID 保真**  
   模式：`abc/abc/bc`，验证相同字面模式对应不同 `pattern_id` 均返回。

4. **二进制字节支持（含 `\\0`）**  
   模式和文本包含 NUL 字节，验证字节级匹配正确。

5. **空模式拒绝路径**  
   确认 `Build` 失败且错误信息可读。

6. **重复构建稳定性**  
   同一实例多次 `Build`，验证旧自动机状态完全替换。

7. **随机差分测试（60 轮）**  
   与朴素匹配器对照，比较完整匹配集合（位置 + ID）。

8. **大规模稳定性烟测**  
   3 万模式 + 1MB 文本，验证可构建、可查询、结果结构合法。

### 实测结果

命令：

```bash
ctest --test-dir build_gcc --output-on-failure
ctest --test-dir build_san2 --output-on-failure
```

结果：

- Release：100% 通过
- ASan/UBSan：100% 通过

---

## 5. 性能测试与分析

基准程序：`benchmarks/benchmark.cpp`  
对比对象：`DAT-AC` vs `ClassicAC(哈希 Trie + fail)`  
编译：Release (`-O3`)。

执行命令：

```bash
./build_gcc/dat_ac_bench
```

### 5.1 原始结果

| Workload | Impl | Build(ms) | Query(ms) | Throughput | States | Transitions | Matches |
|---|---:|---:|---:|---:|---:|---:|---:|
| W1-medium (3万模式, 8MB文本) | DAT-AC | 64.83 | 105.39 | 75 MB/s | 164850 | 164849 | 65478 |
|  | ClassicAC | 35.95 | 1126.61 | 7 MB/s | 164850 | 164849 | 65478 |
| W2-large (8万模式, 16MB文本) | DAT-AC | 241.20 | 294.95 | 54 MB/s | 569859 | 569858 | 255020 |
|  | ClassicAC | 163.81 | 3462.06 | 4 MB/s | 569859 | 569858 | 255020 |

### 5.2 分析

1. **查询吞吐显著领先**  
   DAT-AC 在两组数据中约为 ClassicAC 的 8x~14x，主要收益来自：
   - 紧凑数组访问（缓存友好）
   - 避免哈希查找开销
   - 失配与输出链均为连续整数跳转

2. **构建速度略慢于哈希 Trie**  
   DAT 需要冲突规避与基址分配，构建成本高于简单哈希结构，是典型的“建慢查快”权衡。

3. **匹配结果一致**  
   两种实现 `Matches` 完全一致，验证正确性。

---

## 6. 生产化建议

1. **构建与查询分离**  
   在线业务优先离线构建自动机（可按版本发布），运行时只做查询。

2. **模式管理**  
   业务侧需禁止空模式；若需去重可在上游归并。

3. **容量规划**  
   对超大词典（百万级模式）建议分片构建、并行查询或按语种/业务域拆库。

4. **持续验证**  
   CI 中保留：
   - 随机差分测试
   - Sanitizer 测试
   - 基准回归阈值（吞吐退化报警）

---

## 7. 快速使用示例

```cpp
#include "ac/double_array_aho_corasick.h"
#include <iostream>

int main() {
    ac::DoubleArrayAhoCorasick ac;
    std::string err;
    if (!ac.Build({"he", "she", "hers"}, &err)) {
        std::cerr << "build failed: " << err << "\n";
        return 1;
    }

    auto matches = ac.FindAll("ushers");
    for (const auto& m : matches) {
        std::cout << "pattern_id=" << m.pattern_id
                  << " [" << m.start << "," << m.end << ")\n";
    }
    return 0;
}
```

