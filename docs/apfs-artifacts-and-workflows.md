# Artifact 与常用工作流

## artifact 目录

默认目录：

```text
data/apfs-research/
```

这个目录是当前项目最重要的证据层。长任务的最终结果和诊断都落在 artifact 里，所以排查问题时不要只看 stdout。顶层 CLI 的当前契约是：正常执行和运行期结果的 stdout 只给 `artifact_path` 和短摘要，stderr 只在非正常情况下给重点摘要，完整结果始终从 artifact 读取。CLI usage / 参数解析错误不写 artifact，只在 stdout 输出 `error:` 和 `usage:`。

如果只需要从 `parse-ondisk-*.json` 导出文件/目录纯文本列表，使用独立纯 C 工具：

```bash
./build/dev/apfs-parse-flatlist \
  --input data/apfs-research/parse-ondisk-<device>.json \
  --output /tmp/<device>.paths.txt
```

输出每行是 `kind<TAB>path`，包含 `directory` / `file` / `symlink`，不输出 other、inode 或 APFS 原始字段。symlink 只作为路径项输出，不跟随进入 target。该工具只读取 artifact，不需要 root；构建它需要 `brew install pkg-config yyjson`。

也可以用全局参数指定本次运行的 artifact 目录：

```bash
./build/dev/apfs-poc --artifact-dir /tmp/apfs-poc-artifacts host probe
sudo ./build/dev/apfs-poc --artifact-dir /tmp/apfs-out ondisk parse --device <diskXsY> --timeout 600
```

`--artifact-dir` 必须放在 command 前。它会影响 JSON artifact 和同目录 sidecar，例如 fsroot index v4 的 NDJSON 文件；它不会改变 `slurpAPFSMeta` helper 的 sparsebundle / image / raw recon 输出目录。

需要把 slurp helper acquisition 产物写到指定位置时，在 `slurp acquire` 上使用专用参数：

```bash
sudo ./build/dev/apfs-poc slurp acquire \
  --device <diskXsY> \
  --mode upper-t \
  --password-literal '<password>' \
  --slurp-output-dir /tmp/apfs-slurp-out
```

这里的 `/tmp/apfs-slurp-out` 是父目录。实际 run root 仍是 `/tmp/apfs-slurp-out/apfs-poc-slurp-<device>-<pid>-<time>/`，attempt 子目录仍由工具创建。

长任务默认没有隐式 timeout。只有显式传 `--timeout <seconds>` 时，`ondisk parse`、`slurp acquire` 或 `slurp analyze` 才会启用对应 deadline；不传时 artifact 会写 `timeout_enabled=false`。其中 `ondisk parse` 是 cooperative timeout，无法保证中断单次卡住的内核 block read。

`ondisk parse`、`slurp acquire` 和 `slurp analyze` 默认只在结束时写一次完整 artifact，以减少长时间任务期间的 JSON 覆盖写入。需要运行中持续覆盖写 checkpoint artifact 来排查 hang 时，显式加 `--checkpoint true`。对 `slurp acquire`，这只控制本项目 JSON checkpoint；`slurpAPFSMeta` 自己生成 sparsebundle、image 或 stdout capture 的写入不受该参数影响。

`ondisk parse` 的 APFS tree traversal 默认有 `1000000` 个唯一 metadata node 的保护上限。可用 `--max-traversal-nodes <n>` 显式调大，或用 `--max-traversal-nodes unlimited` 进入无 node cap 的实验模式；后者建议同时配合 `--timeout`。

完整性相关上限会影响最终能否完整解析 APFS tree / directory，和只影响 artifact 体积的 sample、preview、stdout/stderr capture 上限不同。当前可调项为：

- `ondisk parse --max-traversal-nodes <n|unlimited>`，默认 `1000000`。
- `ondisk parse --max-checkpoint-descriptor-blocks <n|unlimited>`，默认 `16384`。
- `ondisk parse --max-omap-depth <n>`，默认 `256`，不支持 `unlimited`。
- `slurp analyze --max-current-view-reachable-nodes <n|unlimited>`，默认 `1000000`。
- `slurp analyze --max-live-supplement-lookups <n|unlimited>`，默认 `4096`。

接口和 scenario 的完整清单见 [接口全索引](apfs-interface-index.md)。

## 权限速查

不需要 root 的典型命令：

```bash
./build/dev/apfs-poc host probe
./build/dev/apfs-poc slurp analyze \
  --device <diskXsY> \
  --source auto \
  --task cross-source
./build/dev/apfs-poc slurp analyze \
  --device <diskXsY> \
  --source auto \
  --task directory-structure
```

需要或建议 root 的典型命令：

```bash
sudo ./build/dev/apfs-poc ondisk parse --device <diskXsY>
sudo ./build/dev/apfs-poc ondisk parse --device <diskX>
sudo ./build/dev/apfs-poc slurp acquire \
  --device <diskXsY> \
  --mode upper-t \
  --password-literal '<password>' \
  --slurp-output-dir /tmp/apfs-slurp-out \
  --timeout 600
sudo ./build/dev/apfs-poc helper fsck-oracle \
  --device <diskXsY> \
  --password-literal '<password>'
```

