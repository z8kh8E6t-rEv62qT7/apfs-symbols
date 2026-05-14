下面是我能从公开可检索资料中整理出的 **APFS.framework 暴露 API / 导出符号**。结论先说：它不是 Apple 公共 SDK API，而是 `/System/Library/PrivateFrameworks/APFS.framework` 下的私有框架；公开资料主要来自 `.tbd` 存根、私有头文件、符号转储和样例工程。APFS.framework 也确实会出现在 macOS 私有框架依赖链中，例如 DiskManagement / MediaKit 相关分析里能看到它。([Juan Cruz Viotti][1])

## 1. 主要来源

我找到的高价值来源有四类：

1. **macOS 15.1 SDK 的 APFS.tbd**：导出约 **137 个符号**，是当前最完整的清单之一。https://github.com/plentico/osxcross-target/blob/4e2b394d2ccd7f1ab98ff5b3b7c52f96318c0ab9/SDK/MacOSX15.1.sdk/System/Library/PrivateFrameworks/APFS.framework/Versions/A/APFS.tbd
2. **macOS 10.13 SDK 的 APFS.tbd**：早期 APFS.framework 只导出约 **56 个符号**，可用于做版本 diff。https://github.com/phracker/MacOSX-SDKs/blob/041600eda65c6a668f66cb7d56b7d1da3e8bcc93/MacOSX10.13.sdk/System/Library/PrivateFrameworks/APFS.framework/Versions/A/APFS.tbd
3. **私有头文件 APFS.h / APFSConstants.h**：只给出部分函数原型和常量，远少于 `.tbd` 导出符号。 https://github.com/Torrekie/apple_internal_sdk/blob/eea62c4aec62808bc10c5ce94727c2ff12c3a333/System/Library/PrivateFrameworks/APFS.framework/Headers/APFS.h
https://github.com/Torrekie/apple_internal_sdk/blob/eea62c4aec62808bc10c5ce94727c2ff12c3a333/System/Library/PrivateFrameworks/APFS.framework/Headers/APFSConstants.h

4. **第三方样例调用**：有代码通过 `dlopen` / `dlsym` 动态加载 APFS.framework 并解析 `APFSContainerResize`、`APFSVolumeDelete`。 
https://github.com/HoolockLinux/docs/blob/691aa97a9b2813908daf3469847d4a751afa5f5e/tools/resize.c
https://github.com/KpwnZ/APFSDelete/blob/2ead43ff0bed694bf2e60845bc2383f56ec04fdd/main.mm

## 2. 已暴露的 API 分类清单

下面去掉了 Mach-O 符号前缀 `_`，按功能域归类。

### Container / 容器级 API

```c
APFSCancelContainerResize
APFSContainerCommitTemporaryCheckpoint
APFSContainerDefrag
APFSContainerEFIEmbed
APFSContainerEFIGetVersion
APFSContainerGetBootDevice
APFSContainerGetDefrag
APFSContainerGetFreeExtentHistogram
APFSContainerGetFreespaceInfo
APFSContainerGetMaxVolumeCount
APFSContainerGetMinimalSize
APFSContainerGetResizeProgress
APFSContainerGetSpaceInfo
APFSContainerMigrateMediaKeys
APFSContainerResize
APFSContainerResizeEx
APFSContainerSetDefrag
APFSContainerStitchVolumeGroup
APFSContainerWipeVolumeKeys
APFSContainerWriteBurstStats
```

高风险注意：`APFSContainerResize*`、`APFSContainerWipeVolumeKeys` 这类接口可能影响磁盘布局或密钥材料，不建议在真实设备/主系统上实验。

### Volume Group / 系统卷组 API

```c
APFSContainerVolumeGroupAdd
APFSContainerVolumeGroupGet
APFSContainerVolumeGroupGetFirmlinks
APFSContainerVolumeGroupGetSystemAndDataVolumes
APFSContainerVolumeGroupGetVolumes
APFSContainerVolumeGroupRemove
APFSContainerVolumeGroupSyncUnlockRecords
```

这些与现代 macOS 的 System/Data volume group、firmlink、系统卷组结构高度相关。

### Volume / 卷级 API

