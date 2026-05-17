# APFS POC 接口全索引

本文是 APFS POC 的接口索引。它记录当前项目显式暴露、调用、侦察或作为 artifact 契约使用的接口面。若源码新增 command、scenario、helper 模式、artifact 形状或公共头文件函数，应同步更新本文。

## 1. CLI 接口

主二进制为：

```bash
./build/dev/apfs-poc [--artifact-dir <dir>] <command> [options]
```

当前公共 CLI：

| command | 形态 | 权限期望 | 用途 | 产物 |
| --- | --- | --- | --- | --- |
| `host probe` | `apfs-poc host probe` | 不需要 root。 | 检查 APFS.framework、sandbox、Apple helper 可用性。 | `probe-latest.json` |
| `ondisk parse` | `apfs-poc ondisk parse --device <disk-or-image> [--timeout <seconds>] [--checkpoint true\|false] [--max-traversal-nodes <n\|unlimited>] [--max-checkpoint-descriptor-blocks <n\|unlimited>] [--max-omap-depth <n>]` | 普通文件镜像不需要 root；live `/dev/disk*` / `/dev/rdisk*` 通常需要 root。 | 解析未加密 APFS container / live volume on-disk metadata。 | `parse-ondisk-<device>.json` |
| `device inspect` | `apfs-poc device inspect --device <disk>` | 可非 root 跑；raw device 读取和部分 APFS.framework 路径可能 blocked。 | 汇总设备、挂载、framework readonly probe 上下文。 | `inspect-<device>.json` |
| `device stats` | `apfs-poc device stats --device <disk>` | 可非 root 跑；container service / APFS.framework 权限路径可能 blocked。 | 探测 `APFSStatisticsProcessContainer` / container 统计路径。 | `stats-<device>.json` |
| `api run` | `apfs-poc api run --symbol <symbol> --device <disk> --scenario <scenario> [--password-literal <string>]` | readonly / APFS.framework probe 通常不需要 root；live unlock / bridge 场景通常需要 root。 | 只运行 APFS.framework / private API probe 类 scenario。 | `apfs-api-<symbol>-<device>-<scenario>.json` |
| `api abi-matrix` | `apfs-poc api abi-matrix --symbol <symbol> --device <disk> --arg1-kind <kind> --arg1-value <value> --arg2-kind <kind>` | 按对应 ABI 实验所触达接口决定。 | ABI 参数矩阵实验入口。 | `abi-matrix-experimental-<api>-<device>-<arg1-kind>-<arg2-kind>.json` |
| `helper survey` | `apfs-poc helper survey --device <disk>` | 通常不需要 root。 | 汇总 Apple helper / 系统进程 capability、entitlement 和 usage signal。 | `apfs-api-APFSVolumeUnlockUnlockRecordWithOptions-<device>-encrypted-helper-path-survey.json` |
| `helper fsck-oracle` | `apfs-poc helper fsck-oracle --device <disk> --password-literal <string>` | 通常需要 root。 | 调用 Apple-signed `fsck_apfs` 作为 crypto path oracle。 | `apfs-api-APFSVolumeUnlockUnlockRecordWithOptions-<device>-encrypted-root-tree-fsck-oracle.json` |
| `slurp acquire` | `apfs-poc slurp acquire --device <disk> --mode <mode> [--password-literal <string>] [--timeout <seconds>] [--checkpoint true\|false] [--slurp-output-dir <dir>]` | 通常需要 root。 | 只运行 `slurpAPFSMeta` helper / recon，生成 source artifact。 | `apfs-api-APFSVolumeUnlockUnlockRecordWithOptions-<device>-<legacy-scenario>.json` |
| `slurp analyze` | `apfs-poc slurp analyze --device <disk> --source <source> --task <task> [--timeout <seconds>] [--checkpoint true\|false] [--max-current-view-reachable-nodes <n\|unlimited>] [--max-live-supplement-lookups <n\|unlimited>]` | 通常不需要 root；只分析已有 artifact。 | 只解析已有 slurp source / fsroot index / current-view / cross-source artifact。 | `apfs-api-APFSVolumeUnlockUnlockRecordWithOptions-<device>-<legacy-scenario>.json` |
| `internal api-case` | `apfs-poc internal api-case --symbol <symbol> --device <disk> --scenario <scenario> [--password-literal <string>]` | 不作为普通用户入口。 | 隔离子进程内部 APFS API case 入口。 | `apfs-api-experimental-<symbol>-<device>-<scenario>.json` |

辅助可执行文件：

| tool | 形态 | 权限期望 | 用途 |
| --- | --- | --- | --- |
| `apfs-parse-flatlist` | `apfs-parse-flatlist --input <parse-ondisk.json> [--output <paths.txt>]` | 不需要 root。 | 纯 C / yyjson artifact 转换器，把 `parse-ondisk` JSON 中的 directory / file / symlink 项导出为 `kind<TAB>path` 纯文本行。 |

约束：

