# APFS POC

`apfs-poc` 是这个仓库里专门做 APFS 机制研究、on-disk 解析和私有 API / helper 实验的工具集合。它不是面向生产的通用库，而是围绕真实设备、artifact 落盘、能力边界验证来组织的研究型可执行程序。

当前根入口命令只有一个二进制：

```bash
./build/apfs-poc probe
./build/apfs-poc parse-ondisk --device <disk-or-image>
./build/apfs-poc inspect --device <disk>
./build/apfs-poc stats --device <disk>
./build/apfs-poc apfs-api --name <symbol> --device <disk> --scenario <scenario> [--password-literal <string>]
```

运行产物默认写到 `data/apfs-research/`。文档里的结论、状态和工作流都以这些 artifact 为准，而不是只看命令 stdout。

## 当前能力矩阵摘要

| 路线 | 当前状态 | 说明 |
| --- | --- | --- |
| 未加密 APFS container on-disk 解析 | `ok` | `parse-ondisk` 保持 container-first 模型，能解析 container / volume / omap / tree summary。 |
| 未加密 live volume `volume_via_container` | `ok` | 当输入是 live volume 设备时，会反解所属 container，并只对目标未加密卷生成 `root_tree.flat_paths`。 |
| container 输入生成 `flat_paths` | `blocked` | 这是明确边界。container 模式保留摘要，不生成 `flat_paths`。 |
| 加密 volume 直接 on-disk `root_tree` | `blocked` | 现有 `parse-ondisk` 不会自动绕过加密 root tree。 |
| APFS.framework 只读探针 | `partial` | 已经沉淀出 `stats`、`inspect`、`apfs-api` 多类只读 / 隔离探针，但很多接口仍受权限、执行上下文或 ABI 未完全恢复限制。 |
| `slurpAPFSMeta` sparsebundle / stdout helper 路线 | `partial` | 能拿到大量 metadata signal，也能做 fs_tree leaf harvest / current-view / cross-source 分析，但目标加密 root tree block 仍不可直接解析。 |
| 加密 APFS 目录结构恢复 | `partial` | `encrypted-volume-directory-structure` 只从 `slurpAPFSMeta` 产物、fsroot index 和 APFS tree current-view 输出 normalized `directory_structure.flat_paths`，不遍历挂载目录，也不读文件内容。 |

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