```c
APFSVolumeCreate
APFSVolumeCreateForMSU
APFSVolumeDelete
APFSVolumeGetDefrag
APFSVolumeGetHint
APFSVolumeGetPurgeableSpace
APFSVolumeGetSiDPState
APFSVolumeGetSpaceInfo
APFSVolumeInfoForUnmountedDisk
APFSVolumePauseCrypto
APFSVolumePayloadGet
APFSVolumePayloadSet
APFSVolumePerformOfflinePurge
APFSVolumeQueryCryptoProgress
APFSVolumeRemoveHint
APFSVolumeResumeCrypto
APFSVolumeRole
APFSVolumeRoleFind
APFSVolumeSetDefrag
APFSVolumeSetHint
APFSVolumeUpdateBounds
```

`APFSVolumeDelete` 在样例代码中被直接通过 `dlsym` 调用；这确认它不仅出现在 `.tbd`，也被第三方实验性代码实际解析使用。

### Crypto / FileVault / Unlock Record 相关 API

```c
APFSVolumeAddUnlockRecords
APFSVolumeAddUnlockRecordsWithOptions
APFSVolumeBindNewKEKToVEK
APFSVolumeBindNewKEKToVEKWithOptions
APFSVolumeConvertToUserCrypto
APFSVolumeDisableFileVault
APFSVolumeDisableFileVaultWithOptions
APFSVolumeEnableFilevault
APFSVolumeEnableFilevaultWithOptions
APFSVolumeEnableUserProtection
APFSVolumeEnableUserProtectionWithOptions
APFSVolumeEscrowVEK
APFSVolumeGeneratePersonalRecoveryKey
APFSVolumeGetUnlockRecord
APFSVolumeGetVEKState
APFSVolumeGetWVEK
APFSVolumeListCFUUIDsOfUnlockRecords
APFSVolumeListUUIDsOfUnlockRecords
APFSVolumeLock
APFSVolumeMigrateMediaKey
APFSVolumeNeedsCryptoMigration
APFSVolumeRemoveUnlockRecord
APFSVolumeResetUnlockRecord
APFSVolumeResetUnlockRecordWithOptions
APFSVolumeSetUnlockRecord
APFSVolumeTranscribePFK
APFSVolumeUnlockAnyUnlockRecord
APFSVolumeUnlockAnyUnlockRecordWithOptions
APFSVolumeUnlockGetUnlockRecordState
APFSVolumeUnlockUnlockRecord
APFSVolumeUnlockUnlockRecordWithOptions
APFSVolumeUpdateUnlockRecord
APFSVolumeUpdateUnlockRecordWithOptions
APFSVolumeVerifyUnlockRecord
APFSVolumeVerifyUnlockRecordWithOptions
```

这里的 `VEK`、`KEK`、`PFK` 明显指向 APFS 加密密钥管理链路。Apple 官方安全文档也强调 APFS 是以加密为核心设计的文件系统。([苹果支持][2])

### Stream / Restore / Fingerprint API

```c
APFSStreamCreateEstimateProgress
APFSStreamCreateFinish
APFSStreamCreatePrepare
APFSStreamCreateRead
APFSStreamFingerprintFinish
APFSStreamFingerprintPrepare
APFSStreamFingerprintWrite
APFSStreamRestoreFinish
APFSStreamRestorePrepare
APFSStreamRestoreWrite
```

这些看起来与 APFS 流式创建、校验、恢复有关，可能被系统恢复、迁移、克隆工具链使用。

### Capture / Prealloc API

```c
APFSCaptureCreatePreallocFile
APFSCaptureDeletePreallocFile
APFSCaptureExtendPreallocSizeForFile
APFSCaptureFinishCaptureForFile
APFSCaptureStartCaptureInFile
```

这些是较新版本里出现的导出符号，macOS 10.13 的 `.tbd` 中没有。 

### Misc / 工具类 API

```c
APFSDecodeMetricsString
APFSExtendedSpaceInfo
APFSGetFragmentationHistogram
APFSGetVolumeGroupID
APFSMakeCompatibleName
APFSOverProvModel
APFSPersonaVolumeNeedsCryptoMigration
APFSSetupMetadataRollingMediaKey
APFSStatistics
APFSStatisticsProcessContainer
APFSUniquifyName
```