- 所有主要结果默认落到 `data/apfs-research/`。
- `--artifact-dir <dir>` 是全局参数，必须放在 command 前；相对路径按当前工作目录解析，目录不存在时自动创建。
- `--slurp-output-dir <dir>` 只在 `slurp acquire` 上合法；它控制 `slurpAPFSMeta` acquisition 产物父目录，不控制 JSON artifact。
- 顶层 CLI 的稳定契约是：正常执行和运行期结果在 `stdout` 写 `artifact_path` 和短摘要，`stderr` 只在 `blocked`、`partial`、`timeout`、`error` 时写重点摘要。
- CLI usage / 参数解析错误不写 artifact，不受 `--artifact-dir` 影响；stdout 只输出 `error:` 和 `usage:`，stderr 保持安静。
- `slurp acquire` 与 `slurp analyze` 已经拆开：前者负责 helper acquisition，后者只消费已有 source / index / analysis artifact。
- slurp 相关 `mode/source/task` 的 source of truth 是源码里的 slurp registry；文档只是它的人类可读镜像。
- `--password-literal` 只在需要现场 unlock / helper 读加密 metadata 的命令中必需；`slurp analyze` 不接受密码，也不会自己触发 helper。
- `--timeout <seconds>` 只在 `ondisk parse`、`slurp acquire`、`slurp analyze` 上生效；必须是正整数秒。不传时没有隐式默认 timeout，artifact 会写 `timeout_enabled=false`。
- `ondisk parse`、`slurp acquire`、`slurp analyze` 的 `--checkpoint true|false` 控制是否运行中覆盖写 JSON artifact；默认 `false`，只在最终写一次完整 artifact。对 `slurp acquire`，该参数不控制 `slurpAPFSMeta` 自己的 sparsebundle / image / stdout capture 写入。
- `ondisk parse --max-traversal-nodes <n|unlimited>` 控制 tree traversal 节点保护上限；默认 `1000000`。`unlimited` 只关闭 node cap，不关闭显式 `--timeout`。
- 完整性相关上限和诊断/预览上限分开：tree traversal、checkpoint descriptor scan、OMAP lookup depth、current-view reachability、live supplement lookup 会影响目录完整性，因此有显式 CLI；stdout/stderr capture、preview、sample bucket、文件清单截断只影响 artifact 体积，不属于本轮公共完整性控制。
- 文档中的设备名示例是占位符，不表示仓库依赖固定 `disk6`。
- `root` 只解决 macOS 设备节点和 helper 执行权限，不会给 `apfs-poc` 本进程增加 Apple private entitlement。
- 依赖 `slurpAPFSMeta` / `fsck_apfs` 的加密路线把 Apple-signed helper 当 acquisition / oracle 边界；最终目录结果仍由本项目解析 APFS tree current-view 得出。

### 1.1 Artifact 目录

默认 artifact 目录是仓库当前工作目录下的 `data/apfs-research/`。需要把结果写到其他位置时，使用全局参数：

```bash
./build/dev/apfs-poc --artifact-dir /tmp/apfs-poc-artifacts host probe
sudo ./build/dev/apfs-poc --artifact-dir /tmp/apfs-out ondisk parse --device <diskXsY> --timeout 600
```

`--artifact-dir` 只控制本项目写出的 JSON artifact 和同目录 sidecar，例如 fsroot index v4 的 `*.nodes.ndjson` / `*.inodes.ndjson` / `*.drecs.ndjson`。它不改变 `slurpAPFSMeta` helper 的 sparsebundle / image / raw recon 输出目录，也不迁移已有 `data/apfs-research/` 产物。

### 1.2 Slurp helper 输出目录

`slurp acquire` 另有专用参数：

```bash
sudo ./build/dev/apfs-poc slurp acquire \
  --device <diskXsY> \
  --mode upper-t \
  --password-literal '<password>' \
  --slurp-output-dir /tmp/apfs-slurp-out
```

`--slurp-output-dir <dir>` 是 helper run root 的父目录，不是直接传给 `slurpAPFSMeta -o` 的精确目录。实际目录仍由工具创建为：

```text
<dir>/apfs-poc-slurp-<device>-<pid>-<time>/
```

attempt 子目录保持现状，例如 `primary/`、`container_fallback/`。stdout recon 模式不会创建 sparsebundle 输出目录，但 artifact 仍记录 `slurp_output_parent_directory` 和 `slurp_output_parent_directory_explicit` 以便审计。

### 1.3 挂载状态与读取条件

挂载 / 非挂载是运行条件，不是统一数据来源。当前项目按读取层次区分：

| 路径 | 是否要求挂载 | 是否更适合非挂载 | 说明 |
| --- | --- | --- | --- |
| `ondisk parse` 未加密 raw APFS tree | 否。 | 不强制。 | 普通 image 和 live raw device 走同一只读 block I/O 模型；关键条件是 raw device / image 可读。live `/dev/disk*` / `/dev/rdisk*` 通常还需要 root。 |
| mounted APFS volume lookup | 是。 | 否。 | `getfsstat` / `getattrlist` 只用于从挂载表拿 volume UUID、mount context 和设备名，辅助 volume -> container 反解或 helper source 定位，不生成 path list。 |
| `slurp acquire` (`-T` / `-t`) | 不以挂载目录为结果来源。 | 不强制。 | 需要目标 volume、密码、Apple-signed helper crypto path，以及足够完整的 metadata 输出；产物再进入 fsroot index / current-view。 |
| `slurp analyze` | 否。 | 无差别。 | 只读取已有 JSON artifact、sparsebundle 或 index；不需要 root，也不需要目标卷仍挂载。 |
| `helper fsck-oracle` | 不作为目录数据源。 | 通常更适合。 | 只证明 Apple-signed crypto path 是否可达；挂载中的卷可能因为 in-use 状态影响检查完整性。 |

因此，加密目录结构的最终结果不能来自挂载目录项；挂载最多用于定位、系统状态辅助和人工对照。非挂载也不能保证解决加密目录读取，真正决定完整性的仍是 helper 输出覆盖、fsroot index 和 current-view 可达性。

### 1.4 显式 timeout

`--timeout <seconds>` 是运行控制，不是 artifact schema 切换。当前覆盖三条长任务路径：

- `ondisk parse --timeout <seconds>`：cooperative deadline。它会在 checkpoint、reverse-resolve candidate、tree traversal progress、OMAP lookup progress、fsroot collect / build 边界检查到期状态；单次卡住的内核 `pread()` 不保证能被立即中断。到期时最终 artifact 返回 `status="blocked"`、`partial=true`、`blocked_reason="timeout_exceeded"`，并保留最后诊断阶段。
- `slurp acquire --timeout <seconds>`：传给 external helper runner。helper 超时会记录 `helper_attempts[].timed_out=true`、terminate / kill 状态和已有输出清单。
- `slurp analyze --timeout <seconds>`：只限制 current-view root selection / directory-structure 这类 selection 阶段；普通 artifact load、index 读取和不含 selection 的分析 task 不会凭空获得硬超时。

不传 `--timeout` 时不会启用默认 120 秒，也不会设置 deadline。`ondisk parse` 和 `slurp` 默认不写运行中 checkpoint；如需排查 hang，使用 `--checkpoint true` 恢复运行中覆盖写 JSON artifact 的诊断行为。

