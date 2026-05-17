# 加密 APFS 研究现状

## 当前问题定义

目标不是泛泛地“解密 APFS”，而是更具体的几件事：

1. 能否定位目标加密卷的 live root tree。
2. 能否通过 Apple helper 或私有路径读到目标 decrypted root tree block。
3. 如果不能，能否从 helper 输出里离线恢复出足够可信的目录 current view。

## 能力矩阵

| 能力 | 当前状态 | 证据方向 |
| --- | --- | --- |
| live volume -> container reverse resolve | `ok` | `locate_apfs_root_tree_for_live_volume`、`ondisk parse` volume fallback、对应 artifact。 |
| 目标加密 root tree 物理定位 | `ok` | 能拿到 `root_tree_oid`、`root_tree_paddr`、volume/container 对齐信息。 |
| 本进程直连 crypto I/O 读取 decrypted root block | `blocked` | live bridge 路线卡在 entitlement / user-client gate。 |
| `slurpAPFSMeta -v` 产物生成 | `partial` | 能生成 sparsebundle，但目标 root block 仍不可直接解析。 |
| `slurpAPFSMeta -T` / `-t` 产物生成 | `partial` | 能生成不同输出面，但目标 root block 仍不可直接解析。 |
| `-U` 对目标 root block 的改善 | `blocked` | 目前没有看到对目标 root block 的正向变化。 |
| `slurpAPFSMeta -v -s` stdout targeted capture | `partial` | 已能精确抓到目标 frame，但目标 frame 仍 checksum mismatch。 |
| 从 helper 输出离线扫描 `fs_tree` leaf | `ok` | `fsroot index build` / `leaf harvest` 已可运行。 |
| 从 helper 输出恢复 current view | `partial` | 可恢复受限 flat paths 和 root 选择，但仍有 unresolved child / private namespace 问题。 |
| tree-only 加密目录结构输出 | `partial` | `slurp analyze --source auto --task directory-structure` 已提供 normalized `directory_structure.flat_paths`，优先 `slurp -T`，fallback `slurp -t`。 |
| provenance / private namespace / cross-source 分析 | `ok` | 已能比较 `-T`、`-t`、`-T + -U`、`-t + -U` 的差异。 |

## 目前已经证实的事实

### 1. 目标 root tree block 仍然不可直接解析

多个来源都收敛到同一个现象：

- `slurpAPFSMeta -v` sparsebundle direct lookup
- `slurpAPFSMeta -T + -U`
- `slurpAPFSMeta -t + -U`
- `slurpAPFSMeta -v -s` stdout targeted frame capture

它们在 `root_tree_paddr=52920` 处都落到同样的候选块摘要：

- 相同的 `sha256`
- `object checksum mismatch`
- 不是可验证的 `fs_tree` root node

这说明“直接命中目标 decrypted root-tree block”这条路，目前还没有被证实。

### 2. helper 输出已经足够做离线目录研究

虽然目标 root block 没通，但 `slurpAPFSMeta` 输出里已经有大量 checksum-valid APFS metadata：

- OMAP
- `extentref_tree`
- `fs_tree` leaves
- 其他可探测的 btree node

这使得后续的 leaf harvest / current-view / provenance 成为可行路线。

`slurp analyze --source auto --task directory-structure` 在这个基础上提供公共目录结构输出。它不会遍历挂载点，不做 `ls` 式结果采集，也不读文件内容；最终条目只来自 APFS tree current-view 解码出的 inode / directory record。

运行 live helper acquisition 时通常要用 `sudo`，但 root 不是加密能力本身。当前路线依赖 Apple-signed `slurpAPFSMeta` / `fsck_apfs` 触达私有 crypto 边界；`apfs-poc` 本进程即使用 root 也不会自动拥有 Apple private entitlement。

挂载状态只作为定位和验证条件看待。已挂载卷可以帮助确认 volume UUID、mount context、unlock / VEK 状态，也方便人工对照目录；但这些信息不能直接进入最终 `directory_structure.flat_paths`。非挂载可以让 `fsck_apfs` oracle 或 raw metadata 观察更干净，却不能自动补齐加密目录树；当前真正的瓶颈仍是 `slurpAPFSMeta` 产物是否覆盖足够的 `fs_tree` node，以及 fsroot index / current-view 能否从 selected root 走到目标目录子树。