### 导出的 CFString Key / 配置 Key

```c
kAPFSContainerBlocksizeKey
kAPFSContainerExtentAddressKey
kAPFSContainerExtentLengthKey
kAPFSContainerExtentsListKey
kAPFSContainerFSTypeKey
kAPFSContainerSizeKey
kAPFSContainerTidemarkKey

kAPFSStreamCreateEmbedCRC
kAPFSStreamCreateReadAlignment
kAPFSStreamRestoreSkipSnapshot

kAPFSVolumeAllowUnwrittenExtents
kAPFSVolumeCaseSensitiveKey
kAPFSVolumeContentProtectedKey
kAPFSVolumeCreateSynchronousKey
kAPFSVolumeEffaceableKey
kAPFSVolumeEncryptedACMKey
kAPFSVolumeEncryptedKey
kAPFSVolumeFSIndexKey
kAPFSVolumeGroupSiblingFSIndexKey
kAPFSVolumeNameKey
kAPFSVolumeNoAutomountAtCreateKey
kAPFSVolumeQuotaSizeKey
kAPFSVolumeReserveSizeKey
kAPFSVolumeRoleKey
kAPFSVolumeSkipEAPFSKey
```

这些通常用于 `CFDictionaryRef` 参数，例如创建卷、查询空间、设置 quota/reserve/role 等。私有头文件也列出了部分 key 和 APFS volume role 常量。

## 3. 私有头文件里能确认的函数原型

`APFS.h` 中明确声明了部分函数，例如：

```c
int APFSCancelContainerResize(os_unfair_lock_t lock);
int APFSContainerDefrag(const char *bsdName);
int APFSContainerEFIEmbed(const char *bsdName, const char **Ptr, size_t PtrSize);
int APFSContainerEFIGetVersion(const char *bsdName, const char **Ptr, size_t PtrSize, void *outputStruct);
int APFSContainerGetBootDevice(CFStringRef *container);
int APFSContainerGetDefrag(const char *bsdName, int *buf);
int APFSContainerGetFreeExtentHistogram(io_service_t device, CFDictionaryRef dict);
int APFSContainerGetMaxVolumeCount(const char *device, CFIndex *buf);
int APFSContainerGetMinimalSize(const char *device, CFIndex *buf);
int APFSContainerMigrateMediaKeys(const char *container);
int APFSContainerSetDefrag(const char *bsdName, int defrag);
int APFSContainerStitchVolumeGroup(const char *bsdName);
int APFSContainerVolumeGroupRemove(const char *bsdName, uuid_t uuid);
int APFSContainerVolumeGroupSyncUnlockRecords(const char *bsdName, uuid_t uuid);
int APFSContainerWipeVolumeKeys(const char *bsdName);
int APFSExtendedSpaceInfo(const char *device, CFDictionaryRef dict);
int APFSGetVolumeGroupID(const char *device, uuid_t uuid);
int APFSVolumeCreate(const char *device, CFDictionaryRef dict);
int APFSVolumeCreateForMSU(const char *device, CFDictionaryRef dict);
int APFSVolumeDelete(const char *device);
int APFSVolumeRole(const char *device, short *role, CFMutableArrayRef *buf);
int APFSVolumeRoleFind(const char *device, short role, CFMutableArrayRef *buf);
```

注意：`.tbd` 只能确认“导出符号名”，不能确认 ABI、参数类型、所有权规则或错误语义；头文件也不完整。

## 4. 版本差异要点

macOS 10.13 的 APFS.framework 导出集中在 resize、space info、volume create/delete、encryption、unlock record 等基础能力；macOS 15.1 中增加了 capture、volume group、FileVault/options、offline purge、purgeable space、stream restore skip snapshot 等更多符号。 

一个典型变化是早期符号使用：

```c
APFSVolumeEnableEncryption
APFSVolumeDisableEncryption
```

较新版本则更偏向：

```c
APFSVolumeEnableFilevault
APFSVolumeDisableFileVault
APFSVolumeEnableFilevaultWithOptions
APFSVolumeDisableFileVaultWithOptions
```

## 5. 本机验证命令