### 1.5 `ondisk parse` traversal cap

`ondisk parse` 默认限制 tree traversal 最多访问 `1000000` 个唯一 metadata node，防止异常 child reference、超大 volume 或错误 namespace 把 I/O、内存和最终 JSON artifact 撑爆。

```bash
sudo ./build/dev/apfs-poc ondisk parse --device <diskXsY> --max-traversal-nodes 2000000 --timeout 600
sudo ./build/dev/apfs-poc ondisk parse --device <diskXsY> --max-traversal-nodes unlimited --timeout 600
```

普通 tree summary 撞 cap 时仍是 blocked 诊断；未加密 volume 的 fsroot collect 撞 cap 时会尽量从已解出的 inode / drec 生成 `root_tree.flat_paths.status="ok"`、`partial=true`、`partial_reason="traversal_node_cap_exceeded"` 的部分路径结果。artifact 会写 `max_traversal_nodes_enabled`、`max_traversal_nodes`、`traversal_node_cap_hit`、`visited_nodes` 和 decoded record 计数。

### 1.6 完整性上限

这些参数会改变解析器愿意继续追 APFS tree / directory 的边界，默认值偏保守；参数值必须是正整数，只有明确标注的 node/count 型参数支持 `unlimited`：

| 命令 | 参数 | 默认 | `unlimited` | 影响 |
| --- | --- | --- | --- | --- |
| `ondisk parse` | `--max-traversal-nodes <n\|unlimited>` | `1000000` | 支持 | tree / fsroot traversal 访问的 metadata node 数。 |
| `ondisk parse` | `--max-checkpoint-descriptor-blocks <n\|unlimited>` | `16384` | 支持 | container checkpoint descriptor map 扫描范围。 |
| `ondisk parse` | `--max-omap-depth <n>` | `256` | 不支持 | 单次 OMAP lookup 最大深度；不允许 `unlimited`，避免异常 OMAP 循环失控。 |
| `slurp analyze` | `--max-current-view-reachable-nodes <n\|unlimited>` | `1000000` | 支持 | encrypted fsroot current-view 从 selected root 可达的 node 数。 |
| `slurp analyze` | `--max-live-supplement-lookups <n\|unlimited>` | `4096` | 支持 | current-view live supplement 为 unresolved child 尝试的 OMAP lookup 数。 |

大未加密卷示例：

```bash
sudo ./build/dev/apfs-poc ondisk parse \
  --device <diskXsY> \
  --max-traversal-nodes 2000000 \
  --max-checkpoint-descriptor-blocks unlimited \
  --max-omap-depth 512 \
  --timeout 600
```

加密 current-view / directory-structure 示例：

```bash
./build/dev/apfs-poc slurp analyze \
  --device <diskXsY> \
  --source auto \
  --task directory-structure \
  --max-current-view-reachable-nodes 2000000 \
  --max-live-supplement-lookups 8192
```

关闭这些 cap 不等于关闭 `--timeout`；`--timeout` 始终是独立的运行时间控制。

## 2. Public CLI 分域

### 2.1 `api run --scenario`

这些 scenario 仍属于 APFS.framework / private API probe 边界，继续通过 `api run --scenario` 暴露：

| scenario | 主要 `--symbol` | 用途 |
| --- | --- | --- |
| `stream-create` | `APFSStreamCreatePrepare` / `APFSStreamCreateRead` / `APFSStreamCreateEstimateProgress` / `APFSStreamCreateFinish` | APFS stream create ABI 探针。 |
| `stream-restore` | `APFSStreamRestorePrepare` / `APFSStreamRestoreWrite` / `APFSStreamRestoreFinish` | APFS stream restore ABI 探针。 |
| `volume-create-fsindex-dry-run` | `APFSVolumeCreate` / `APFSVolumeCreateForMSU` | 只解析 key 和参数形状，不创建卷。 |
| `volume-info-cfstring-readonly` | `APFSVolumeInfoForUnmountedDisk` | 只读 volume info ABI 探针。 |
| `volume-payload-get-capture` | `APFSVolumePayloadGet` | payload / out-slot ABI 探针。 |
| `volume-vek-state-readonly` | `APFSVolumeGetVEKState` | 只读 VEK state 探针。 |
| `volume-unlock-dry-run` | `APFSVolumeUnlockUnlockRecordWithOptions` | unlock 参数形状 dry-run。 |
| `volume-unlock-record-readonly` | `APFSVolumeGetUnlockRecord` | unlock record 读取探针。 |
| `volume-unlock-record-state-readonly` | `APFSVolumeUnlockGetUnlockRecordState` | unlock record state 读取探针。 |
| `volume-unlock-live-probe` | `APFSVolumeUnlockUnlockRecordWithOptions` | live unlock / VEK state 观测。 |
| `encrypted-root-tree-live-bridge` | `APFSVolumeUnlockUnlockRecordWithOptions` | APFS.framework + IOKit crypto I/O bridge。 |
| `firmlink-readonly-dry-run` | `APFSContainerVolumeGroupGetFirmlinks` / `APFSContainerStitchVolumeGroup` | firmlink / volume group ABI 探针；`Stitch` 只解析不调用。 |

### 2.2 `helper` 子命令

| 子命令 | 说明 |
| --- | --- |
| `survey` | Apple helper / 系统进程 capability survey。 |
| `fsck-oracle` | Apple-signed `fsck_apfs` oracle；不作为 block 数据源。 |

### 2.3 `slurp acquire --mode`

