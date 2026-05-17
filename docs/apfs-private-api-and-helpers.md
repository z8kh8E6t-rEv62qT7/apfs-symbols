# 私有 API 与 Apple Helper 路线

## 定位

这部分关注的是 `ondisk parse` 之外的另一条研究线：

- APFS.framework 私有符号能否恢复出可用 ABI。
- 系统自带 Apple-signed helper 是否能提供比本进程更强的加密 metadata 读取能力。
- 哪些路径已经有证据支持，哪些路径已经被证据否掉。

完整 command、scenario、APFS.framework symbol、helper、系统调用和内部公共接口清单见 [接口全索引](apfs-interface-index.md)。本文只解释这些接口为什么存在，以及它们在研究路线里的边界。

## APFS.framework 的定位

`APFS.framework` 是：

```text
/System/Library/PrivateFrameworks/APFS.framework
```

它不是公共 SDK API。当前项目只把它当研究对象，不把它当稳定依赖。

### 可见能力范围

从 `.tbd`、私有头文件和系统二进制依赖上能看到几类能力：

- container 管理
- volume 管理
- volume group / firmlink 相关能力
- crypto / FileVault / unlock record 相关能力
- stream create / restore
- 统计、空间信息和若干辅助 key

这些符号名本身很有价值，但不能单独证明 ABI、参数布局、所有权规则和权限条件。

## 项目内的 APFS.framework 探针分类

### `device stats`

目标：

- 验证 `APFSStatisticsProcessContainer` 这类只读统计入口。

当前结论：

- container 解析和第一参恢复基本可行。
- 但在当前执行上下文里通常返回 `(iokit/common) not permitted`。
- 所以它更像权限 / ABI 验证器，不是稳定统计数据源。

### `device inspect`

目标：

- 输出设备、挂载、framework probe 和只读环境上下文。

### `api run` / `helper` / `slurp`

目标：

- 现在线路已经拆分：
  `api run --symbol <symbol> --scenario <scenario>` 只负责 APFS.framework / private API probe。
  `helper` 和 `slurp` 子命令负责 Apple helper acquisition 与 slurp artifact analysis。

当前已经覆盖的路线包括：

- `APFSVolumeInfoForUnmountedDisk`
- `APFSVolumePayloadGet`
- `APFSContainerVolumeGroupGetFirmlinks`
- `APFSContainerStitchVolumeGroup`
- `APFSStream*`
- `APFSVolumeUnlock*`
- `APFSVolumeGetVEKState`
- `slurpAPFSMeta`
- `fsck_apfs`

完整 public CLI 和 legacy scenario 名称都以 [接口全索引](apfs-interface-index.md) 为准。

## 关键 API / 机制结论

### `APFSStatisticsProcessContainer`

项目内结论：

- 系统客户端 `apfs_stats` 确实导入它。
- 其第一参数更像 container service，而不是简单 BSD name。
- 当前 `apfs-poc device stats --device <disk>` 已能走到调用边界，但仍受权限阻断。

### `APFSVolumeInfoForUnmountedDisk`

项目内结论：

- 裸 `char *` 原型假设不可靠。
- `CFStringRef` 路线更接近真实 ABI，但仍未恢复出能稳定产出 volume info 的完整上下文。
- 当前场景已能系统化记录崩溃、错误码和 out-slot 行为。

### `APFSStream*`

项目内结论：

- `asr` 明确导入并使用 `CreatePrepare/Read/EstimateProgress/Finish` 与 `RestorePrepare/Write/Finish`。
- 当前 `apfs-poc api run --scenario stream-create|stream-restore` 已有对应 runner。
- 现阶段在 `Prepare` 阶段就会命中 `invalid argument`，说明 ABI 只恢复到一部分。

### `APFSVolumePayloadGet`

项目内结论：

- 更像卷级 payload / cookie / keybag 相关接口，不像普通 metadata 查询。
- 当前 probe 已覆盖多种 out-slot 布局，但尚未拿到成功 payload。

### `APFSContainerVolumeGroupGetFirmlinks` / `APFSContainerStitchVolumeGroup`

项目内结论：

- `GetFirmlinks` 已做只读 ABI 探针，但未恢复成功调用形态。
- `StitchVolumeGroup` 明显有副作用，当前只解析符号，不做 live 调用。