在目标 macOS 上建议直接验证，不要只依赖网上 `.tbd`：

```bash
FRAMEWORK="/System/Library/PrivateFrameworks/APFS.framework/Versions/A/APFS"

nm -gU "$FRAMEWORK" 2>/dev/null \
  | awk '{print $3}' \
  | grep -E '^(APFS|kAPFS)' \
  | sort
```

如果实体二进制在 dyld shared cache 里，需要先抽取 shared cache，再对抽取出的 APFS binary 做 `nm` / `otool` / `jtool2` / `class-dump` / Hopper 分析。公开分析文章也展示了从 dyld shared cache 抽取私有框架并检查依赖链的流程。([Juan Cruz Viotti][1])

## 6. 使用判断

这些符号适合做逆向、系统研究、取证工具验证或兼容性探测；不适合作为生产依赖。原因是：它们属于私有框架，Apple 没有公开稳定 ABI 承诺；不同 macOS/iOS/tvOS 版本的导出集合明显变化；并且其中一些接口具备删除卷、调整容器、擦除密钥等破坏性能力。

## 7. 本机逆向补充结论

下面这些结论不是来自 `.tbd` 或私有头文件，而是来自当前主机上的系统二进制反汇编、导入表和字符串证据。

### `APFSStatisticsProcessContainer`

- `/System/Library/Filesystems/apfs.fs/Contents/Resources/apfs_stats` 明确静态导入 `APFSStatisticsProcessContainer`，不是死符号。
- 当前主机上暂未观察到 `APFSStatistics` 本体被系统客户端直接导入；至少在 `apfs_stats` 中，实际被调用的是 `APFSStatisticsProcessContainer`。
- 反汇编显示它的调用点大致是：

```c
APFSStatisticsProcessContainer(container_io_service,
                               include_extended_flag,
                               mutable_dictionary_out,
                               NULL);
```

- 这里第一参数更像 `io_service_t` / `io_registry_entry_t` 级别的 container service，而不是 BSD 名或 `const char *`。
- 第二参数来自 `apfs_stats -e`，明显是 “是否包含扩展统计” 的布尔/位标志。
- 第三参数是 `CFDictionaryCreateMutable(...)` 创建出来的可变字典；调用后客户端会大量 `CFDictionaryGetValue` / `CFArray*` 遍历结果。
- 这意味着它是当前最像“可恢复出稳定只读 ABI”的接口之一。
- 在本仓库新增的 `apfs-poc stats --device <disk>` 探针里，container 解析已经跑通：
  `disk1 -> disk1`，`disk3s5 -> disk3`。
- 但实际调用在当前执行上下文里统一返回 `-536870174`，也就是 `(iokit/common) not permitted`；这和系统自带 `/System/Library/Filesystems/apfs.fs/Contents/Resources/apfs_stats` 的运行时错误一致。
- 因此，当前更可靠的结论是：`APFSStatisticsProcessContainer` 的第一参恢复基本正确，但要拿到真实统计字典，还需要更高权限或不同执行上下文。

### `APFSVolumeInfoForUnmountedDisk`

- `/System/Library/CoreServices/TimeMachine/backupd` 明确静态导入 `APFSVolumeInfoForUnmountedDisk`。
- 该调用点不是把裸 `char *` 直接传进去，而是先经由 Objective-C / CoreFoundation 侧对象构造，再把一个 out-slot 指针作为第二参数传入。
- 这使得当前把它假定为 `int (*)(const char *, CFDictionaryRef)` 的原型很可疑；第一参数更像 `CFStringRef` / `NSString *` 这类对象，而不是单纯 C 字符串。
- 现有 `apfs-poc` 里对这个符号的大量 `SIGTRAP`，很可能就是第一参数类型假设错了，而不是只有第二参数错。
- 临时只读验证显示，`CFStringRef("/dev/disk3s5")` 搭配 mutable dictionary / dictionary slot 不会崩溃，但返回 `1` 且字典为空；`CFStringRef("/System/Volumes/Data")` 返回 `2`；`CFStringRef("disk3s5")` 在非空第二参数下会 `SIGSEGV`。
- 本仓库现在新增 `apfs-poc apfs-api --name APFSVolumeInfoForUnmountedDisk --device <disk> --scenario volume-info-cfstring-readonly` 的正式场景。
- 该场景在隔离子进程内枚举 `CFStringRef` 形式的 BSD name、`/dev/<disk>` 和挂载路径，并测试 `null`、mutable dictionary、dictionary out-slot、CFType out-slot、CFDictionary out-slot、raw out-slot；它是只读探测，不调用任何会修改 APFS 容器状态的 API。
- 当前在 `disk3s5` 上的正式 artifact 跑满 18 个 case：5 个 `CFStringRef("disk3s5")` 非空第二参数 case 仍 `SIGSEGV`；其余 13 个 case 返回错误码但不崩溃；没有 case 返回成功。
- `/dev/disk3s5` + mutable dictionary / mutable dictionary out-slot 均返回 `1`，且观察到空 dictionary；`/System/Volumes/Data` + 非空第二参数返回 `2`。这比裸 `char *` 路径更接近真实 ABI，但还缺能使接口填充 volume info 的调用上下文或参数形态。