| mode | 对应 helper 形态 | 用途 |
| --- | --- | --- |
| `v` | `slurpAPFSMeta -v` baseline sparsebundle probe。 | baseline metadata presence probe。 |
| `upper-t` | `slurpAPFSMeta -T` | 主 source acquisition。 |
| `lower-t` | `slurpAPFSMeta -t` | fallback source acquisition。 |
| `upper-t-allow-unknown` | `slurpAPFSMeta -T -U` | unknown-password blocks-as-is acquisition。 |
| `lower-t-allow-unknown` | `slurpAPFSMeta -t -U` | unknown-password blocks-as-is acquisition。 |
| `stdout-v` | `slurpAPFSMeta -v -s` | stdout recon。 |
| `stdout-upper-t` | `slurpAPFSMeta -T -s` | stdout recon。 |
| `stdout-lower-t` | `slurpAPFSMeta -t -s` | stdout recon。 |
| `g-upper-t` | `slurpAPFSMeta -T -g` | sparse-dmg acquisition research。 |
| `g-lower-t` | `slurpAPFSMeta -t -g` | sparse-dmg acquisition research。 |
| `g-upper-t-allow-unknown` | `slurpAPFSMeta -T -U -g` | sparse-dmg acquisition research。 |
| `g-lower-t-allow-unknown` | `slurpAPFSMeta -t -U -g` | sparse-dmg acquisition research。 |
| `raw-output-recon` | `slurpAPFSMeta -t -r <private tmp file>` | raw-output recon；不写真实 `/dev/*`。 |

### 2.4 `slurp analyze --task`

`slurp analyze` 只解析已有 source / index / analysis artifact；不调用 helper。`source=auto` 当前主要用于 `cross-source`、`acquisition-cross-source` 和 `directory-structure`。对其余 task，`auto` 默认按 `upper-t` 解释。

| task | 常见 source | 用途 |
| --- | --- | --- |
| `address-study` | `upper-t` | 对比 sparsebundle 地址与 live paddr 语义。 |
| `index-build` | `upper-t` / `lower-t` / `upper-t-allow-unknown` / `lower-t-allow-unknown` | 构建可复用 fsroot index。 |
| `leaf-harvest` | `upper-t` / `lower-t` | leaf harvest + best-effort flat paths。 |
| `provenance` | `upper-t` / `lower-t` | path / inode / drec provenance。 |
| `current-view` | `upper-t` / `lower-t` / `upper-t-allow-unknown` / `lower-t-allow-unknown` | root-reachable current-view。 |
| `private-namespace` | `upper-t` / `lower-t` / `upper-t-allow-unknown` / `lower-t-allow-unknown` | private child namespace 诊断。 |
| `cross-source` | `auto` | current-view / namespace cross-source 对比。 |
| `acquisition-cross-source` | `auto` | acquisition 覆盖度对比。 |
| `directory-structure` | `auto` / `upper-t` / `lower-t` | tree-only 加密目录结构公共结果。 |

### 2.5 Legacy Internal Scenario Mapping

源码内部仍保留 `ApfsApiScenario` 作为 helper artifact 文件名、隔离子进程和历史 artifact 兼容键。它们不再是公共 CLI 主入口；完整 legacy 名称以 `src/apfs_api_scenario.cpp` 的 `kScenarioNames` 为准。对 slurp 来说，它们现在是 compatibility key，不是新的主命名体系。

## 3. `api run --symbol <symbol>` 支持符号

本节来源于 `src/probe_framework_hypotheses.cpp` 的 symbol parser，以及少量内部直接 `dlsym` 的只读辅助符号。

### 3.1 可作为 `--name` 的符号

| 符号 | 分类 | 当前用途 |
| --- | --- | --- |
| `APFSStreamCreatePrepare` | active probe | stream create prepare ABI 探针。 |
| `APFSStreamCreateRead` | active probe | stream create read ABI 探针。 |
| `APFSStreamCreateEstimateProgress` | active probe | stream create progress ABI 探针。 |
| `APFSStreamCreateFinish` | active probe | stream create finish ABI 探针。 |
| `APFSStreamRestorePrepare` | active probe | stream restore prepare ABI 探针。 |
| `APFSStreamRestoreWrite` | active probe | stream restore write ABI 探针。 |
| `APFSStreamRestoreFinish` | active probe | stream restore finish ABI 探针。 |
| `APFSVolumeCreate` | symbol resolution / dry-run | 源码解析符号和 create dictionary key，但不调用函数、不创建卷。 |
| `APFSVolumeCreateForMSU` | symbol resolution / dry-run | 源码解析符号和 create dictionary key，但不调用函数、不创建卷。 |
| `APFSVolumeInfoForUnmountedDisk` | readonly probe | volume info ABI 探针。 |
| `APFSVolumePayloadGet` | readonly probe | payload / keybag / cookie 类 out-slot 探针。 |
| `APFSVolumeGetVEKState` | readonly probe | VEK state 读取。 |
| `APFSVolumeGetUnlockRecord` | readonly probe | unlock record blob 读取。 |
| `APFSVolumeUnlockUnlockRecordWithOptions` | active helper / live probe | live unlock、slurp helper 场景的目标 API 名。 |
| `APFSVolumeUnlockGetUnlockRecordState` | readonly probe | unlock record state 读取。 |
| `APFSContainerVolumeGroupGetFirmlinks` | readonly probe | firmlink ABI 探针。 |
| `APFSContainerStitchVolumeGroup` | symbol-only / dry-run | 有副作用，只做符号解析或 dry-run，不做 stitch。 |

### 3.2 内部直接侦察或 symbol inventory 中出现的符号 / key

这些符号不一定能作为稳定 `--name` 组合使用，但文档记录其在项目内的分析地位。`symbol inventory only` 表示源码只把名字放入符号清单 / 可解析性记录，不把它作为功能路径调用。

