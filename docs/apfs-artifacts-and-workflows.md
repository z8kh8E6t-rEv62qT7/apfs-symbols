# Artifact 与常用工作流

## artifact 目录

默认目录：

```text
data/apfs-research/
```

这个目录是当前项目最重要的证据层。很多命令在运行中就会不断覆盖写同一个 artifact，用来记录 checkpoint 和中间状态，所以排查问题时不要只看 stdout。

接口和 scenario 的完整清单见 [接口全索引](apfs-interface-index.md)。

## 命名规则

### `parse-ondisk`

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

### `inspect`

```text
inspect-<device>.json
```

### `stats`

```text
stats-<device>.json
```

### `apfs-api`

```text
apfs-api-<symbol>-<device>-<scenario>.json
```

示例：

```text
apfs-api-APFSVolumeUnlockUnlockRecordWithOptions-disk6s2-encrypted-root-tree-slurp-v-helper-probe.json
apfs-api-APFSVolumeUnlockUnlockRecordWithOptions-disk6s2-encrypted-root-tree-slurp-stdout-recon.json
apfs-api-APFSVolumeUnlockUnlockRecordWithOptions-disk6s2-encrypted-root-tree-slurp-fsroot-cross-source-study.json
apfs-api-APFSVolumeUnlockUnlockRecordWithOptions-disk6s2-encrypted-volume-directory-structure.json
```

### 参数错误 / 组合错误

少量通用错误会写成固定名：

- `apfs-api-invalid-scenario.json`
- `apfs-api-invalid-symbol.json`
- `apfs-api-invalid-combination.json`

## 常用工作流

## 1. 未加密 volume 路径恢复

命令：

```bash
./build/apfs-poc parse-ondisk --device <diskXsY>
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
    flat_paths_status: .root_tree.flat_paths.status
  }]
}' data/apfs-research/parse-ondisk-<diskXsY>.json
```

如果是 live volume 成功回退到 container，通常会看到：

- `parser_mode = "ondisk-2A-volume-via-container"`
- 目标卷 `root_tree.flat_paths.status = "ok"`

## 2. container 输入回归

命令：

```bash
./build/apfs-poc parse-ondisk --device <diskX>
```

检查点：

- 应保留 container 模式
- 不应出现 volume flat path 输出作为成功信号

## 3. `slurpAPFSMeta` helper probe

示例：

```bash
sudo ./build/apfs-poc apfs-api \
  --name APFSVolumeUnlockUnlockRecordWithOptions \
  --device <diskXsY> \
  --scenario encrypted-root-tree-slurp-v-helper-probe \
  --password-literal '<password>'
```

建议检查：

```bash
jq '.runtime_case.parsed_child_result | {
  status,
  blocked_reason,
  helper_attempts,
  direct_root_tree_lookup,
  metadata_presence_signal
}' data/apfs-research/apfs-api-APFSVolumeUnlockUnlockRecordWithOptions-<diskXsY>-encrypted-root-tree-slurp-v-helper-probe.json
```

## 4. stdout recon

示例：

```bash
sudo ./build/apfs-poc apfs-api \
  --name APFSVolumeUnlockUnlockRecordWithOptions \
  --device <diskXsY> \
  --scenario encrypted-root-tree-slurp-stdout-recon \
  --password-literal '<password>'
```

建议检查：

```bash
jq '.runtime_case.parsed_child_result | {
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

## 6. 加密目录结构公共输出

命令：

```bash
./build/apfs-poc apfs-api \
  --name APFSVolumeUnlockUnlockRecordWithOptions \
  --device <diskXsY> \
  --scenario encrypted-volume-directory-structure \
  [--password-literal '<password>']
```

来源规则：

- 优先复用已有 `slurp -T` source artifact。
- 缺 matching fsroot index 时自动构建 index。
- `-T` current-view 没有目录项时 fallback 到 `slurp -t`。
- 最终结果只来自 APFS tree current-view，不来自挂载目录遍历。

建议检查：

```bash
jq '.runtime_case.parsed_child_result | {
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
./build/apfs-poc apfs-api \
  --name APFSVolumeUnlockUnlockRecordWithOptions \
  --device <diskXsY> \
  --scenario encrypted-root-tree-slurp-fsroot-cross-source-study
```

建议检查：

```bash
jq '.runtime_case.parsed_child_result | {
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

1. 优先看 `runtime_case.parsed_child_result.status` 或 `parse-ondisk` 顶层 `status`。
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