### `APFSStreamCreateRead` 与整组 `APFSStream*`

- `/usr/sbin/asr` 明确静态导入：

```c
APFSStreamCreatePrepare
APFSStreamCreateRead
APFSStreamCreateEstimateProgress
APFSStreamCreateFinish
APFSStreamRestorePrepare
APFSStreamRestoreWrite
APFSStreamRestoreFinish
```

- `asr(8)` 文档里也明确提到 APFS restore 的 replication 路径；反汇编字符串还能看到 `start replicate` / `stop replicate`，这和 `APFSStream*` 调用点对应得上。
- 调用链已经能在反汇编里观察到标准阶段化模式：

```c
CreatePrepare -> CreateRead -> CreateEstimateProgress -> CreateFinish
RestorePrepare -> RestoreWrite -> RestoreFinish
```

- 这说明 `APFSStream*` 不是边缘接口，而是 APFS replication / restore 主路径的一部分。
- 本仓库现在已经新增 `apfs-poc apfs-api --name <symbol> --device <disk> --scenario <stream-create|stream-restore>` 的场景化 runner，并已经对以下符号生成 artifact：

```text
APFSStreamCreatePrepare
APFSStreamCreateRead
APFSStreamCreateEstimateProgress
APFSStreamCreateFinish
APFSStreamRestorePrepare
APFSStreamRestoreWrite
APFSStreamRestoreFinish
```

- 当前在 `disk3s5` 上的运行结果有一致特征：两条场景链都会在 `Prepare` 这一步就返回 `(iokit/common) invalid argument`，stream handle 仍为空。
- 这说明当前恢复出来的参数个数和 out-slot 位置大概率是对的，但第一参数对应的具体“输入上下文”仍未恢复出来，不能用 `NULL` 占位通过前置检查。

### `kAPFSVolumeFSIndexKey` 与 `kAPFSVolumeGroupSiblingFSIndexKey`

- `/usr/sbin/asr`、`apfs_boot_util`、`BootabilityBrain`、`devicerecoveryd`、`NRDUpdateBrainLibrary` 都导入了 `kAPFSVolumeFSIndexKey`；其中多处还弱导入了 `kAPFSVolumeGroupSiblingFSIndexKey`。
- `asr` 的反汇编显示这两个 key 会被写进 `CFMutableDictionary`，随后传给 `APFSVolumeCreate` / `APFSVolumeCreateForMSU`。
- 这使它们更像 “volume group 内部卷序号 / 兄弟卷序号” 的创建参数，而不是普通查询字段。
- 本仓库现在新增 `apfs-poc apfs-api --name APFSVolumeCreate --device <disk> --scenario volume-create-fsindex-dry-run` 和 `--name APFSVolumeCreateForMSU` 的 dry-run 场景。
- 该场景只解析 `APFSVolumeCreate*` 函数符号、解析相关 `kAPFSVolume*Key` 常量并构造候选 `CFDictionary` artifact；它明确记录 `live_call_invoked:false`，不会调用 `APFSVolumeCreate*`，也不会创建 APFS 卷。
- 当前 dry-run 候选包含 `kAPFSVolumeNameKey`、`kAPFSVolumeRoleKey`、`kAPFSVolumeFSIndexKey`、`kAPFSVolumeGroupSiblingFSIndexKey`、`kAPFSVolumeCreateSynchronousKey`、`kAPFSVolumeNoAutomountAtCreateKey`、`kAPFSVolumeCaseSensitiveKey`，用于验证 key 常量值和 create-option 字典形态。