| 符号 / key | 源码使用状态 | 说明 |
| --- | --- | --- |
| `APFSStatisticsProcessContainer` | 源码调用 | `stats` 命令通过 APFS.framework 调用。 |
| `APFSVolumeRole` | 源码调用 | `inspect` 只读 probe 调用。 |
| `APFSGetVolumeGroupID` | 源码调用 | `inspect` 只读 probe 调用。 |
| `APFSVolumeListCFUUIDsOfUnlockRecords` | 源码调用 | unlock record 枚举 probe 调用。 |
| `APFSVolumeDelete` | symbol inventory only | 源码未调用；只记录符号是否存在。 |
| `APFSVolumeRoleFind` | symbol inventory only | 源码未调用；只记录符号是否存在。 |
| `APFSContainerGetMinimalSize` | symbol inventory only | 源码未调用；只记录符号是否存在。 |
| `APFSContainerGetSpaceInfo` | symbol inventory only | 源码未调用；只记录符号是否存在。 |
| `APFSContainerVolumeGroupGetSystemAndDataVolumes` | symbol inventory only | 源码未调用；只记录符号是否存在。 |
| `APFSStatistics` | symbol inventory only | 源码未调用；只记录符号是否存在。 |
| `kAPFSVolumeFSIndexKey` | 源码解析 / dry-run 使用 | `APFSVolumeCreate*` dry-run dictionary 构造使用。 |
| `kAPFSVolumeGroupSiblingFSIndexKey` | 源码解析 / dry-run 使用 | `APFSVolumeCreate*` dry-run dictionary 构造使用。 |
| `kAPFSVolumeNameKey` | 源码解析 / dry-run 使用 | `APFSVolumeCreate*` dry-run dictionary 构造使用。 |
| `kAPFSVolumeRoleKey` | 源码解析 / dry-run 使用 | `APFSVolumeCreate*` dry-run dictionary 构造使用。 |
| `kAPFSVolumeCreateSynchronousKey` | 源码解析 / dry-run 使用 | `APFSVolumeCreate*` dry-run dictionary 构造使用。 |
| `kAPFSVolumeNoAutomountAtCreateKey` | 源码解析 / dry-run 使用 | `APFSVolumeCreate*` dry-run dictionary 构造使用。 |
| `kAPFSVolumeCaseSensitiveKey` | 源码解析 / dry-run 使用 | `APFSVolumeCreate*` dry-run dictionary 构造使用。 |

## 4. Apple helper / 系统进程接口

### 4.1 `apfs.fs` Resources

`/System/Library/Filesystems/apfs.fs/Contents/Resources` 是 macOS 自带 APFS 工具的集中目录。这里的可执行文件由 Apple 签名，部分工具可能拥有普通第三方进程拿不到的 APFS / crypto 访问能力，因此它们适合用作加密 metadata acquisition、entitlement path oracle 或 ABI 参考。

这些 helper 不是 APFS POC 的统一底层接口。未加密路径仍以 raw on-disk parser 为主；加密路径只把明确受控的 helper 产物作为 fsroot index / current-view 的输入，不把系统工具输出直接等同于最终目录结构。表中的“源码使用状态”按当前 `src/` 实现标注；`源码未调用` 表示该接口只在文档中作为系统资源或未来研究候选出现。

#### 4.1.1 `slurpAPFSMeta`

`slurpAPFSMeta` 是 Apple 内部 / 系统自带 APFS helper，路径固定为：

```text
/System/Library/Filesystems/apfs.fs/Contents/Resources/slurpAPFSMeta
```

它不是公开 API，也不是项目的通用底层。APFS POC 只把它当成 Apple-signed encrypted metadata acquisition helper：由它负责把加密 APFS metadata 导出成受控产物，项目自己的 on-disk / fsroot 解析器再读取这些二进制产物并重建目录结构。

项目通过以下证据把它纳入研究路径：

- 位于系统 `apfs.fs` resources 目录内，和 `fsck_apfs` 等 APFS 工具同源。
- 签名 / entitlement 侦察显示它具备普通第三方进程拿不到的 APFS crypto I/O 相关能力。
- usage、字符串和受控运行实验显示它支持 `-d`、`-v`、`-T`、`-t`、`-U`、`-s`、`-g`、`-r`、`-p`、`-o` 等参数。
- 运行产物中可以找到 checksum-valid APFS metadata block，并能进一步解出大量 `fs_tree` B-tree node、inode record 和 directory record。

当前源码拼接的常见 argv 形状是：

```text
slurpAPFSMeta -d <device> <mode-flag> [-s] [-U] [-g <target> | -r <target>] -p <password> [-o <output_dir>]
```

但这只是项目当前实际使用到的子集，不是 helper 全参数语义的完整真值。`slurpAPFSMeta` 的 usage 文案值得记录，但不能直接等同于“项目已经验证的行为”。原因有两类：

- usage 自己存在层级差异：
  `-d` 先写成 container disk node，而 `-v` / `-t` / `-T` 又把 `<disk>` 解释成 volume disk。
- helper 的实际导出边界比文案更复杂：
  例如 `-t` 虽然写着 `slurp the entire volume`，但项目实测里它更像“更宽的 acquisition 输出面”，不等于“只属于目标 volume 的干净 current view”。

#### 参数总表

| 参数 | usage 文案 | 项目观察 / 当前解释 | 源码使用状态 |
| --- | --- | --- | --- |
| `-d <disk>` | `container <disk> node to slurp metadata from` | 这是入口参数，但与 `-v/-t/-T` 的 volume 语义叠在一起看。项目在 `-v/-t/-T` 路径里传的是目标 volume 设备，例如 `<diskXsY>`。 | 源码调用 |
| `-m <apfs mount path>` | usage 提到可传 APFS mount path。 | 当前项目没有用它，也没有对其与 `-d` / volume 模式的交互做验证。 | 源码未调用 |
| `-o <output directory>` | 输出目录；默认 `/var/tmp`。 | 在 sparsebundle 主路径里稳定使用。helper 通常在这里生成 `.sparsebundle` 目录包。 | 源码调用 |
| `-g <dmg sparse image>` | 把导出内容写到指定 simple disk image。 | 项目只把它当 sparse-dmg acquisition research。它可能生成非常大的镜像，不进入目录结构主路径。 | 源码调用 |
| `-G <dmg sparse image>` | 把导出内容写到已有 simple disk image。 | 当前项目未使用，也没有验证其与 `-O`、多目标输出的组合行为。 | 源码未调用 |
| `-O <byte offset>` | 仅给 `-G` 用；指定写入偏移。 | 当前项目未使用，也没有验证 offset 语义。 | 源码未调用 |
| `-r <raw dev>` | 把导出内容写到表示 container 的 raw device。 | usage 指向真实 raw device，但项目只做 safe raw-output recon，输出目标限定为私有临时文件，不自动写真实 `/dev/*`。因此 usage 层语义没有被完整验证。 | 源码调用 |
| `-s` | 写到 stdout；若指定 `-s`，只允许单个 `-o`。 | 项目用于 stdout reconnaissance，且总是限流采样，不把整段 stdout 当最终目录结果。 | 源码调用 |
| `-v` | 输入是 volume disk，`slurp its metadata only`。 | 项目把它当 baseline / metadata presence probe。它能产出 metadata signal，但不是当前目录结构主路径。 | 源码调用 |
| `-t` | 输入是 volume disk，`slurp the entire volume`。 | usage 文案可信但不够细。项目观察里它更像 wider / whole-volume acquisition surface，可能混入同 container 其他 volume、历史 root 或额外 `fs_tree`。因此只作为 `-T` 失败后的 fallback。 | 源码调用 |
| `-T` | `same as -t, but treat the volume as the main fs (decrypt entire container according to its encryption first)` | 项目观察里它比 `-t` 更适合恢复目标卷 current-view，所以目录结构主路径优先用它；但仍不能把它当成“完美、纯净、只属于目标 volume”的导出。 | 源码调用 |
| `-p <password>` | 加密 volume 密码；只在 `-v/-t/-T` 下有效。 | 项目在加密 helper probe 中使用；当前实验 artifact 会按既定策略记录明文密码。 | 源码调用 |
| `-U` | `the password for some encrypted volumes is unknown, so copy their blocks as-is` | 这比“allow-unknown 开关”更准确。项目观察到它会改变输出规模、candidate root、unresolved child 分布，但没有让目标 root block 更容易直接命中，也不等于更完整解密。 | 源码调用 |

