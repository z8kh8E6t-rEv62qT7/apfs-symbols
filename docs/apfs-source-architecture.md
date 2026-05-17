# APFS POC 源码架构

本文记录当前 APFS POC 的源码分层和维护边界。它对应重构后的语义化编译单元；旧的机械编号拆分文件名不再是有效架构描述。

## 1. 顶层结构

核心入口：

- `src/main.cpp`：进程入口，调用 command dispatcher。
- `src/command.cpp` / `src/command.h`：解析新分域 CLI，构造 `ProbeContext`，并把 `ondisk`、`device`、`api`、`helper`、`slurp` 分发到对应模块。
- `src/slurp_registry.cpp` / `src/slurp_registry.h`：slurp `mode/source/task` 的单一主表；公共 CLI 名称、legacy scenario 兼容关系和 source capability 只允许从这里定义。
- `src/json.cpp` / `src/json.h`：项目内 JSON value、parse、serialize。
- `src/probe_util.cpp` / `src/probe_util.h`：artifact、路径状态、时间、指针 / signal JSON 等通用工具。
- `src/external_command.cpp` / `src/external_command.h`：Apple helper subprocess runner，负责 timeout、capture limit、stdin / fd delivery。

维护规则：

- 源文件按语义拆分，目标是所有 `.cpp` 保持在 1000 行以内。
- 公共接口只放在少数公开头文件；大多数 helper 留在 internal API。
- 新增能力优先沉到现有语义模块，避免重新堆出一个巨型 `probe.cpp` 或 `ondisk.cpp`。
- slurp 的 `mode/source/task` 字符串只允许出现在 registry 和文档；其他模块必须通过 typed key 或 descriptor 间接访问。

## 2. On-disk 解析层

公开入口：

- `src/ondisk.h`
- `src/ondisk.cpp`

内部类型与 API：

- `src/ondisk_types.h`：APFS on-disk 数据结构、解析中间类型、tree / OMAP / fsroot 数据模型。
- `src/ondisk_internal.h`：聚合 internal include。
- `src/ondisk_internal_api.h`：跨编译单元使用的 internal 函数声明。

语义模块：

| 文件 | 职责 |
| --- | --- |
| `src/ondisk_util.cpp` | 基础工具、artifact 写入、字节序、UUID、字符串 / path helper。 |
| `src/ondisk_mounted_volume.cpp` | mounted APFS volume 枚举、设备 alias、volume UUID fallback、metadata crypto assessment。 |
| `src/ondisk_object_core.cpp` | APFS object header、checksum、object type / storage type 名称、基础校验。 |
| `src/ondisk_object_parse.cpp` | NXSB、checkpoint map、OMAP descriptor、volume superblock、btree node、inode / drec JSON 等解析和序列化。 |
| `src/ondisk_tree_fsroot.cpp` | OMAP lookup、tree traversal、fsroot record collect、flat path list 构建。 |
| `src/ondisk_container_resolve.cpp` | container parse context、volume UUID -> container reverse resolve、raw disk candidate 枚举。 |
| `src/ondisk_checkpoint_select.cpp` | latest checkpoint selection。 |
| `src/ondisk_parse_command.cpp` | `ondisk parse` 命令的 artifact、diagnostics、volume/container 模式 orchestration。 |
| `src/ondisk_live_volume_probe.cpp` | live volume root-tree 定位，供 encrypted helper bridge / slurp 分析复用。 |
| `src/ondisk_slurp_index_codec.cpp` | slurp fsroot index v4 主 artifact 与 NDJSON sidecar 编解码。 |
| `src/ondisk_slurp_leaf_harvest.cpp` | sparsebundle / linear image leaf scan、inode / drec harvest、provenance 基础。 |
| `src/ondisk_slurp_current_view.cpp` | root candidate 选择、reachable leaf paddr 过滤、current-view、private namespace study、live supplement。 |

设计边界：

- `ondisk parse` 保持 container-first。
- container 输入不生成 `flat_paths`。
- 未加密 live volume 可以通过 `volume_via_container` 输出 `root_tree.flat_paths`。
- 加密 root tree 在 `ondisk parse` 中保持 blocked，不自动调用 helper。

## 3. Probe / APFS.framework 层

公开入口：

- `src/probe.h`
- `src/probe.cpp`

内部类型与 API：