### `APFSContainerVolumeGroupGetFirmlinks`

- 本机暂未抓到系统二进制直接导入 `APFSContainerVolumeGroupGetFirmlinks`。
- 但 `apfs_boot_util`、`apfs.util`、`mount_apfs` 都明确导入了 `APFSContainerStitchVolumeGroup`。
- 相关字符串包括 `failed to stitch firmlinks for root device %s` 和 `stitches and creates synthetic objects on root volume group`。
- 这说明 firmlink 能力在系统启动路径中是真实存在的，只是当前更可能被封装在 `StitchVolumeGroup` 或相邻卷组接口后面，而不是单独公开调用。
- 本仓库现在新增 `apfs-poc apfs-api --name APFSContainerVolumeGroupGetFirmlinks --device <disk> --scenario firmlink-readonly-dry-run` 和 `--name APFSContainerStitchVolumeGroup` 的正式场景。
- `APFSContainerVolumeGroupGetFirmlinks` 场景在隔离子进程内枚举 C 字符串 / `CFStringRef` 形式的 BSD name 与 `/dev/<disk>`，并测试 null、mutable dictionary、dictionary out-slot、CFType out-slot、CFArray out-slot、raw out-slot；它不调用已知变更型 API。
- 当前在 `disk3s5` 上的 artifact 跑满 24 个 case：0 个成功，15 个返回错误，9 个 `SIGSEGV` 被隔离捕获；返回码集中为 `49231` 与 `49154`，后者映射为 `(os/unix) file or directory does not exist`。
- `APFSContainerStitchVolumeGroup` 场景只解析符号并记录候选输入，artifact 明确记录 `live_call_invoked:false`；当前符号解析成功，但没有调用该 API，因为它的系统字符串说明会 stitch/create synthetic objects，具备变更风险。

### `APFSVolumePayloadGet`

- 本机暂未抓到明显的用户态系统客户端导入它。
- 但在可检索到的启动日志里，`MKB_INIT` 会打印 `APFSVolumePayloadGet len received to be 34`，随后把得到的 cookie 交给 `AppleSEPKeyStore` / keybag 初始化路径。
- 这更像“取卷级小型 payload / cookie / keybag 关联材料”的接口，而不是通用元数据查询 API。
- 因而它值得继续深挖，但当前更像加密/引导链路接口，而不是文件系统常规管理接口。
- 本仓库现在新增 `apfs-poc apfs-api --name APFSVolumePayloadGet --device <disk> --scenario volume-payload-get-capture` 的正式场景。
- 该场景在隔离子进程内枚举 C 字符串 / `CFStringRef` 形式的 BSD name 与 `/dev/<disk>`，并测试 pointer out + `size_t`、pointer out + `uint64_t`、caller buffer + `size_t`、caller buffer + `uint64_t`、CFType out-slot 五类候选布局。
- 按用户确认，场景允许在 artifact 中保存完整 payload；如果某个 case 返回成功并给出 payload，本仓库会写入 `payload_length`、`payload_hex` 和完整 `payload_bytes`。
- 当前在 `disk3s5` 上的 artifact 跑满 20 个 case：0 个成功，15 个返回错误，5 个 `SIGSEGV` 被隔离捕获，未返回任何 payload；C 字符串输入统一返回 `-536870174` / `(iokit/common) not permitted`，`CFStringRef("/dev/disk3s5")` 返回 `49154` / `(os/unix) file or directory does not exist`。

[1]: https://www.jviotti.com/2023/11/20/exploring-macos-private-frameworks.html?utm_source=chatgpt.com "Exploring macOS private frameworks"
[2]: https://support.apple.com/guide/security/role-of-apple-file-system-seca6147599e/web?utm_source=chatgpt.com "Role of Apple File System"

以下是上一条回答中实际采用或读取过的链接。

## 主要资料