项目当前对目录结构主路径的使用是：

| 参数组合 | 当前用途 | 是否进入 `slurp analyze --task directory-structure` |
| --- | --- | --- |
| `-T -p <password> -o <tmpdir>` | 主 fsroot / main filesystem metadata source；优先 source。 | 是，优先使用。 |
| `-t -p <password> -o <tmpdir>` | wider / fallback source。 | 是，仅在 `-T` 无目录结果时 fallback。 |
| `-v -p <password> -o <tmpdir>` | baseline / metadata presence probe。 | 否，不作为目录结构主路径。 |
| `-T -U`、`-t -U` | unknown-password blocks-as-is 对比、cross-source / private namespace 研究。 | 否，只做研究。 |
| `-v -s`、`-T -s`、`-t -s` | stdout reconnaissance，限流采样 frame。 | 否，只做受控侦察。 |
| `-T -g`、`-t -g`、`-T -U -g`、`-t -U -g` | sparse dmg acquisition research。 | 否，当前不进入目录结构主路径。 |
| `-t -r <private tmp file>` | safe raw-output reconnaissance。 | 否，只写工具创建的私有临时目标，不写真实 `/dev/*`。 |

`slurpAPFSMeta` 的核心产物通常是 `.sparsebundle` 目录包，不是 JSON 或目录树：

```text
slurpAPFSMeta-<pid>.sparsebundle/
  Info.plist
  Info.bckup
  token
  bands/
    <band files>
```

`bands/*` 是二进制数据。项目按 APFS block size 切块扫描，先做 APFS checksum / object header probe，再筛选 `fs_tree` B-tree node，之后解 inode / directory record，构建 fsroot index、current-view、provenance，最后输出 normalized `directory_structure.flat_paths`。

重要边界：

- `slurpAPFSMeta` 负责 acquisition，不负责产出最终目录 JSON。
- `-T` / `-t` 产物不保证完整覆盖 live root tree，也不保证 child reference namespace 与 live OMAP 完全一致。
- 因此加密目录结构结果是 tree-only best-effort：必须通过 `fsroot_index`、`current-view`、`provenance`、`private_namespace_study` 显示缺失和不确定性。
- 项目不会把 helper 输出目录、sparsebundle 文件清单、stdout frame 或挂载目录项直接当作最终 path list。

| 路径 / 名称 | 源码使用状态 | 当前角色 | 边界 |
| --- | --- | --- | --- |
| `/System/Library/Filesystems/apfs.fs/Contents/Resources/slurpAPFSMeta` | 源码调用 | 主要 Apple-signed encrypted metadata acquisition helper。 | 可执行 `-v`、`-T`、`-t`、`-U`、`-s`、`-g`、`-r` 研究路径；目录主路径只使用 `-T` / `-t` sparsebundle source。 |
| `/System/Library/Filesystems/apfs.fs/Contents/Resources/fsck_apfs` | 源码调用 | encrypted metadata entitlement path oracle。 | 只用 `-n -F -r <fd>` / fallback 检查，不作为 block 数据源。 |
| `/System/Library/Filesystems/apfs.fs/Contents/Resources/apfs_stats` | 源码只检查存在 | `APFSStatisticsProcessContainer` 参考 helper。 | `probe` 记录可用性；`stats` 命令走 APFS.framework 符号，不执行这个 helper。 |
| `/System/Library/Filesystems/apfs.fs/Contents/Resources/mount_apfs` | 源码未调用 | 系统 mount helper。 | 记录为 APFS 系统管理工具；当前不用于目录读取，也不作为结果来源。 |
| `/System/Library/Filesystems/apfs.fs/Contents/Resources/newfs_apfs` | 源码未调用 | APFS filesystem creation helper。 | 有创建 / 格式化语义；仅作为 observed resource，不在 POC 中调用。 |
| `/System/Library/Filesystems/apfs.fs/Contents/Resources/apfs.util` | 源码未调用 | Disk Arbitration / filesystem utility helper。 | 系统管理入口参考；当前不作为 metadata 或目录数据源。 |
| `/System/Library/Filesystems/apfs.fs/Contents/Resources/apfs_checkseal` | 源码未调用 | sealed system volume 校验参考。 | seal 验证相关；不进入 fsroot 目录解析主链。 |
| `/System/Library/Filesystems/apfs.fs/Contents/Resources/apfs_computedigest` | 源码未调用 | APFS digest 计算参考。 | digest / seal 研究参考；不作为目录结构输入。 |
| `/System/Library/Filesystems/apfs.fs/Contents/Resources/apfs_checkdigest` | 源码未调用 | APFS digest 校验参考。 | digest / seal 研究参考；不作为目录结构输入。 |
| `apfs_boot_util`、`apfs_systemsnapshot` | 源码未调用 | boot / snapshot helper。 | observed resources；当前 out of scope。 |
| `apfs_diskimage_map`、`apfs_shrink_diskimage`、`apfs_invert` | 源码未调用 | disk image / transform helper。 | observed resources；当前 out of scope，不进入 `-T` / `-t` fsroot pipeline。 |
| `apfs_condenser`、`apfs_preflight_converter`、`apfs_vol_converter`、`hfs_convert` | 源码未调用 | conversion / migration helper。 | observed resources；当前 out of scope。 |
| `apfs_prepare_cryptex` | 源码未调用 | cryptex preparation helper。 | observed resource；当前 out of scope。 |
| `sm_stats` | 源码未调用 | storage / metadata statistics helper。 | observed resource；当前没有作为 APFS directory source 使用。 |