`root` 是 raw device / helper acquisition 的 OS 权限条件，不是 Apple private entitlement。即使用 `sudo`，本进程直连 crypto I/O 仍可能被 AppleAPFS user-client 或 entitlement gate 阻断。

## 命名规则

### `ondisk parse`

```text
parse-ondisk-<device>.json
```

示例字段重点：

- `parser_mode`
- `input_probe`
- `diagnostics`
- `volumes[]`
- `volumes[].root_tree`
- `volumes[].root_tree.flat_paths`

### `device inspect`

```text
inspect-<device>.json
```

### `device stats`

```text
stats-<device>.json
```

### `api run` / `helper` / `slurp`

```text
apfs-api-<symbol>-<device>-<scenario>.json
```

示例：

```text
apfs-api-APFSVolumeUnlockUnlockRecordWithOptions-<diskXsY>-encrypted-root-tree-slurp-t-helper-probe.json
apfs-api-APFSVolumeUnlockUnlockRecordWithOptions-<diskXsY>-encrypted-root-tree-slurp-stdout-recon.json
apfs-api-APFSVolumeUnlockUnlockRecordWithOptions-<diskXsY>-encrypted-root-tree-slurp-fsroot-cross-source-study.json
apfs-api-APFSVolumeUnlockUnlockRecordWithOptions-<diskXsY>-encrypted-volume-directory-structure.json
```

虽然公共 CLI 已经改成 `helper` / `slurp` 分域，这些 artifact 文件名仍沿用历史 scenario 名，保证已有 source 和 analysis 产物可以继续复用。

### 参数错误 / 组合错误

少量通用错误会写成固定名：

- `apfs-api-invalid-scenario.json`
- `apfs-api-invalid-symbol.json`
- `apfs-api-invalid-combination.json`

## 常用工作流

## 1. 未加密 volume 路径恢复

命令：

```bash
sudo ./build/dev/apfs-poc ondisk parse --device <diskXsY>
```

如果只想给长时间 traversal 一个合作式上限，可以显式加：

```bash
sudo ./build/dev/apfs-poc ondisk parse --device <diskXsY> --timeout 300
```

如果大卷撞到 traversal cap，但希望尽量拿到已 root-reachable 的部分路径：

```bash
sudo ./build/dev/apfs-poc ondisk parse \
  --device <diskXsY> \
  --max-traversal-nodes 2000000 \
  --max-checkpoint-descriptor-blocks unlimited \
  --max-omap-depth 512 \
  --timeout 600
```

如需运行中诊断 checkpoint：

```bash
sudo ./build/dev/apfs-poc ondisk parse --device <diskXsY> --checkpoint true
```

建议检查：

```bash
jq '{
  status,
  parser_mode,
  input_probe,
  volumes: [.volumes[] | {
    volume_oid,
    status,
    root_tree_status: .root_tree.status,
    flat_paths_status: .root_tree.flat_paths.status,
    flat_paths_partial: .root_tree.flat_paths.partial,
    partial_reason: .root_tree.flat_paths.partial_reason,
    traversal_node_cap_hit: .root_tree.flat_paths.traversal_node_cap_hit,
    visited_nodes: .root_tree.flat_paths.visited_nodes,
    item_count: .root_tree.flat_paths.item_count
  }]
}' data/apfs-research/parse-ondisk-<diskXsY>.json
```

如果是 live volume 成功回退到 container，通常会看到：

- `parser_mode = "ondisk-2A-volume-via-container"`
- 目标卷 `root_tree.flat_paths.status = "ok"`
- 若 traversal cap 命中但能拼出部分路径，会看到 `root_tree.flat_paths.partial = true`

## 2. container 输入回归

命令：

```bash
sudo ./build/dev/apfs-poc ondisk parse --device <diskX>
```

检查点：

- 应保留 container 模式
- 不应出现 volume flat path 输出作为成功信号

## 3. `slurp acquire`

示例：

```bash
sudo ./build/dev/apfs-poc slurp acquire \
  --device <diskXsY> \
  --mode upper-t \
  --password-literal '<password>' \
  --slurp-output-dir /tmp/apfs-slurp-out \
  --timeout 600
```

建议检查：

```bash
jq '{
  status,
  blocked_reason,
  helper_attempts,
  direct_root_tree_lookup,
  metadata_presence_signal
}' data/apfs-research/apfs-api-APFSVolumeUnlockUnlockRecordWithOptions-<diskXsY>-encrypted-root-tree-slurp-t-helper-probe.json
```

## 4. stdout recon

示例：

```bash
sudo ./build/dev/apfs-poc slurp acquire \
  --device <diskXsY> \
  --mode stdout-v \
  --password-literal '<password>'
```

建议检查：