- `src/probe_core_types.h`：APFS.framework 函数指针类型、scenario 相关 enum、IOKit RAII、helper path 常量。
- `src/probe_internal.h`：聚合 internal include。
- `src/probe_internal_api.h`：跨 probe 编译单元的 internal 函数声明。
- `src/probe_internal_types.h`：当前转发到 `probe_slurp_types.h`，用于保持 slurp 类型边界。
- `src/apfs_api_scenario.cpp` / `src/apfs_api_scenario.h`：legacy internal scenario 名称、匹配规则、密码需求、helper hypothesis 分类。

语义模块：

| 文件 | 职责 |
| --- | --- |
| `src/probe_framework_hypotheses.cpp` | APFS.framework session、symbol parser、scenario/API 匹配、ABI hypothesis JSON。 |
| `src/probe_apfs_api_dispatch.cpp` | `api run` / internal `api-case` runtime dispatch、隔离子进程包装、stream scenario。 |
| `src/probe_inspect_abi.cpp` | `api abi-matrix` 相关 framework / device / ABI inventory。 |
| `src/probe_iokit_volume_create.cpp` | AppleAPFSContainer service resolve、APFSStatisticsProcessContainer、volume create dry-run key 解析。 |
| `src/probe_apfs_argument_variants.cpp` | APFS API 参数形态枚举。 |
| `src/probe_cf_binary_util.cpp` | CoreFoundation 和二进制 helper 工具。 |
| `src/probe_payload_firmlink_stream.cpp` | payload、firmlink、stream 相关 probe。 |
| `src/probe_unlock_hypotheses.cpp` | unlock / VEK / slurp helper 场景的 hypothesis 文案。 |
| `src/probe_unlock_record_der.cpp` | unlock record DER 解析。 |
| `src/probe_unlock_record_read.cpp` | `APFSVolumeGetUnlockRecord` / unlock record state probe。 |
| `src/probe_unlock_live_probe.cpp` | live unlock probe。 |
| `src/probe_unlock_live_bridge.cpp` | fsck oracle 和 encrypted live bridge 入口。 |
| `src/probe_volume_info_vek_unlock_list.cpp` | volume info、VEK state、unlock record UUID list。 |
| `src/probe_encrypted_bridge.cpp` | helper path survey、slurp-like crypto I/O bridge、Apple helper capability 分类。 |

边界：

- 私有 APFS.framework ABI 不视为稳定 SDK。
- 可能 crash 或 live unlock 的路径通过 isolated subprocess 执行。
- 有副作用的 API 只做 symbol / dry-run，除非场景明确允许。

## 4. `slurpAPFSMeta` / 加密 fsroot 分析层

类型和 source artifact：

- `src/probe_slurp_types.h`
- `src/probe_slurp_artifacts.cpp`

helper runner 与产物解释：

| 文件 | 职责 |
| --- | --- |
| `src/probe_slurp_helper_runner.cpp` | 执行 `slurpAPFSMeta`，记录 timeout、stdout/stderr、输出目录、sparsebundle / stdout / raw-output recon。 |
| `src/slurp_registry.cpp` | slurp public CLI 主表、source capability、legacy scenario -> replacement command 收敛点。 |
| `src/probe_slurp_output_analysis.cpp` | source-path survey、static usage hints、existing artifacts 摘要。 |
| `src/probe_slurp_fsroot_upper_t.cpp` | `-T` / 部分 `-t` fsroot index、leaf harvest、provenance、current-view、private namespace。 |
| `src/probe_slurp_fsroot_variants.cpp` | `-t`、`-T + -U`、`-t + -U` 变体和 fsck oracle。 |
| `src/probe_slurp_cross_source.cpp` | fsroot cross-source study 和 acquisition cross-source study。 |

数据流：

```text
slurpAPFSMeta helper artifact
  -> source artifact loader
  -> fsroot index build
  -> current-view / leaf harvest / provenance / private namespace
  -> cross-source study
```

边界：

- `slurpAPFSMeta` 是加密 metadata acquisition helper，不是最终目录 schema。
- `upper-t` 是 `slurp analyze --task directory-structure` 的优先 source，`lower-t` 是 fallback。
- `-U`、`-g`、`-s`、`-r` 是研究场景，不进入主目录结构场景。

## 5. 加密目录结构层

相关文件：