`slurpAPFSMeta -T` / `-t` sparsebundle 产物可以进入 fsroot index、current-view、provenance 和 normalized `directory_structure.flat_paths`。`-g`、`-s`、`-r` 保持 acquisition research 定位：可记录信号和边界，但不是 `slurp analyze --task directory-structure` 的主路径。`fsck_apfs` 只证明 Apple-signed crypto path 可达，不产出目录树。

加密目录结构的最终结果必须来自 APFS tree / fsroot current-view；挂载点信息最多用于定位 volume UUID 或人工对照，不能把挂载目录项转成结果。

### 4.2 系统进程参考

| 路径 / 名称 | 源码使用状态 | 当前角色 | 边界 |
| --- | --- | --- | --- |
| `/usr/libexec/storagekitd` | 源码静态侦察 | APFS unlock / DiskManagement 能力参考。 | 只做 survey / capability classification，不作为 metadata block source。 |
| `/usr/libexec/apfsd` | 源码静态侦察 | APFS runtime service 参考。 | 当前是次级候选，不作为目录结构来源。 |

## 5. 系统接口族

这些接口不是业务抽象，而是 APFS POC 必须跨过的 macOS 边界。项目目标是验证真实 APFS 设备、私有框架和 Apple-signed helper 的行为，因此需要同时覆盖 raw block I/O、挂载表定位、IOKit service、CoreFoundation ABI 和受控子进程。

| 接口族 | 使用位置 | 为什么需要 |
| --- | --- | --- |
| raw device path resolution | `ondisk_object_parse.cpp`、`probe_cf_binary_util.cpp` | 用户输入可能是 `diskXsY`、`rdiskXsY`、`/dev/diskXsY`、`/dev/rdiskXsY` 或 image path。解析 APFS metadata 前必须先归一化设备别名，否则同一个卷会在 on-disk parser、APFS.framework probe、helper argv 中被当成不同目标。 |
| `stat` / `open` / `pread` | on-disk parser | 未加密路径需要按 APFS block 读取 container、checkpoint、OMAP、volume superblock 和 B-tree node。`pread` 让读取保持显式 offset，不依赖文件描述符游标，也方便把 live device 和 image file 放进同一只读 block I/O 模型。 |
| `getfsstat` / `getattrlist` | mounted APFS volume lookup | 某些 live volume 的 raw block 0 会因为权限或内核策略读不到，但挂载表仍能提供 volume UUID、mount path 和设备名。项目只用这些信息做 volume -> container 反解和 helper source 定位，不把挂载目录项当成最终目录结构。 |
| IOKit registry | `probe_iokit_volume_create.cpp`、`probe_encrypted_bridge.cpp` | APFS.framework 和 crypto I/O 的关键边界常常不是 BSD name，而是 `AppleAPFSContainer` service。需要通过 IOKit registry 从 volume / media service 反走到 container service，并记录 service name、BSD name、parent chain 作为 artifact 证据。 |
| `IOServiceOpen` | live bridge | 如果要验证本进程能否走到 AppleAPFS user client，必须显式 open `AppleAPFSContainer` service。这个调用用于区分“container service 没解析到”和“解析到了但 user-client / entitlement gate 拒绝”。 |
| `IOConnectCallStructMethod` | live bridge | `slurpAPFSMeta` 的 decrypted metadata 读取路径最终落到 AppleAPFS user client selector。项目用它复刻已恢复的 enable/read/disable callsite，确认阻断点是 selector、输入布局还是权限 gate。 |
| CoreFoundation | APFS.framework probes | APFS.framework 私有符号大量使用 `CFString`、`CFData`、`CFDictionary`、`CFArray`、`CFUUID` 作为参数和输出。没有 CoreFoundation 层，就无法构造接近系统调用点的参数，也无法安全记录返回对象。 |
| `dlopen` / `dlsym` | APFS.framework probes | APFS.framework 是私有框架，不能依赖公共 SDK 头文件静态链接。运行时加载和解析符号可以让每个 probe 明确记录符号是否存在、地址是否可解析，以及当前 macOS 上 ABI 假设是否还能进入调用边界。 |
| subprocess / timeout / capture | helper runner | `slurpAPFSMeta`、`fsck_apfs` 等 Apple-signed helper 可能长时间运行、卡住、输出大量数据或触发权限路径。受控子进程让项目能设置 timeout、截断 stdout/stderr、记录 signal/exit code，并在 helper 卡住时仍保留有效 artifact。 |

## 6. 内部 C++ 公共接口

### `src/ondisk.h`

