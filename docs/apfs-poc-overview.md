# APFS POC 总览

## 目标

`apfs-poc` 的目标不是封装一个稳定 SDK，而是把 APFS 研究过程变成可以重复运行、可以落盘、可以交叉验证的工具链。核心关注点有三类：

1. 未加密 APFS 的 on-disk 结构解析。
2. APFS 私有 API、系统 helper 和 live 运行时边界验证。
3. 加密 APFS 在 helper 输出上的离线 metadata / `fs_tree` 恢复实验。

接口和场景名称以 [接口全索引](apfs-interface-index.md) 为准；源码模块职责以 [源码架构](apfs-source-architecture.md) 为准。

## 非目标

- 不是生产级 APFS 库。
- 不承诺私有 API ABI 稳定。
- 不把加密卷 path 恢复伪装成“已经完全可读”。
- 不把单次命令 stdout 当成最终证据；正常执行和运行期结果的 stdout 只给 `artifact_path` 和短摘要，所有关键结果都要求 artifact 落盘。CLI usage / 参数解析错误不落 artifact，只输出 `error:` / `usage:`。

## 主要组件

### `ondisk parse`

职责：

- 从 raw container 或 raw volume 输入出发，解析 APFS on-disk metadata。
- 保持 container-first 解析模型。
- 在 `volume_via_container` 模式下，为单个目标未加密卷构建 `root_tree.flat_paths`。

边界：

- container 输入不生成 `flat_paths`。
- 加密 root tree 不自动解密。

详见 [未加密 On-Disk 解析路径](apfs-ondisk-path.md)。

### `directory_structure`

职责：

- 为未加密和加密目录结果提供统一的 normalized flat path 形状。
- 将 APFS tree current-view 的 inode / directory record 结果归一化为轻量 `directory_structure.flat_paths.items[]`。
- 保持 `directory` / `file` / `symlink` / `other` 四类 `kind`。

边界：

- 加密卷目录结构不使用挂载点遍历作为结果来源。
- `symlink_target` 字段当前保持 `null`，不通过文件系统读取补全。
- 不读取文件内容。

### `api run` / `helper` / `slurp`

职责：

- `api run` 只负责 APFS.framework 私有符号和相关 ABI 假设探针。
- `helper` 负责 Apple-signed helper / oracle 边界。
- `slurp acquire` 与 `slurp analyze` 把 acquisition 和 artifact analysis 明确拆开。
- 将 live / risky 调用放进隔离子进程。
- 统一把结果写成 `data/apfs-research/apfs-api-*.json` artifact。

重点场景包括：

- APFS.framework 只读 ABI 探针。
- `slurpAPFSMeta` sparsebundle / stdout acquisition。
- 加密卷 `fs_tree` index build、leaf harvest、current-view、private namespace、cross-source 研究。
- `slurp analyze --task directory-structure` tree-only 目录结构输出。

详见 [私有 API 与 Apple Helper 路线](apfs-private-api-and-helpers.md) 与 [加密 APFS 研究现状](apfs-encrypted-research-status.md)。

### `device inspect`

职责：

- 读取设备、挂载、framework probe 等只读上下文。
- 输出轻量环境与能力判断 artifact。

### `device stats`

职责：

- 围绕 `APFSStatisticsProcessContainer` 等接口做 container 统计路径探针。
- 当前更多承担 ABI / 权限验证角色，而不是稳定输出统计结果。

### `host probe`

职责：

- 输出当前主机上的基础探测结果和工具可用性摘要。

## artifact 目录

所有主要运行产物默认写入：

```text
data/apfs-research/
```

也可以用全局 CLI 参数覆盖本次运行目录：

```bash
./build/dev/apfs-poc --artifact-dir /tmp/apfs-poc-artifacts host probe
```

当前常见命名模式：

- `parse-ondisk-<device>.json`
- `inspect-<device>.json`
- `stats-<device>.json`
- `apfs-api-<symbol>-<device>-<scenario>.json`
- `directory_structure.flat_paths` 外层结果，出现在 `slurp analyze --task directory-structure` 对应 artifact 中。
- 少量参数错误或组合错误的专用 artifact，例如：
  - `apfs-api-invalid-scenario.json`
  - `apfs-api-invalid-symbol.json`
  - `apfs-api-invalid-combination.json`

详见 [Artifact 与常用工作流](apfs-artifacts-and-workflows.md)。

## 当前整体状态

### 未加密路径

- `ondisk parse` 已能处理 live volume 输入回退到 container 反解。
- 未加密目标卷可在 `root_tree.flat_paths` 下输出排序后的 flat path list。

### 加密路径

- 直接命中目标加密 `root_tree` block 仍然失败。
- `slurpAPFSMeta` 输出已经足够支撑离线 `fs_tree` index、leaf 扫描与 current-view 分析。
- `slurp analyze --source auto --task directory-structure` 优先复用 / 构建 `slurp -T` fsroot index，再从 index 跑 current-view；必要时 fallback 到 `slurp -t`。
- 因此，加密目录恢复目前是“基于 helper 输出的 best-effort APFS tree 视图”，不是“已拿到完整 live decrypted root tree”。

## 推荐使用方式

1. 先用 `host probe` / `device inspect` / `device stats` 确认主机、设备和框架上下文。
2. 对未加密卷，用 `ondisk parse --device <volume>` 或 `ondisk parse --device <container>`。
3. 对加密卷，先用 `slurp acquire` 生成 source artifact，再跑 `slurp analyze` 的离线分析 task。
4. 如果目标是统一目录结构输出，用 `slurp analyze --source auto --task directory-structure`，并以 `directory_structure.flat_paths` 为公共结果面。

`--timeout <seconds>` 只在需要时显式加到 `ondisk parse`、`slurp acquire` 或 `slurp analyze`。不传时没有默认 timeout。`ondisk parse`、`slurp acquire` 和 `slurp analyze` 默认只在结束时写 artifact；需要运行中 checkpoint 诊断时显式加 `--checkpoint true`。未加密大卷如果撞到默认 `1000000` node traversal cap，可用 `--max-traversal-nodes <n|unlimited>` 显式调整；cap 命中后 fsroot 路径会尽量以 `ok + partial` 形式输出。其他完整性上限包括 checkpoint descriptor blocks（默认 `16384`）、OMAP depth（默认 `256`）、slurp current-view reachable nodes（默认 `1000000`）和 live supplement lookups（默认 `4096`），都通过显式 CLI 调整。

## 相关文档

- [接口全索引](apfs-interface-index.md)
- [源码架构](apfs-source-architecture.md)
- [未加密 On-Disk 解析路径](apfs-ondisk-path.md)
- [私有 API 与 Apple Helper 路线](apfs-private-api-and-helpers.md)
- [加密 APFS 研究现状](apfs-encrypted-research-status.md)
- [Artifact 与常用工作流](apfs-artifacts-and-workflows.md)
