# APFS POC

`apfs-poc` 是这个仓库里专门做 APFS 机制研究、on-disk 解析和私有 API / helper 实验的工具集合。它不是面向生产的通用库，而是围绕真实设备、artifact 落盘、能力边界验证来组织的研究型可执行程序。

## 开发构建

APFS POC 主程序和附带工具通过 `pkg-config` 查找 `yyjson`，用来构建纯 C artifact 导出器：

```bash
brew install pkg-config yyjson
```

推荐开发构建使用仓库内的 `dev` CMake preset。它使用 `Ninja`，输出目录固定为 `build/dev`，构建类型为 `RelWithDebInfo`：

```bash
cmake --preset dev
cmake --build --preset dev
```

当前根入口命令只有一个二进制，开发构建后的路径是 `build/dev/apfs-poc`：

```bash
./build/dev/apfs-poc [--artifact-dir <dir>] host probe
./build/dev/apfs-poc [--artifact-dir <dir>] ondisk parse --device <disk-or-image> [--timeout <seconds>] [--checkpoint true|false] [--max-traversal-nodes <n|unlimited>] [--max-checkpoint-descriptor-blocks <n|unlimited>] [--max-omap-depth <n>]
./build/dev/apfs-poc [--artifact-dir <dir>] device inspect --device <disk>
./build/dev/apfs-poc [--artifact-dir <dir>] device stats --device <disk>
./build/dev/apfs-poc [--artifact-dir <dir>] api run --symbol <symbol> --device <disk> --scenario <scenario> [--password-literal <string>]
./build/dev/apfs-poc [--artifact-dir <dir>] api abi-matrix --symbol <symbol> --device <disk> --arg1-kind <kind> --arg1-value <value> --arg2-kind <kind>
./build/dev/apfs-poc [--artifact-dir <dir>] helper survey --device <disk>
./build/dev/apfs-poc [--artifact-dir <dir>] helper fsck-oracle --device <disk> --password-literal '<password>'
./build/dev/apfs-poc [--artifact-dir <dir>] slurp acquire --device <disk> --mode <mode> [--password-literal '<password>'] [--timeout <seconds>] [--checkpoint true|false] [--slurp-output-dir <dir>]
./build/dev/apfs-poc [--artifact-dir <dir>] slurp analyze --device <disk> --source <source> --task <task> [--timeout <seconds>] [--checkpoint true|false] [--max-current-view-reachable-nodes <n|unlimited>] [--max-live-supplement-lookups <n|unlimited>]
```

另有一个独立纯 C artifact 转换工具，用于把 `parse-ondisk-*.json` 导出为纯文本文件/目录列表：

```bash
./build/dev/apfs-parse-flatlist --input <parse-ondisk.json> [--output <paths.txt>]
```

输出格式固定为 `kind<TAB>path`，包含 `directory`、`file` 和 `symlink` 项；不读取 APFS 设备、不需要 root。

运行产物默认写到 `data/apfs-research/`。完整机器可读结果统一以这些 artifact 为准；命令 `stdout` 现在只输出 `artifact_path` 和短摘要，`stderr` 只在 `blocked`、`partial`、`timeout`、`error` 等非正常情况下输出重点提示。CLI usage / 参数解析错误是例外：这类错误不写 artifact，只在 stdout 输出 `error:` 和 `usage:`。

`--artifact-dir <dir>` 是全局参数，必须放在 command 之前。它只改变 APFS POC 自己的 artifact / sidecar 输出目录；`slurpAPFSMeta` helper 的 acquisition 产物目录单独由 `slurp acquire --slurp-output-dir <dir>` 控制。

`--slurp-output-dir <dir>` 只属于 `slurp acquire`。它指定 helper run root 的父目录，实际产物仍会写到 `<dir>/apfs-poc-slurp-<device>-<pid>-<time>/...`；不传时继续使用 `/private/tmp/apfs-poc-slurp-*`。

`--timeout <seconds>` 是显式 opt-in：只有 `ondisk parse`、`slurp acquire`、`slurp analyze` 支持它，且必须是正整数秒。不传 `--timeout` 时不会设置默认 deadline；长时间 helper、current-view selection 或 on-disk traversal 会继续运行，并在 artifact 中标记 `timeout_enabled=false`。

`ondisk parse`、`slurp acquire` 和 `slurp analyze` 默认只在结束时写一次完整 artifact，以避免长时间任务反复覆盖 JSON 造成大量磁盘写入。需要运行中诊断 checkpoint 时，显式加 `--checkpoint true`；`slurp` 的 `--checkpoint false` 只减少 JSON checkpoint 写入，不减少 `slurpAPFSMeta` 自己生成 sparsebundle / helper 输出的写入。

`ondisk parse --max-traversal-nodes <n|unlimited>` 控制 APFS tree traversal 的节点保护上限。默认是 `1000000`；撞到上限时，未加密 volume 的 `root_tree.flat_paths` 会尽量输出已 root-reachable 的 `ok + partial` 结果，并在 artifact 中标记 `traversal_node_cap_hit=true`。`unlimited` 是实验模式，建议同时配合 `--timeout`。