| 接口 | 用途 |
| --- | --- |
| `run_parse_ondisk` | `ondisk parse` 命令入口。 |
| `locate_apfs_root_tree_for_live_volume` | 从 live APFS volume 定位 container、volume OID、root tree OID / paddr。 |
| `probe_apfs_object_block` | 通用 APFS object block checksum/header probe。 |
| `verify_apfs_btree_root_block` | 校验目标 btree root block。 |
| `run_slurp_fsroot_leaf_harvest` / `run_slurp_fsroot_leaf_harvest_from_index` | 从 slurp source 或 index 做 leaf harvest。 |
| `run_slurp_fsroot_index_build` | 构建可复用 fsroot index v4 artifact；主 JSON 记录 manifest/摘要，node/inode/drec versions 写 NDJSON sidecar。 |
| `run_slurp_fsroot_leaf_provenance` / `run_slurp_fsroot_leaf_provenance_from_index` | path / inode / drec provenance。 |
| `run_slurp_fsroot_current_view` / `run_slurp_fsroot_current_view_from_index` | root-reachable current-view 选择。 |
| `run_slurp_fsroot_private_namespace_study_from_index` | private child namespace 诊断。 |
| `ApfsRootTreeLocation` | live volume root-tree 定位结果。 |
| `SlurpFsrootLeafHarvestInput` | slurp helper 输出进入 fsroot 分析链的输入契约。 |
| `SlurpFsrootLeafHarvestProgressCallback` | fsroot scan / index / current-view 进度回调。 |

### `src/probe.h`

| 接口 | 用途 |
| --- | --- |
| `ProbeContext` | CLI -> probe 层的统一上下文。 |
| `run_probe` | `host probe` command。 |
| `run_inspect` | `device inspect` command。 |
| `run_stats` | `device stats` command。 |
| `run_apfs_api` | `api run` command。 |
| `observe_volume_vek_state` | 只读 VEK state helper。 |
| `run_experimental_abi_matrix_case` | `api abi-matrix` 执行入口。 |
| `run_experimental_apfs_api_case` | 隔离子进程内部 `internal api-case` 执行入口。 |

### `src/directory_structure.h`

| 接口 | 用途 |
| --- | --- |
| `NormalizedDirectoryStructureItem` | 统一目录项 schema 的内部结构。 |
| `normalize_directory_structure_kind` | 归一化 `directory` / `file` / `symlink` / `other`。 |
| `derive_directory_parent_path` / `derive_directory_name_from_path` | 从 flat path 推导 parent / name。 |
| `make_normalized_directory_flat_paths` | 生成统一 `flat_paths` 对象。 |
| `normalize_apfs_tree_current_view_flat_paths` | 将 APFS tree current-view 的 flat paths 归一化为 public directory shape。 |
| `directory_structure_flat_paths_payload` | 抽取 public `flat_paths` payload。 |
| `directory_structure_payload_from_flat_paths` | 生成 `directory_structure` 外层对象。 |
| `blocked_directory_structure_payload` | 生成 blocked directory structure payload。 |

### `src/external_command.h`

| 接口 | 用途 |
| --- | --- |
| `ExternalCommandResult` | helper subprocess 执行结果、timeout、capture、signal 状态。 |
| `external_command_result_to_json` | subprocess 结果序列化。 |
| `run_external_command` | 带 stdin / fd / timeout / capture limit / stdout observer 的 helper runner。 |
| `kExternalCaptureLimit` | 默认 stdout/stderr capture 上限。 |

## 7. Artifact 接口

| artifact | 来源 | 语义 |
| --- | --- | --- |
| `data/apfs-research/probe-latest.json` | `host probe` | 本机 framework / helper / sandbox 可用性。 |
| `data/apfs-research/parse-ondisk-<device>.json` | `ondisk parse` | on-disk parser 输出；volume 模式可含 `root_tree.flat_paths`。 |
| `data/apfs-research/inspect-<device>.json` | `device inspect` | 设备、挂载、只读 probe 上下文。 |
| `data/apfs-research/stats-<device>.json` | `device stats` | `APFSStatisticsProcessContainer` 探针结果。 |
| `data/apfs-research/apfs-api-<symbol>-<device>-<scenario>.json` | `api run` / `helper` / `slurp` | 兼容沿用 legacy scenario 文件名的私有 API / helper / fsroot 分析结果。 |
| `data/apfs-research/abi-matrix-experimental-<api>-<device>-<arg1-kind>-<arg2-kind>.json` | `api abi-matrix` | ABI 参数矩阵实验结果。 |
| `data/apfs-research/apfs-api-experimental-<symbol>-<device>-<scenario>.json` | `internal api-case` | 实验 API 入口的完整结果。 |
| `runtime_case.parsed_child_result` | isolated scenarios | 子进程实际结果位置。 |
| `helper_attempts[]` | slurp helper probe | helper argv、exit、timeout、stdout/stderr preview、输出文件清单。 |
| `metadata_presence_signal` | slurp helper probe | helper 输出中 checksum-valid APFS metadata signal。 |
| `direct_root_tree_lookup` | slurp helper probe | live `root_tree_paddr` 对 sparsebundle / stdout frame 的直接校验结果。 |
| `fsroot_index` | index build scenarios | v4 sidecar index；主 artifact 记录 source metadata、band manifest、record counts 和 `*.nodes.ndjson` / `*.inodes.ndjson` / `*.drecs.ndjson` 路径。 |
| `fsroot_leaf_harvest` | leaf harvest scenarios | leaf 扫描、去重、best-effort flat paths。 |
| `fsroot_leaf_provenance` | provenance scenarios | 当前 path 的 inode/drec 来源解释。 |
| `fsroot_current_view` / current-view result | current-view scenarios | root candidate、reachable leaf、filtered flat paths、unresolved child 诊断。 |
| `private_namespace_study` | private namespace scenarios | child id 是否落在 helper private namespace 的诊断。 |
| `cross_source_study` | cross-source scenarios | 不同 slurp source 的覆盖度 / current-view 差异。 |
| `directory_structure` | `slurp analyze --task directory-structure` | tree-only 目录结构公共外层对象。 |

## 8. 稳定边界

- 未加密目录路径由 `ondisk parse` 的 on-disk APFS tree 解码生成。
- 加密目录路径由 `slurpAPFSMeta` helper 输出、fsroot index、current-view 生成。
- `getfsstat` / `getattrlist` 可用于定位 mounted APFS volume UUID，但不能作为加密目录结果来源。
- `slurpAPFSMeta -g`、`-s`、`-r` 是 acquisition research，不进入 `slurp analyze --task directory-structure` 主路径。
- `fsck_apfs` 是 oracle，不输出目录结构。
- 当前不读文件内容；文档里的“目录结构”只表示目录项 / 文件项 flat path metadata。