- `src/directory_structure.cpp`
- `src/directory_structure.h`
- `src/probe_encrypted_directory_structure.cpp`

职责：

- 提供统一 `directory_structure.flat_paths` 外层。
- 将 APFS tree current-view 的 `flat_paths` 归一化为轻量目录项 schema。
- 在缺 index 时自动构建 matching fsroot index。
- 优先复用 `slurp -T` source，必要时生成 live `-T` source；若无目录项，再尝试 `slurp -t`。

结果来源约束：

- 最终 `items[]` 只能来自 APFS tree current-view。
- mounted volume lookup 只能用于定位 source，不能生成目录项。
- 不读取文件内容。
- `partial=true` 是可接受结果，表示 unresolved child、selection timeout、fallback 或 normalization skip 等不确定性。

## 6. Normalized directory schema

内部结构是 `NormalizedDirectoryStructureItem`，对外 JSON 形状由 `directory_structure.h` 的 helper 生成。

稳定字段：

- `path`
- `parent_path`
- `name`
- `kind`
- `inode_id`
- `size`
- `symlink_target`
- `source_mode`

`kind` 只使用：

- `directory`
- `file`
- `symlink`
- `other`

当前 `symlink_target` 没有稳定 APFS tree 来源时保持 `null`，不会通过挂载文件系统读取补全。

## 7. Artifact 与 checkpoint 规则

- command stdout 对正常执行和运行期结果只输出 `artifact_path` 和短摘要，不再直接输出完整 JSON。
- CLI usage / 参数解析错误不写 artifact，stdout 只输出 `error:` 和 `usage:`，stderr 保持安静。
- command stderr 只在运行期 `blocked`、`partial`、`timeout`、`error` 等非正常情况下输出重点摘要。
- artifact 目录默认是 `data/apfs-research/`，也可由全局 CLI `--artifact-dir <dir>` 指定；该目录同时承载同目录 sidecar。
- `slurp acquire --slurp-output-dir <dir>` 只控制 Apple helper acquisition 的 run-root 父目录；它与 JSON artifact / sidecar 目录分离。
- 需要长时间运行的场景应在最终 artifact 中保留 `status` / `phase` / stage log；`ondisk parse`、`slurp acquire` 和 `slurp analyze` 默认只最终写一次，只有 `--checkpoint true` 才运行中覆盖写 JSON artifact。
- timeout 必须来自显式 CLI `--timeout <seconds>`；不传时不允许设置隐式默认 deadline，artifact 应写 `timeout_enabled=false`。
- `ondisk parse` tree traversal cap 必须来自 context 配置；默认 `1000000`，`unlimited` 只用于用户明确选择的实验运行。fsroot collect 撞 cap 时应尽量输出 `ok + partial` 的 root-reachable path list，而不是把已解出的 inode / drec 全部丢弃。
- 其他影响完整性的 cap 也必须来自显式 CLI/context：checkpoint descriptor blocks 默认 `16384`、OMAP lookup depth 默认 `256`、slurp current-view reachable nodes 默认 `1000000`、live supplement lookups 默认 `4096`。诊断 sample / preview / capture 上限只控制 artifact 体积，不和这些完整性上限混在一起。
- helper runner 必须记录 timeout、terminated、killed、exit code、stdout/stderr preview、输出文件清单。
- `ondisk parse` timeout 是 cooperative deadline，只在解析边界和 progress callback 中检查，不负责硬杀单次 block read；最终 artifact 写 `checkpoint_enabled` 说明是否启用了运行中 checkpoint。
- index/current-view 路线优先复用 matching v4 sidecar index，避免每次全量扫描 helper 输出。
- fsroot index build 使用 band `size + mtime` manifest 做增量复用；不可用或缺少 sidecar 的 index 需要重建。
- current-view candidate 评估从 `source_paddr -> inode/drec versions` 索引取 reachable leaf 记录，避免每个 root candidate 重复全量过滤。

## 8. 文档同步规则

以下变化必须同步更新文档：

- 新 command 或 CLI option。
- 新 `api run --scenario` 或 `slurp analyze --task` / `slurp acquire --mode`。
- 新 `--name <symbol>` 支持。
- 新 Apple helper path 或 helper flag。
- 新 artifact 顶层 shape。
- 新公共头文件接口。
- 新源码编译单元或模块职责迁移。
