# 双数组 Trie Aho-Corasick 设计、测试与性能分析

## 1. 目标

本实现的目标不是“写一个能跑的 AC”，而是交付一个适合生产环境集成的静态多模式匹配组件：

- 构建结果只读、确定性强
- 匹配逻辑可处理任意字节流
- 结构层面具备自校验能力
- 默认配置基于实测而不是猜测
- 附带可复现的功能测试与性能基准

---

## 2. 核心设计

### 2.1 数据结构分层

实现分为两层：

1. **构建层**
   - 先构建普通 trie
   - 基于 BFS 计算 fail 指针
   - 再把 trie 映射到双数组 trie（`base/check`）

2. **运行层**
   - 使用 DAT 完成直接子边查询
   - 使用 fail 指针处理失配跳转
   - 使用 `output_link` 串起 fail 链上的终止状态
   - 可选构建 dense DFA 缓存

这种分层有两个好处：

- 构建逻辑清晰、容易验证
- 运行时结构紧凑、只读、无额外哈希开销

### 2.2 状态存储

运行时主要数组：

- `base[]`：DAT 的 base
- `check[]`：DAT 的 check
- `fail[]`：AC 失败指针
- `output_links[]`：指向 fail 链中下一个终止状态
- `terminal_offsets[] / terminal_counts[] / terminal_pattern_ids[]`：终止模式列表
- `dense_dfa[]`：可选的 `state x 256` 字节转移表

### 2.3 匹配流程

默认模式下，状态转移逻辑如下：

1. 先尝试通过 DAT 查找当前状态的直接子边
2. 如果不存在，则沿 `fail` 指针回退
3. 回退到 root 仍无边，则停在 root
4. 命中终止状态后，通过 `output_link` 继续发出所有后缀模式

### 2.4 为什么默认关闭 dense DFA

虽然 dense DFA 理论上能把转移变为 O(1) 的纯数组访问，但对 byte 级 `state x 256` 表来说，实际性能高度依赖缓存局部性。

本项目实测结果表明：

- automaton 状态数一旦上万，dense DFA 的内存规模会迅速膨胀到几十 MiB
- 全量表扫描会产生更高的缓存压力
- 在当前环境与测试集上，dense DFA **比默认稀疏模式更慢**

因此这里采用：

- **默认：稀疏 DAT + fail**
- **可选：dense DFA，仅在 profiling 证明确实有收益时启用**

这比“默认开大表”更符合生产环境的性能和可维护性要求。

---

## 3. API 说明

头文件：`include/datac/double_array_aho_corasick.h`

### 3.1 构建

```cpp
datac::DoubleArrayAhoCorasick ac =
    datac::DoubleArrayAhoCorasick::Build(patterns);
```

可选参数：

```cpp
datac::BuildOptions options;
options.enable_dense_dfa = true;
auto ac = datac::DoubleArrayAhoCorasick::Build(patterns, options);
```

### 3.2 查询接口

- `FindAll(text)`：返回所有匹配
- `Scan(text, callback)`：流式回调，避免额外结果向量分配
- `ContainsAny(text)`：是否命中任意模式
- `Validate()`：验证内部结构一致性
- `stats()`：返回状态数、数组尺寸、内存占用等指标

### 3.3 匹配结果

`Match` 结构：

```cpp
struct Match {
    uint32_t pattern_id;
    size_t start;  // inclusive
    size_t end;    // exclusive
};
```

### 3.4 语义约定

- 匹配按**字节序列**进行，不做字符编码解释
- 允许重复模式串，重复项保留独立 `pattern_id`
- **不支持空模式串**，构建时会抛出 `std::invalid_argument`

---

## 4. 稳定性设计

### 4.1 二进制安全

实现使用 `std::string` / `std::string_view` 的长度语义，不依赖 C 风格字符串终止符，因此可以安全处理：

- `'\0'`
- `0xff`
- 任意二进制片段

### 4.2 只读运行时结构

构建完成后，自动机内部数组不再修改，天然适合：

- 多线程共享只读
- 规则库预构建后长期驻留内存
- 在线高频匹配

### 4.3 内部校验

`Validate()` 会检查：

- `base/check/fail/output` 数组尺寸是否一致
- 终止状态的输出区间是否合法
- `output_link` 是否总是指向终止状态
- dense DFA（若启用）是否与稀疏转移语义一致

这类自校验在回归测试和上线前 smoke test 中很有价值。

---

## 5. 功能测试设计

测试文件：`tests/test_double_array_aho_corasick.cpp`

当前覆盖点：

1. **经典 AC 示例**
   - 模式：`he`, `she`, `his`, `hers`
   - 文本：`ushers`
   - 验证重叠匹配正确性

2. **重复模式串**
   - 验证相同模式可保留多个 `pattern_id`

3. **二进制数据**
   - 模式和文本中含 `'\0'`、`0xff`
   - 验证字节级正确性

4. **dense / sparse 一致性**
   - 随机生成 300 个模式
   - 与朴素匹配结果对照
   - 同时验证 dense 与 sparse 输出一致

5. **流式扫描接口**
   - `Scan()` 与 `FindAll()` 结果一致

6. **空词典**
   - 验证空构建不会误报

7. **非法输入**
   - 空模式串必须抛异常

8. **元数据与统计信息**
   - `pattern_count()`、`pattern()`、`stats()` 一致

9. **长公共前缀场景**
   - 验证 fail 跳转与前缀共享较深时仍正确

### 5.1 测试结果

当前测试执行结果：

```text
All 9 tests passed
```

---

## 6. 性能基准方法

基准程序：`benchmarks/benchmark_double_array_aho_corasick.cpp`

