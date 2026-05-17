# 未加密 On-Disk 解析路径

## 总体设计

`ondisk parse` 的主模型仍然是 container-first parser。即便输入是 volume 设备，也不会改成“直接以 volume 地址空间为主”的另一个解析器，而是先反解所属 container，再回到统一的 container 解析链路。

接口清单和源码模块边界分别见 [接口全索引](apfs-interface-index.md) 与 [源码架构](apfs-source-architecture.md)。

这条设计的目标是减少分叉逻辑，让：

- `NXSB` / checkpoint / container omap / volume superblock 的解析保持一条主链。
- volume 输入只额外补一段“volume -> container reverse resolve”。

## 输入模式

### 1. container 输入

当输入块 0 解析为 `NXSB` 时，走标准 container 模式：

- `parser_mode = "ondisk-2A"`
- 解析 container superblock、checkpoint、container omap
- 遍历 volume superblock、volume omap 和若干 tree summary

边界：

- container 输入不生成 `root_tree.flat_paths`
- 保持 summary / crypto assessment / mounted-volume 对齐信息

### 2. live volume 输入

当输入块 0 解析为 `APSB`，或原始 probe 因 `Permission denied` 无法直接读 block 0 但能从 mounted APFS volume 表解析出 volume UUID 时，进入：

```text
parser_mode = "ondisk-2A-volume-via-container"
```

核心流程：

1. 获取目标 volume UUID。
2. 枚举可读 APFS container 候选。
3. 解析 candidate container 的 `NXSB -> latest checkpoint -> container omap -> volume superblocks`。
4. 用 volume UUID 精确匹配唯一 container 与 volume OID。
5. 回到统一 container 解析链路，但只保留目标 volume。

`input_probe.status` 常见状态：

- `fallback_from_mounted_volume_uuid`
- `initial_read_failed`
- 直接 `APSB` 解析成功时的 volume-superblock 路径

## `volume_via_container` 下的 root tree 行为

未加密目标卷会走单次 `fsroot` record collect，而不是先做完整 root-tree summary 再二次扫记录。

artifact 特征：

- `root_tree.summary_skipped = true`
- `root_tree.summary_skip_reason = "volume_via_container_flat_paths_single_pass"`
- `root_tree.flat_paths` 只在这个分支下尝试构建

这个分支的目标很明确：优先把未加密 volume 的路径视图产出来，不把时间花在对 volume 模式帮助不大的双重 summary traversal 上。

## `root_tree.flat_paths`

### 生成条件

只有满足以下条件才生成：

1. 输入最终落在 `volume_via_container` 模式。
2. 目标卷唯一选定。
3. 目标 `root_tree` 没被判定为加密 / blocked。
4. `collect_fsroot_records` 成功收集到足够的 inode / directory record。

### 数据来源

当前只结构化解码对路径重建真正必要的两类记录：

- inode
- directory entry / `drec`

其他 `fsroot` record 不直接进入 path 输出。

### 输出边界

- 输出是 flat path list，不是 nested tree。
- `items` 按 `path` 排序。
- 缺 inode 的项允许存在，但会显式标记 inode 缺失和 reconstruction 状态。
- 硬链接允许同一 `inode_id` 对应多个 path，但 path 不重复。

## 加密边界

对加密卷，`ondisk parse` 当前仍保持 blocked 语义：

- 不自动调用 `slurpAPFSMeta`
- 不直接把 helper 路线接入 `ondisk parse`
- 不把加密卷输出伪装成与未加密卷同等可靠
- 不通过 mounted filesystem traversal 生成目录结构

加密路径的现状见 [加密 APFS 研究现状](apfs-encrypted-research-status.md)。如果目标是加密卷目录结构，当前公共入口是先 `slurp acquire`，再 `slurp analyze --source auto --task directory-structure`；结果放在 `directory_structure.flat_paths`，且来源限定为 APFS tree current-view。

权限边界也要分开看：`root` 通常只是读取 live `/dev/disk*` / `/dev/rdisk*` 的 OS 条件，不会让 `ondisk parse` 绕过加密 root tree，也不会给本进程增加 Apple private entitlement。

## 相关 artifact

典型 artifact 名称：

```text
data/apfs-research/parse-ondisk-<device>.json
```

默认只在命令结束时写一次完整 artifact，以避免长时间解析中反复覆盖 JSON 造成大量磁盘写入。命令完成后，stdout 只输出 `artifact_path` 和短摘要；完整 JSON 统一从 artifact 读取。若只是 CLI usage / 参数解析错误，则不写 artifact，stdout 直接给 `error:` / `usage:`。需要运行中 diagnostics / checkpoint 时，显式加 `--checkpoint true`。

`ondisk parse` 默认使用 `--max-traversal-nodes 1000000` 的 tree traversal 保护上限。普通 tree summary 撞 cap 仍保持 blocked；未加密 volume 的 fsroot collect 撞 cap 时，会尽量从已收集的 inode / drec 生成 `root_tree.flat_paths.status="ok"`、`partial=true` 的部分结果，并在 artifact 里记录 `traversal_node_cap_hit`、`visited_nodes` 和 decoded record 计数。需要实验性取消 node cap 时，显式传 `--max-traversal-nodes unlimited`，并建议配合 `--timeout`。

另外两个会影响完整性的保护也由 CLI 显式控制：`--max-checkpoint-descriptor-blocks <n|unlimited>` 默认 `16384`，控制 checkpoint descriptor map 扫描范围；`--max-omap-depth <n>` 默认 `256`，控制单次 OMAP lookup 最大深度且不支持 `unlimited`，避免异常 OMAP 循环失控。sample、preview、stdout/stderr capture 等只影响 artifact 体积的上限不属于 on-disk 完整性控制。

## 建议验证方式

未加密 live volume：

```bash
sudo ./build/dev/apfs-poc ondisk parse --device <diskXsY>
```

大卷调高 traversal cap：

```bash
sudo ./build/dev/apfs-poc ondisk parse --device <diskXsY> --max-traversal-nodes 2000000 --timeout 600
sudo ./build/dev/apfs-poc ondisk parse --device <diskXsY> --max-checkpoint-descriptor-blocks unlimited --max-omap-depth 512 --timeout 600
```

container：

```bash
sudo ./build/dev/apfs-poc ondisk parse --device <diskX>
```

关注字段：

- `parser_mode`
- `input_probe`
- `volume_container_reverse_resolve`
- `volumes[].root_tree.status`
- `volumes[].root_tree.flat_paths`

## 与其他文档的关系

- 私有 API / helper 路线不在这里展开，见 [私有 API 与 Apple Helper 路线](apfs-private-api-and-helpers.md)。
- artifact 查看和 `jq` 工作流见 [Artifact 与常用工作流](apfs-artifacts-and-workflows.md)。
- 完整接口清单见 [接口全索引](apfs-interface-index.md)。