## Apple helper 路线

### `slurpAPFSMeta`

这是当前最重要的 Apple-signed helper 候选。公共 CLI 现在把它拆成两层：

- `slurp acquire --mode v|upper-t|lower-t|upper-t-allow-unknown|lower-t-allow-unknown|stdout-*|g-*|raw-output-recon`
- `slurp analyze --source <source> --task <task>`

其中 `upper-t` / `lower-t` source 是当前加密目录结构主线；`-U`、`-g`、`-s`、`-r` 是 acquisition / namespace / stdout / raw-output 研究路径，不进入 `slurp analyze --task directory-structure` 主路径。

这些 helper 场景通常需要 `sudo`，因为它们要触达 live volume、raw device 或 Apple-signed helper 的加密 metadata acquisition 路径。但 `sudo` 只提供 OS 设备访问权限；`apfs-poc` 本进程不会因此获得 `com.apple.container.crypto.io` 这类 Apple private entitlement。

当前证据表明：

- helper 能稳定产出 sparsebundle 或 stdout frame。
- 可以在输出里找到大量 checksum-valid APFS metadata signal。
- 但目标加密 `root_tree` block 仍然持续落在同一个 checksum mismatch 结果上。

也就是说，helper 路线目前已经能支撑离线目录恢复实验，但还没有证明“直接拿到了目标 decrypted root tree block”。

### `fsck_apfs`

角色：

- 作为 entitlement / crypto path 是否触达 Apple-signed 边界的 oracle。

边界：

- 它不是 block 数据源。
- 它更适合判断“Apple-signed crypto path 是否真的被触发”。

### live bridge

项目也尝试过在隔离子进程里复刻 `slurpAPFSMeta` 使用的 crypto I/O callsite，验证是否能直接读到 decrypted root metadata block。

当前结论：

- volume 定位、unlock record、VEK 相关探针已经基本打通。
- 真正的 blocker 在更深的 entitlement / user-client gate。
- 因此当前主线已经转向 Apple helper 输出分析，而不是继续押注本进程直连 crypto I/O。

## 为什么当前主线转向 helper 输出分析

原因很实际：

1. 私有 API ABI 恢复不等于权限和执行上下文恢复。
2. Apple-signed helper 已经能稳定给出大量 metadata 产物。
3. helper 产物已经足够支撑 `fs_tree` leaf harvest、current-view 和 namespace 研究。

所以现阶段更有产出的路径是：

- 把 helper 输出当研究输入源。
- 在离线层面尽可能恢复目录视图和版本关系。
- 对公共目录结构结果，只使用 APFS tree current-view，不把挂载目录遍历或 helper 文件清单直接当 path list。

所以权限模型可以简化理解为：root 用于让命令到达设备和 helper 边界，Apple-signed helper 用于跨过本进程拿不到的私有能力边界，最终目录项仍由项目自己的 APFS tree parser / current-view 后处理生成。

## 本机验证与资料来源

如果要在目标 macOS 主机上确认 `APFS.framework` 的导出符号，可以用：

```bash
FRAMEWORK="/System/Library/PrivateFrameworks/APFS.framework/Versions/A/APFS"

nm -gU "$FRAMEWORK" 2>/dev/null \
  | awk '{print $3}' \
  | grep -E '^(APFS|kAPFS)' \
  | sort
```

若实体在 dyld shared cache 中，需要先抽取再分析。

本项目整理和吸收过的主要资料包括：

1. macOS 15.1 `APFS.tbd`
2. macOS 10.13 `APFS.tbd`
3. 私有头文件 `APFS.h`
4. 私有头文件 `APFSConstants.h`
5. `APFSContainerResize` / `APFSVolumeDelete` 之类第三方样例调用
6. Apple Platform Security 中关于 APFS 角色的公开文档
7. 私有框架与 dyld shared cache 分析资料

这些来源适合帮助定位符号、常量和演化方向，但最终仍然要以本机 artifact 和运行结果为准。

## 相关文档

- [APFS POC 总览](apfs-poc-overview.md)
- [接口全索引](apfs-interface-index.md)
- [源码架构](apfs-source-architecture.md)
- [加密 APFS 研究现状](apfs-encrypted-research-status.md)
- [Artifact 与常用工作流](apfs-artifacts-and-workflows.md)