### 3. `-t` 与 `-T` 的行为不同

现有 cross-source study 已经能稳定比较至少两组 source：

- `-T`
- `-t`

当前观察到的典型差异：

- unresolved child 数量不同
- candidate root 数量不同
- flat path item count 差异很大
- selected root 的 `oid` 可能不变，但 `xid` 会漂移

### 4. `-U` 目前没有带来目标 root block 的正收益

`-T + -U` 和 `-t + -U` 都已经跑过：

- 会改变 helper 输出规模和生成文件数量
- 但对目标 root-tree block 的 direct lookup 结果没有改善
- 某些 source 甚至会让有效 `fs_tree` candidate 更少

所以当前不能把 `-U` 解释成“能让未知口令或未知对象空间更完整地解出目标树”。

## 现有分析链

### 1. helper probe

负责：

- 运行 `slurpAPFSMeta`
- 记录 timeout、stderr/stdout、生成文件数
- 在 sparsebundle 上做 direct root-tree lookup 和 metadata presence scan

### 2. `fsroot index build`

负责：

- 扫描 sparsebundle 中 checksum-valid 的 `fs_tree` leaves
- 建 v4 sidecar index，供后续场景复用
- 用 band `size + mtime` manifest 做增量复用，只重扫变化 band

这一步是减少反复全盘扫描的关键基础设施。不可用或缺少 sidecar 的 index 需要重新构建。

### 3. `leaf harvest`

负责：

- 离线解码 inode / `drec`
- 按 `source_xid` 聚合记录
- 尝试构建 flat path list

### 4. `current-view`

负责：

- 在多个 candidate root 中选择当前视图
- 通过 reachable leaf `source_paddr` 索引提取 inode / drec versions
- 输出筛选后的 flat path list
- 统计 unresolved child 等关键问题

### 5. provenance

负责：

- 解释每条 path / inode / drec 来自哪些 leaf、xid、paddr
- 判断哪些条目更像历史混入，而不是当前视图

### 6. private namespace study

负责：

- 判断 unresolved child 是“缺块”还是“helper 输出里的 child id 不再对应 live OMAP 命名空间”

### 7. cross-source study

负责：

- 把 `-v`、`-T`、`-t`、`-T + -U`、`-t + -U` 放到同一比较面上
- 对比 candidate root、unresolved child、flat path item count 和 namespace 分类

### 8. directory structure

负责：

- 优先复用 `slurp -T` source artifact。
- 缺 matching fsroot index 时构建 index。
- 从 index 运行 current-view。
- 若 `-T` 没有目录结果，再尝试 `slurp -t`。
- 输出 normalized `directory_structure.flat_paths`。

结果状态：

- `status=ok` 表示已经拿到 tree-only 目录结构结果。
- `flat_paths.partial=true` 表示仍存在 unresolved child、selection timeout、`-t` fallback 或 normalization skip。
- `blocked_reason=password_required_for_helper_source_generation` 表示既没有可复用 source artifact，也没有提供密码现场生成 source。
- `blocked_reason=helper_fallback_produced_no_directory_entries` 表示 `-T` / `-t` 都没有产出可用目录项。

## 当前最可信的解释

现阶段更合理的理解是：

- Apple helper 已经能暴露出相当多的加密卷 metadata。
- 但 helper 输出的地址语义、child 引用空间或版本面，不一定等同于 live APFS container 的直接物理 / OMAP 语义。
- 因此，对加密卷最现实的路线不是“硬追 live decrypted root-tree root block”，而是“用 helper 输出离线恢复尽量可信的 current view，并把不确定性显式写出来”。
- 现有公共目录结构接口已经按这个解释落地：只声明 tree-only best-effort，不声明与未加密 live root tree 完全等价。

## 当前仍然 blocked 的点

- 目标 decrypted root-tree root block 直接验证
- 本进程持有 Apple 内部 entitlement 后直读 crypto I/O
- 把加密路径无损接入 `ondisk parse`，与未加密路径使用同一语义
- 从当前 helper 输出恢复完整 root-reachable 加密目录树

## 相关文档

- [接口全索引](apfs-interface-index.md)
- [源码架构](apfs-source-architecture.md)
- [私有 API 与 Apple Helper 路线](apfs-private-api-and-helpers.md)
- [Artifact 与常用工作流](apfs-artifacts-and-workflows.md)