### 6.1 基准原则

- 固定随机种子，保证可复现
- 每个场景文本长度为 8 MiB
- scan 结果取 5 轮平均
- 对比两种运行模式：
  - `dense`: 启用全量 byte DFA
  - `sparse`: 使用默认 DAT + fail 跳转

### 6.2 基准场景

1. **lowercase-small-alpha**
   - 5000 模式
   - 长度 4~16
   - 字母表 26

2. **shared-prefix-heavy**
   - 10000 模式
   - 长度 5~18
   - 字母表 6
   - 故意提高前缀共享度

3. **wider-alpha**
   - 4000 模式
   - 长度 6~20
   - 字母表 52

---

## 7. 基准结果

测试环境：当前 Cursor Cloud Linux 环境，`g++ 13.3.0`，`Release` 构建。

| 场景 | 模式 | build(ms) | scan(ms) | 吞吐(MiB/s) | matches | states | array | core mem | dfa mem |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| lowercase-small-alpha | dense  | 35.44 | 89.84 | 89.04 | 7,556 | 37,139 | 46,189 | 1.08 MiB | 45.11 MiB |
| lowercase-small-alpha | sparse | 8.29  | 66.09 | 121.04 | 7,556 | 37,139 | 46,189 | 1.08 MiB | 0.00 MiB |
| shared-prefix-heavy   | dense  | 61.89 | 270.94 | 29.53 | 901,531 | 67,318 | 73,346 | 1.72 MiB | 71.63 MiB |
| shared-prefix-heavy   | sparse | 14.91 | 130.07 | 61.51 | 901,531 | 67,318 | 73,346 | 1.72 MiB | 0.00 MiB |
| wider-alpha           | dense  | 43.45 | 76.70 | 104.30 | 0 | 43,635 | 55,393 | 1.28 MiB | 54.09 MiB |
| wider-alpha           | sparse | 8.70  | 74.74 | 107.04 | 0 | 43,635 | 55,393 | 1.28 MiB | 0.00 MiB |

### 7.1 关键观察

#### 观察 1：默认 sparse 模式整体更优

在三个场景中，sparse 模式都快于 dense：

- 小字母表：`121.04 / 89.04 = 1.36x`
- 高共享前缀：`61.51 / 29.53 = 2.08x`
- 更宽字母表：`107.04 / 104.30 = 1.03x`

#### 观察 2：dense 模式的内存成本很高

dense DFA 额外开销约 45~72 MiB，而核心 DAT + AC 数组本身只有约 1.08~1.72 MiB。

也就是说，在本批场景中：

- 核心结构已经很紧凑
- dense DFA 的内存膨胀远大于它带来的收益
- 在共享前缀重、状态多的场景下，dense 模式甚至明显拖慢扫描

#### 观察 3：构建成本可接受

即使在 1 万模式、6 字母表、高共享前缀场景下：

- sparse build 仍仅 `14.91 ms`
- dense build 的主要额外成本来自全量 DFA 展开

因此如果规则库不是高频动态更新，当前构建成本足以支持大多数服务端静态词典场景。

#### 观察 4：双数组装载率合理

以 `state_count / array_size` 粗看 DAT 装载率：

- lowercase-small-alpha: `37139 / 46189 ≈ 80.4%`
- shared-prefix-heavy: `67318 / 73346 ≈ 91.8%`
- wider-alpha: `43635 / 55393 ≈ 78.8%`

说明当前 base 搜索策略在这些场景中已能得到较高装载率。

---

## 8. 复杂度

### 构建

- trie 插入：与总模式长度线性相关
- fail 构建：与状态数和边数线性相关
- DAT 装载：取决于 base 搜索冲突情况，工程上接近可接受

### 匹配

- sparse 模式：均摊接近 O(n)
- dense 模式：O(n)，但常数取决于缓存命中和表大小

---

## 9. 生产建议

### 推荐默认配置

```cpp
datac::BuildOptions options;
options.enable_dense_dfa = false;  // 默认即如此
```

适用场景：

- 模式量较大
- 状态数较多
- 关注吞吐和内存平衡
- 部署环境缓存敏感

### 何时考虑 dense DFA

只有在下面条件同时成立时，才建议开启：

- automaton 状态规模较小
- 目标 CPU / 缓存特征对全量表更友好
- 已在真实业务流量和真实词典上 profiling
- 证明确实有正收益

### 集成建议

- 构建期调用 `Validate()`
- 在 CI 中执行功能测试与基准 smoke run
- 对真实业务词典定期记录：
  - state_count
  - array_size
  - core memory
  - QPS / MiB/s

这样可以在规则库演进时尽早发现性能退化。

---

## 10. 当前限制与后续可扩展方向

### 当前限制

- 不支持空模式串
- 构建后不可增量插入
- 目前按字节匹配，不做 Unicode 语义层归一化

### 可扩展方向

- DAT builder 进一步优化 base 搜索策略
- 引入序列化 / 反序列化，减少启动构建成本
- 引入分层 hot-state 缓存，替代全量 dense DFA
- 支持 leftmost-longest / non-overlapping 等更高层匹配策略

---

## 11. 结论

这个实现满足“基于双数组 trie 的 AC 自动机”这一核心要求，并且补齐了生产可用所需的关键部分：

- 静态只读结构
- 二进制安全
- 详细功能测试
- 鲁棒性验证
- 可复现性能基准
- 基于实测的默认参数决策

当前最重要的工程结论是：

> 对这份实现而言，**默认 sparse DAT + fail 跳转** 比全量 dense byte DFA 更符合生产性能与内存平衡。