1. macOS 15.1 `APFS.tbd`
   [https://github.com/plentico/osxcross-target/blob/4e2b394d2ccd7f1ab98ff5b3b7c52f96318c0ab9/SDK/MacOSX15.1.sdk/System/Library/PrivateFrameworks/APFS.framework/Versions/A/APFS.tbd](https://github.com/plentico/osxcross-target/blob/4e2b394d2ccd7f1ab98ff5b3b7c52f96318c0ab9/SDK/MacOSX15.1.sdk/System/Library/PrivateFrameworks/APFS.framework/Versions/A/APFS.tbd)

2. macOS 10.13 `APFS.tbd`
   [https://github.com/phracker/MacOSX-SDKs/blob/041600eda65c6a668f66cb7d56b7d1da3e8bcc93/MacOSX10.13.sdk/System/Library/PrivateFrameworks/APFS.framework/Versions/A/APFS.tbd](https://github.com/phracker/MacOSX-SDKs/blob/041600eda65c6a668f66cb7d56b7d1da3e8bcc93/MacOSX10.13.sdk/System/Library/PrivateFrameworks/APFS.framework/Versions/A/APFS.tbd)

3. iOS/tvOS APFS `.tbd`
   [https://github.com/palera1n/jbinit/blob/12f16dd7835e24ca8b54bcd812dc2e14f80487ae/src/libs/APFS.tbd](https://github.com/palera1n/jbinit/blob/12f16dd7835e24ca8b54bcd812dc2e14f80487ae/src/libs/APFS.tbd)

4. 私有头文件 `APFS.h`
   [https://github.com/Torrekie/apple_internal_sdk/blob/eea62c4aec62808bc10c5ce94727c2ff12c3a333/System/Library/PrivateFrameworks/APFS.framework/Headers/APFS.h](https://github.com/Torrekie/apple_internal_sdk/blob/eea62c4aec62808bc10c5ce94727c2ff12c3a333/System/Library/PrivateFrameworks/APFS.framework/Headers/APFS.h)

5. 私有头文件 `APFSConstants.h`
   [https://github.com/Torrekie/apple_internal_sdk/blob/eea62c4aec62808bc10c5ce94727c2ff12c3a333/System/Library/PrivateFrameworks/APFS.framework/Headers/APFSConstants.h](https://github.com/Torrekie/apple_internal_sdk/blob/eea62c4aec62808bc10c5ce94727c2ff12c3a333/System/Library/PrivateFrameworks/APFS.framework/Headers/APFSConstants.h)

## 示例代码 / 调用验证

6. `APFSContainerResize` 示例
   [https://github.com/HoolockLinux/docs/blob/691aa97a9b2813908daf3469847d4a751afa5f5e/tools/resize.c](https://github.com/HoolockLinux/docs/blob/691aa97a9b2813908daf3469847d4a751afa5f5e/tools/resize.c)

7. `APFSVolumeDelete` 示例
   [https://github.com/KpwnZ/APFSDelete/blob/2ead43ff0bed694bf2e60845bc2383f56ec04fdd/main.mm](https://github.com/KpwnZ/APFSDelete/blob/2ead43ff0bed694bf2e60845bc2383f56ec04fdd/main.mm)

## 辅助资料

8. APFS.framework 相关 Mach-O diff / 依赖信息
   [https://github.com/blacktop/ipsw-diffs/blob/36bc9ed893c1247f2a5089635c75f6511328da8f/15_3_2_24D81__vs_15_4_24E248/MACHOS/psm.md](https://github.com/blacktop/ipsw-diffs/blob/36bc9ed893c1247f2a5089635c75f6511328da8f/15_3_2_24D81__vs_15_4_24E248/MACHOS/psm.md)

9. macOS 私有框架 / dyld shared cache 分析文章
   [https://www.jviotti.com/2023/11/20/exploring-macos-private-frameworks.html](https://www.jviotti.com/2023/11/20/exploring-macos-private-frameworks.html)

10. Apple Platform Security: Role of Apple File System
    [https://support.apple.com/guide/security/role-of-apple-file-system-seca6147599e/web](https://support.apple.com/guide/security/role-of-apple-file-system-seca6147599e/web)