```bash
jq '{
  status,
  blocked_reason,
  stdout_recon: {
    framing_detected: .stdout_recon.framing_detected,
    target_root_tree_frame_seen: .stdout_recon.target_root_tree_frame_seen,
    target_root_tree_frame_captured: .stdout_recon.target_root_tree_frame_captured,
    target_root_tree_match: .stdout_recon.target_root_tree_match
  }
}' data/apfs-research/apfs-api-APFSVolumeUnlockUnlockRecordWithOptions-<diskXsY>-encrypted-root-tree-slurp-stdout-recon.json
```

## 5. `fsroot index build` / current-view / provenance

顺序建议：

1. helper probe
2. `fsroot-index-build`
3. `fsroot-current-view`
4. `fsroot-leaf-provenance`
5. `fsroot-private-namespace-study`
6. `fsroot-cross-source-study`

这样可以避免每次都重复全盘 leaf 扫描。

当前 fsroot index 写入格式为 `format_version=4`：

- 主 JSON artifact 只保留 source metadata、`band_manifest`、record counts、sidecar 路径和摘要。
- 真实 node / inode / drec version 记录写入同目录 NDJSON sidecar：`*.nodes.ndjson`、`*.inodes.ndjson`、`*.drecs.ndjson`。
- index build 使用 band `size + mtime` 判断复用范围；未变化 band 直接复用 sidecar 记录，新增或变更 band 才重扫。
- 如果 index artifact 不可用或缺少 sidecar，需要重新跑 `slurp analyze --task index-build`。

## 6. 加密目录结构公共输出

先确保 source artifact 已存在。主路径是先 acquisition，再 analysis：

```bash
sudo ./build/dev/apfs-poc slurp acquire \
  --device <diskXsY> \
  --mode upper-t \
  --password-literal '<password>' \
  --slurp-output-dir /tmp/apfs-slurp-out
./build/dev/apfs-poc slurp analyze \
  --device <diskXsY> \
  --source auto \
  --task directory-structure
```

如需限制 current-view root selection，可在分析命令上显式加 timeout：

```bash
./build/dev/apfs-poc slurp analyze \
  --device <diskXsY> \
  --source auto \
  --task directory-structure \
  --timeout 120 \
  --max-current-view-reachable-nodes 2000000 \
  --max-live-supplement-lookups 8192
```

如果只想强制看 `lower-t` fallback 路径，也可以显式指定 source：

```bash
./build/dev/apfs-poc slurp analyze \
  --device <diskXsY> \
  --source lower-t \
  --task directory-structure
```

来源规则：

- 优先复用已有 `slurp -T` source artifact。
- 缺 matching fsroot index 时自动构建 index。
- `-T` current-view 没有目录项时 fallback 到 `slurp -t`。
- `slurp analyze` 不会自己运行 helper；缺 source 时应先跑 `slurp acquire`。
- 最终结果只来自 APFS tree current-view，不来自挂载目录遍历。

建议检查：

```bash
jq '{
  status,
  source_mode,
  index_reuse_mode,
  source_output_directory,
  flat_paths: {
    status: .flat_paths.status,
    partial: .flat_paths.partial,
    partial_reason: .flat_paths.partial_reason,
    item_count: .flat_paths.item_count
  },
  directory_structure: {
    source_mode: .directory_structure.source_mode,
    item_count: .directory_structure.flat_paths.item_count
  }
}' data/apfs-research/apfs-api-APFSVolumeUnlockUnlockRecordWithOptions-<diskXsY>-encrypted-volume-directory-structure.json
```

公共结果面：

- `directory_structure.flat_paths`
- 顶层兼容面 `flat_paths`
- `directory_structure.diagnostics` 记录 selected root、index reuse、current-view 诊断。

## 7. cross-source study

命令：

```bash
./build/dev/apfs-poc slurp analyze \
  --device <diskXsY> \
  --source auto \
  --task cross-source
```

建议检查：

```bash
jq '{
  status,
  cross_source_study
}' data/apfs-research/apfs-api-APFSVolumeUnlockUnlockRecordWithOptions-<diskXsY>-encrypted-root-tree-slurp-fsroot-cross-source-study.json
```

重点比较：

- `comparable_source_count`
- unresolved child 数量差异
- flat path item count 差异
- selected root `oid/xid` 漂移

## 判断 artifact 时的原则

1. 优先看 slurp / helper artifact 顶层 `status`，或 `ondisk parse` artifact 顶层 `status`。
2. `blocked` 不等于没产出；很多研究场景虽然 blocked，但仍提供了有用诊断证据。
3. 对 helper 路线，不要只看 helper exit code。要同时看：
   - 是否生成 sparsebundle / stdout frame
   - direct root lookup
   - metadata presence signal
   - downstream current-view / namespace 分析
4. 对目录结构场景，优先看 `directory_structure.flat_paths`；`partial=true` 是可审计的不确定性，不等于命令失败。

## 文档联动

- 路线和边界说明见 [未加密 On-Disk 解析路径](apfs-ondisk-path.md)
- 私有 API / helper 角色见 [私有 API 与 Apple Helper 路线](apfs-private-api-and-helpers.md)
- 加密研究结论见 [加密 APFS 研究现状](apfs-encrypted-research-status.md)
- 源码结构见 [源码架构](apfs-source-architecture.md)