完整性相关上限都必须显式通过 CLI 调整。`ondisk parse` 还支持 `--max-checkpoint-descriptor-blocks <n|unlimited>`（默认 `16384`）和 `--max-omap-depth <n>`（默认 `256`，不支持 `unlimited`）。`slurp analyze` 支持 `--max-current-view-reachable-nodes <n|unlimited>`（默认 `1000000`）和 `--max-live-supplement-lookups <n|unlimited>`（默认 `4096`）。这些上限可能影响能否完整走到 APFS tree / directory 结果；stdout/stderr preview、sample 数量、helper capture 这类只影响 artifact 大小的上限不属于完整性上限。

## 快速示例与权限

通常不需要 root 的命令：

```bash
./build/dev/apfs-poc host probe
./build/dev/apfs-poc --artifact-dir /tmp/apfs-poc-artifacts host probe
./build/dev/apfs-poc slurp analyze \
  --device <diskXsY> \
  --source auto \
  --task cross-source
./build/dev/apfs-poc slurp analyze \
  --device <diskXsY> \
  --source auto \
  --task directory-structure
```

通常需要或建议 root 的命令：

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

`root` 只是 macOS raw device / helper 调用的 OS 权限条件，不等于本进程拥有 Apple private entitlement。`slurpAPFSMeta` / `fsck_apfs` 路线依赖 Apple-signed helper；加密目录结构输出仍只来自 APFS tree current-view，不来自挂载点遍历。

挂载状态本身不是目录结构结果来源：未加密 raw APFS tree 读取不要求先卸载，关键是 raw device 或 image 可读；加密目录结构主线也不会读取挂载目录项。挂载最多用于 volume UUID 定位、系统状态辅助和人工对照，非挂载则更适合 `fsck_apfs` 这类检查型 oracle 或需要稳定 raw metadata 视图的场景。

## 当前能力矩阵摘要

| 路线 | 当前状态 | 说明 |
| --- | --- | --- |
| 未加密 APFS container on-disk 解析 | `ok` | `ondisk parse` 保持 container-first 模型，能解析 container / volume / omap / tree summary。 |
| 未加密 live volume `volume_via_container` | `ok` | 当输入是 live volume 设备时，会反解所属 container，并只对目标未加密卷生成 `root_tree.flat_paths`。 |
| container 输入生成 `flat_paths` | `blocked` | 这是明确边界。container 模式保留摘要，不生成 `flat_paths`。 |
| 加密 volume 直接 on-disk `root_tree` | `blocked` | 现有 `ondisk parse` 不会自动绕过加密 root tree。 |
| APFS.framework 只读探针 | `partial` | 已经沉淀出 `device stats`、`device inspect`、`api run` 多类只读 / 隔离探针，但很多接口仍受权限、执行上下文或 ABI 未完全恢复限制。 |
| `slurpAPFSMeta` sparsebundle / stdout helper 路线 | `partial` | 能拿到大量 metadata signal，也能做 v4 sidecar fsroot index、leaf harvest / current-view / cross-source 分析，但目标加密 root tree block 仍不可直接解析。 |
| 加密 APFS 目录结构恢复 | `partial` | `slurp analyze --source auto --task directory-structure` 只从 `slurpAPFSMeta` 产物、fsroot index 和 APFS tree current-view 输出 normalized `directory_structure.flat_paths`，不遍历挂载目录，也不读文件内容。 |

## 建议阅读顺序

1. [docs/apfs-poc-overview.md](docs/apfs-poc-overview.md)
2. [docs/apfs-interface-index.md](docs/apfs-interface-index.md)
3. [docs/apfs-source-architecture.md](docs/apfs-source-architecture.md)
4. [docs/apfs-ondisk-path.md](docs/apfs-ondisk-path.md)
5. [docs/apfs-private-api-and-helpers.md](docs/apfs-private-api-and-helpers.md)
6. [docs/apfs-encrypted-research-status.md](docs/apfs-encrypted-research-status.md)
7. [docs/apfs-artifacts-and-workflows.md](docs/apfs-artifacts-and-workflows.md)

## 文档导航

- [APFS POC 总览](docs/apfs-poc-overview.md)
- [接口全索引](docs/apfs-interface-index.md)
- [源码架构](docs/apfs-source-architecture.md)
- [未加密 On-Disk 解析路径](docs/apfs-ondisk-path.md)
- [私有 API 与 Apple Helper 路线](docs/apfs-private-api-and-helpers.md)
- [加密 APFS 研究现状](docs/apfs-encrypted-research-status.md)
- [Artifact 与常用工作流](docs/apfs-artifacts-and-workflows.md)

## 与仓库内其他文档的关系

- `macos_everything_project_overview.md` 是仓库里另一个主题的项目文档，这次不动。
- APFS 相关文档现在以本 `README.md` 和 `docs/` 为主入口。
