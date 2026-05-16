# Outdated
# macOS 高性能 Everything 式文件名索引器项目总纲

## 1. 项目定位

本项目目标是在 macOS 上实现一个接近 Windows Everything 体验的高性能文件名搜索工具。

核心目标不是替代 Spotlight 的全文搜索和 metadata 搜索，而是构建一个专注于 **文件名 / 路径 / 文件系统对象索引** 的搜索系统：

- 首次建立全量索引；
- 后台或下次启动时增量更新；
- 查询时不扫描文件系统，而是查询本地索引；
- 支持隐藏文件、包内容、系统路径、外接卷等更可控的索引范围；
- 在文件名搜索体验上尽量接近 Everything。

## 2. 项目愿景

实现一个 macOS 上的高性能文件名搜索器：

```text
首次建库：扫描文件系统，建立完整索引
平时运行：监听文件系统变更，增量维护索引
程序未运行：下次启动通过 FSEvents 补离线期间的变更
查询阶段：毫秒级查询本地索引
异常情况：事件丢失或日志失效时自动重扫相关目录或卷
```

最终体验目标：

```bash
sf appex
sf -e pdf report
sf --path Library Cache
sf --type app Xcode
sf --recent 7d screenshot
```

或者通过 GUI / 菜单栏应用实现类似 Everything 的实时搜索界面。

## 3. 非目标

本项目第一阶段不以以下能力为主：

- 不做全文内容索引；
- 不做 OCR；
- 不做 Spotlight metadata importer 的完整替代；
- 不做语义搜索；
- 不保证绕过 macOS 权限模型；
- 不直接解析 `.fseventsd` 私有文件；
- 不依赖未公开 APFS 内部结构。

项目重点是：

```text
文件名
路径
扩展名
文件类型
大小
时间
目录关系
文件系统对象 ID
```

## 4. 背景与问题

### 4.1 searchfs 为什么不是瞬间的

`searchfs` 的优势是它通过 macOS / Darwin 的文件系统接口在 APFS / HFS+ catalog 层面搜索文件名，通常比递归 `find` 快很多。

但是它的工作模型仍然是：

```text
每次查询 → 搜索整个 volume catalog → 返回匹配结果
```

因此它不是 Everything 那种体验。

Everything 的核心模型是：

```text
预先建立索引 → 后台维护索引 → 查询时只查内存 / 本地数据库
```

也就是说，Everything 的“瞬间”不是因为每次搜索文件系统很快，而是因为它把成本提前支付了。

### 4.2 macOS 与 Windows 的关键差异

Windows Everything 主要依赖 NTFS / ReFS 的底层能力：

```text
MFT enumeration
USN Journal
FileReferenceNumber
ParentFileReferenceNumber
Rename old/new records
Persistent change log
```

macOS/APFS 公开接口没有完全等价的对象级变更日志。

macOS 侧可用能力主要是：

```text
getattrlistbulk / getattrlist
FSEvents
searchfs
fsgetpath
Endpoint Security，可选
```

因此 macOS 方案不能简单复制 Everything，而要在用户态补齐一套索引和一致性机制。

## 5. 核心设计原则

### 5.1 查询阶段绝不扫描文件系统

查询应该只查本地索引：

```text
用户输入 query
    ↓
解析 query
    ↓
查询倒排索引 / FTS / mmap index
    ↓
重建路径
    ↓
返回结果
```

不应该是：

```text
用户输入 query
    ↓
searchfs / find / readdir
    ↓
等待文件系统扫描
```

### 5.2 不把 path 当主键

完整路径不适合作为主键。

原因：

- 目录移动会导致整棵子树路径变化；
- 目录改名会影响所有子孙路径；
- 同一文件对象可能有多个硬链接；
- FSEvents 中路径可能已经不存在；
- rename / move 难以直接关联。

正确主键应是：

```text
volume_uuid + file_id
```

目录关系通过：

```text
parent_file_id + name
```

维护。

### 5.3 FSEvents 只作为变更提示

FSEvents 不应被当成精确、完整、逐对象的日志。

更准确的模型是：

```text
FSEvents 告诉我们：某些路径或子树可能变了
索引器负责：重新扫描相关目录，与旧 snapshot 做 diff
```

### 5.4 增量优先，重扫兜底

正常情况：

```text
FSEvents replay → 局部更新索引
```

异常情况：

```text
MustScanSubDirs → 子树重扫
KernelDropped/UserDropped → 监控 root 或 volume 重扫
volume UUID 变化 → 全量重建
FSEvents 历史不可用 → 全量重建
```

## 6. 总体架构

```text
sfindexed / LaunchDaemon
  ├─ Volume Manager
  │   ├─ 枚举 APFS / HFS+ / 外接卷
  │   ├─ 保存 volume UUID / device id / fsid
  │   ├─ 记录 last FSEvent ID
  │   └─ 检测卸载、挂载、UUID 变化
  │
  ├─ Full Crawler
  │   ├─ getattrlistbulk / getattrlist
  │   ├─ 读取 file_id / parent_id / name / type / time / flags
  │   ├─ 建立 objects 表
  │   └─ 建立 dirents 表
  │
  ├─ Event Ingestor
  │   ├─ FSEvents per-disk stream
  │   ├─ file-level events
  │   ├─ offline replay
  │   ├─ dropped event 检测
  │   └─ must-rescan 检测
  │
  ├─ Diff Engine
  │   ├─ 重扫受影响目录
  │   ├─ 对比旧 snapshot 与当前目录状态
  │   ├─ 识别 create / delete / rename / move
  │   ├─ 维护 tombstone / orphan
  │   └─ 修正对象关系图
  │
  ├─ Index Engine
  │   ├─ basename index
  │   ├─ extension index
  │   ├─ path component index
  │   ├─ trigram inverted index
  │   ├─ type / size / time filters
  │   └─ mmap / SQLite / LMDB backend
  │
  └─ Query Server
      ├─ Unix domain socket / XPC
      ├─ CLI client
      ├─ GUI client
      └─ 权限过滤
```

## 7. 模块说明

### 7.1 Volume Manager

负责管理所有被索引的 volume。

需要保存：

```text
volume_uuid
mount_path
device_id
fsid
file_system_type
last_event_id
last_full_scan_time
index_generation
index_status
```

主要职责：

- 发现可索引 volume；
- 判断 volume 是否支持快速索引；
- 处理外接盘挂载 / 卸载；
- 检测 volume UUID 是否变化；
- 管理每个 volume 的独立索引状态；
- 对不支持快速 API 的 volume 使用 fallback 策略。

Volume 类型策略：

```text
APFS:
  主目标，优先支持

HFS+:
  可支持

exFAT / FAT:
  可 fallback 到递归扫描

网络盘:
  默认不索引，或用户显式开启

系统只读卷:
  可索引，但需注意权限和路径映射

/System/Volumes/Data:
  重点索引目标
```

### 7.2 Full Crawler

Full Crawler 用于首次建库、全量重建、子树重扫。

首选接口：

```text
getattrlistbulk
getattrlist
```

原因：

- 比 `readdir + stat` 系统调用更少；
- 可以批量读取目录项属性；
- 可以获取 file ID 和 parent ID；
- 适合构建对象图。

Crawler 需要读取：

```text
name
file_id
parent_file_id
type
size
mtime
ctime
birthtime
flags
nlink
permissions
uid
gid
```

不建议把 `searchfs` 当作主建库方式。

`searchfs` 的定位：

```text
可选辅助
调试工具
未建库时临时查询
按名字做一次性快速搜索
```

而不是：

```text
完整索引器的数据来源
```

### 7.3 Event Ingestor

Event Ingestor 负责接收 FSEvents。

使用策略：

```text
per-disk FSEvents stream
保存 last_event_id
下次启动从 last_event_id replay
开启 file-level events
```

正常启动流程：

```text
for each volume:
  load volume_uuid
  load last_event_id

  if volume_uuid mismatch:
      full_rebuild(volume)
  else:
      start FSEventStreamCreateRelativeToDevice(
          device,
          sinceWhen = last_event_id
      )

      replay events
      update index
      persist latest event id
```

FSEvents 事件不直接写索引，而是进入变更队列：

```text
event path
event flags
event id
volume id
received time
```

然后交给 Diff Engine 处理。

### 7.4 Diff Engine

Diff Engine 是项目可靠性的核心。

它负责把 FSEvents 的路径提示转化为数据库更新。

基本流程：

```text
rescan_directory(path):
  current_children = 当前目录真实状态
  old_children = 数据库中的旧 snapshot

  compare current_children with old_children

  current 有，old 没有:
      create 或 move-in

  old 有，current 没有:
      delete 或 move-out

  file_id 相同，name 不同:
      rename

  file_id 相同，parent_id 不同:
      move

  metadata 不同:
      update attributes
```

不要只根据路径判断。

应尽量基于：

```text
volume_uuid
file_id
parent_file_id
name
birthtime
ctime
type
```

判断对象身份。

### 7.5 Index Engine

Index Engine 负责让查询阶段达到毫秒级。

MVP 可以使用：

```text
SQLite WAL
SQLite FTS5
自定义 trigram 表
```

高性能版本可以使用：

```text
LMDB
mmap
自定义倒排索引
Roaring bitmap
sorted posting lists
string pool
```

推荐索引：

```text
basename index
case-folded basename index
extension index
path component index
type index
mtime index
size index
directory-only index
application bundle index
package content index
```

针对模糊包含搜索：

```text
query: appex

normalize:
  appex

trigrams:
  app, ppe, pex

posting list intersection:
  ids(app) ∩ ids(ppe) ∩ ids(pex)

final filter:
  name_folded contains "appex"
```

### 7.6 Query Server

Query Server 对外提供搜索接口。

可选通信方式：

```text
Unix domain socket
XPC
local HTTP，仅开发调试
```

CLI 示例：

```bash
sf appex
sf -e pdf report
sf --type dir cache
sf --path Library Preferences
sf --recent 7d screenshot
sf --volume MacintoshHD xcode
```

查询流程：

```text
parse query
normalize terms
select candidate posting lists
intersect / union
apply filters
permission check
reconstruct path
rank results
return
```

## 8. 数据模型

### 8.1 volumes

```sql
CREATE TABLE volumes (
  volume_id INTEGER PRIMARY KEY,
  volume_uuid TEXT UNIQUE NOT NULL,
  mount_path TEXT NOT NULL,
  fsid BLOB,
  dev INTEGER,
  fs_type TEXT,
  last_event_id INTEGER,
  last_full_scan_time INTEGER,
  index_generation INTEGER,
  status TEXT
);
```

### 8.2 objects

```sql
CREATE TABLE objects (
  volume_id INTEGER NOT NULL,
  file_id INTEGER NOT NULL,
  type INTEGER,
  size INTEGER,
  mtime_ns INTEGER,
  ctime_ns INTEGER,
  birthtime_ns INTEGER,
  flags INTEGER,
  uid INTEGER,
  gid INTEGER,
  mode INTEGER,
  nlink INTEGER,
  generation INTEGER,
  deleted INTEGER DEFAULT 0,
  PRIMARY KEY (volume_id, file_id)
);
```

### 8.3 dirents

```sql
CREATE TABLE dirents (
  volume_id INTEGER NOT NULL,
  parent_file_id INTEGER NOT NULL,
  name TEXT NOT NULL,
  name_folded TEXT NOT NULL,
  extension TEXT,
  child_file_id INTEGER NOT NULL,
  generation INTEGER,
  deleted INTEGER DEFAULT 0,
  PRIMARY KEY (volume_id, parent_file_id, name)
);
```

### 8.4 events

```sql
CREATE TABLE events (
  event_id INTEGER,
  volume_id INTEGER,
  path TEXT,
  flags INTEGER,
  processed INTEGER DEFAULT 0,
  received_at INTEGER
);
```

### 8.5 tombstones

```sql
CREATE TABLE tombstones (
  volume_id INTEGER,
  file_id INTEGER,
  parent_file_id INTEGER,
  name TEXT,
  seen_missing_at INTEGER,
  generation INTEGER,
  PRIMARY KEY (volume_id, file_id, parent_file_id, name)
);
```

## 9. 路径重建策略

不要长期依赖完整路径作为唯一真相。

推荐方式：

```text
file_id → parent_file_id → parent_file_id → ... → root
```

按需拼接路径。

例如：

```text
foo.appex
  parent = X
X
  parent = Application Support
Application Support
  parent = Library
Library
  parent = joe
joe
  parent = Users
```

最终显示：

```text
/Users/joe/Library/Application Support/X/foo.appex
```

优点：

- 目录移动时只改 parent 关系；
- 子树不需要批量更新；
- rename / move 更容易处理；
- 更接近 NTFS MFT 的对象关系模型。

可增加 path cache：

```text
path_cache(file_id, full_path, generation)
```

当父目录 generation 变化时失效。

## 10. 初始建库流程

为了避免 race condition，不能先扫描完再启动事件监听。

正确流程：

```text
1. 枚举 volume
2. 启动 FSEvents stream
3. 开始缓存扫描期间发生的事件
4. Full crawl volume
5. 写入 generation=N 的 snapshot
6. replay 扫描期间缓存的 FSEvents
7. 对受影响目录做二次 rescan
8. commit generation=N
9. 保存 last_event_id
10. 进入正常增量模式
```

这样可以避免扫描期间文件变化导致索引漏更新。

## 11. 增量更新流程

### 11.1 正常事件

```text
收到 event(path)
  ↓
找到 path 的父目录
  ↓
重扫父目录
  ↓
和旧 snapshot diff
  ↓
更新 objects / dirents / indexes
  ↓
保存 last_event_id
```

### 11.2 Rename / Move

处理原则：

```text
不立即把 missing path 当 delete
先标记 tombstone
继续处理同一批事件中的其他目录
如果在其他目录发现同一 file_id:
    判断为 move / rename
否则:
    判断为 delete
```

### 11.3 Delete

```text
旧 snapshot 中存在
当前目录中不存在
同一批事件其他目录也未发现相同 file_id
    ↓
mark deleted
remove from search index
保留短期 tombstone
```

### 11.4 Create

```text
当前目录中存在
旧 snapshot 中不存在
数据库中也没有相同 file_id
    ↓
insert object
insert dirent
add to search index
```

### 11.5 Directory Move

如果目录本身 file_id 不变，仅 parent 变化：

```text
update dirents for moved directory
update parent relationship
invalidate path cache for subtree
不批量重写所有子孙路径
```

## 12. FSEvents 异常处理

必须处理以下 flags / 状态：

```text
MustScanSubDirs
KernelDropped
UserDropped
EventIdsWrapped
RootChanged
Mount
Unmount
HistoryDone
```

处理策略：

```text
MustScanSubDirs:
  rescan subtree

KernelDropped / UserDropped:
  rescan watched root 或 entire volume

RootChanged:
  检查 volume UUID 和 mount path
  必要时重建

EventIdsWrapped:
  full rebuild

Unmount:
  标记 volume offline

Mount:
  检查 UUID
  replay events 或 full rebuild
```

## 13. 离线期间更新

项目应支持：

```text
程序未运行
系统仍记录 FSEvents
下次启动
从 last_event_id replay
修补索引
```

但是不能假设历史事件永远可用。

如果发生：

```text
FSEvents 历史被清理
volume 被其他系统修改
event ID 不连续
volume UUID 改变
事件被 drop
```

则必须 fallback：

```text
subtree rescan
或者 full volume rebuild
```

项目的一致性模型是：

```text
FSEvents 增量优先
snapshot diff 校正
rescan 兜底
periodic verification 防漂移
```

## 14. 权限与隐私模型

macOS 权限模型不能绕过。

如果只是普通用户进程：

```text
只能可靠索引当前用户有权限访问的路径
FSEvents 也可能只返回该用户可达目录的事件
```

如果目标是全盘索引：

```text
LaunchDaemon
privileged helper
Full Disk Access
root 权限
```

但这会带来隐私问题。

推荐架构：

```text
sfindexed-root:
  root / LaunchDaemon
  Full Disk Access
  负责系统级索引

sfquery-user:
  用户态客户端
  查询时按当前用户权限过滤结果
```

必须避免：

```text
普通用户通过索引看到其他用户私密文件路径
```

查询阶段需要 permission filtering。

## 15. Endpoint Security 可选增强

Endpoint Security 可作为运行时增强层。

作用：

```text
更精确地捕获 create / unlink / rename / write
获得进程信息
更好地区分 source / destination
```

但它不能替代 FSEvents。

原因：

```text
Endpoint Security 只适合运行时监控
不能补程序未运行期间的历史事件
部署需要权限、entitlement、签名和更复杂安全模型
```

推荐定位：

```text
FSEvents:
  主增量通道，支持离线 replay

Endpoint Security:
  可选运行时精确增强

snapshot diff:
  最终一致性保障
```

## 16. 与 Spotlight 的关系

本项目不是 Spotlight 的完整替代。

Spotlight 擅长：

```text
全文搜索
metadata 搜索
文件类型识别
内容索引
邮件 / 照片 / 文档语义
系统集成
```

本项目擅长：

```text
文件名搜索
路径搜索
隐藏文件搜索
package 内部搜索
开发者目录搜索
可控索引范围
毫秒级 filename query
更接近 Everything 的搜索体验
```

适合场景：

```text
开发者查找 .appex / .dylib / .framework / .plist
查找 node_modules 中的文件
查找隐藏配置
查找缓存目录
查找包内容
查找外接盘文件名
```

## 17. 性能目标

### 17.1 查询性能

目标：

```text
百万级文件:
  常见文件名包含查询 < 50ms

千万级文件:
  常见文件名包含查询 < 200ms

结果返回:
  支持分页
  首屏优先返回
```

### 17.2 增量更新性能

目标：

```text
单文件 create/delete/rename:
  秒级内更新索引

目录 rename/move:
  不批量重写子孙路径
  只更新父子关系并失效 path cache

程序离线后重启:
  优先 replay FSEvents
  避免全量重扫
```

### 17.3 首次建库

预期：

```text
取决于文件数量、磁盘速度、权限、volume 类型

普通用户目录:
  秒级到几十秒

全盘 APFS:
  几十秒到数分钟

异常或不支持快速 API 的 volume:
  可能更慢
```

## 18. 存储后端选择

### MVP

```text
SQLite WAL
FTS5
普通 B-tree index
trigram 辅助表
```

优点：

```text
实现简单
可调试
易迁移
事务可靠
```

缺点：

```text
极限性能不如自定义 mmap index
大量更新时需要优化
```

### 高性能版本

```text
LMDB
mmap files
自定义 string pool
自定义 posting lists
Roaring bitmap
增量 segment merge
```

优点：

```text
查询快
启动快
内存可控
适合 Everything 式体验
```

缺点：

```text
工程复杂度高
需要自己处理一致性、压缩、合并
```

推荐路线：

```text
先 SQLite MVP
再抽象 Storage Engine
最后替换为 mmap / LMDB 高性能后端
```

## 19. 查询语法设计

基础查询：

```bash
sf appex
sf xcode
sf report pdf
```

扩展名：

```bash
sf ext:appex
sf ext:pdf report
```

路径：

```bash
sf path:Library cache
sf path:"Application Support" sqlite
```

类型：

```bash
sf type:dir cache
sf type:file plist
sf type:app xcode
```

时间：

```bash
sf modified:<7d screenshot
sf created:2025..2026 thesis
```

大小：

```bash
sf size:>1GB dmg
sf size:<10MB plist
```

Volume：

```bash
sf volume:MacintoshHD appex
sf volume:ExternalDrive photos
```

组合：

```bash
sf ext:appex path:Xcode modified:<30d
```

## 20. 排序与 Ranking

默认排序可综合：

```text
basename 精确匹配优先
prefix match 优先
路径较短优先
最近访问 / 修改优先
应用 / 文档目录权重
隐藏 / 系统文件降权
用户主目录优先
```

示例 ranking：

```text
1. exact basename match
2. basename prefix match
3. basename contains match
4. path component match
5. full path contains match
```

## 21. 安全与隐私

必须考虑：

```text
数据库本身可能泄露文件路径
索引中可能包含敏感文件名
root daemon 不应把所有结果暴露给所有用户
```

措施：

```text
数据库权限限制
每用户查询过滤
敏感路径策略
可配置排除目录
可暂停索引
可清除索引
不上传任何数据
```

默认排除可考虑：

```text
.Trash
Time Machine snapshots
/private/var/folders 部分缓存
系统保护路径中不可访问部分
用户显式排除路径
```

## 22. 配置文件设计

示例：

```toml
[index]
include_hidden = true
include_packages = true
follow_symlinks = false
index_network_volumes = false
index_external_volumes = true

[volumes]
include = ["/System/Volumes/Data", "/Users"]
exclude = ["/Users/*/Library/Caches", "/private/tmp"]

[daemon]
use_fsevents = true
use_endpoint_security = false
periodic_verify_hours = 24

[query]
permission_filtering = true
max_results = 1000
```

## 23. MVP 里程碑

### P0: 技术验证

目标：

```text
证明可以建立本地文件名索引并快速查询
```

范围：

```text
扫描当前用户目录
使用 getattrlistbulk / readdir fallback
SQLite 存 objects / dirents
简单 LIKE / FTS 查询
CLI 返回结果
```

成果：

```bash
sfindex build ~/
sf search appex
```

验收：

```text
能索引用户目录
能搜索文件名
能返回完整路径
查询明显快于 find/searchfs 重复扫描
```

### P1: 基础 Everything 体验

目标：

```text
建立 daemon + 增量更新
```

范围：

```text
FSEvents per-volume stream
保存 last_event_id
程序重启后 replay 事件
处理 create/delete/rename
SQLite WAL
trigram 查询
```

成果：

```text
sfindexed 后台服务
sf CLI 客户端
离线期间变更可在下次启动修补
```

验收：

```text
新建文件后可搜索到
删除文件后结果消失
改名后结果更新
daemon 停止期间的变化可在重启后修补
```

### P2: 可靠性增强

目标：

```text
处理复杂变更和异常情况
```

范围：

```text
tombstone / orphan
目录移动
subtree rescan
dropped event fallback
volume UUID 校验
periodic verification
```

成果：

```text
大目录移动不导致索引错乱
事件丢失后能自动修复
外接盘重新挂载可识别
```

验收：

```text
移动大目录后路径正确
FSEvents dropped 后触发重扫
volume UUID 变化后触发重建
```

### P3: 全盘索引与权限模型

目标：

```text
支持更全面的系统级索引
```

范围：

```text
LaunchDaemon
Full Disk Access
root helper
多用户查询权限过滤
系统路径支持
```

成果：

```text
全盘 filename index
普通用户查询时不会泄露无权限路径
```

验收：

```text
能索引隐藏目录和 package 内容
能按用户权限过滤结果
能安全处理其他用户目录
```

### P4: 高性能存储引擎

目标：

```text
接近 Everything 的查询响应速度
```

范围：

```text
mmap index
string pool
compressed posting lists
Roaring bitmap
path cache
incremental segment merge
```

成果：

```text
千万级文件名索引
毫秒级查询
快速冷启动
```

验收：

```text
大规模索引下查询稳定
内存占用可控
启动无需全量加载数据库
```

### P5: GUI / 产品化

目标：

```text
提供完整用户体验
```

范围：

```text
菜单栏应用
实时搜索窗口
快捷键唤起
结果预览
打开文件 / 打开所在目录
索引状态面板
排除目录配置
```

成果：

```text
macOS Everything-style GUI
```

验收：

```text
普通用户无需命令行即可使用
索引状态清晰
搜索交互流畅
```

## 24. 项目风险

### 24.1 FSEvents 不等价于 USN Journal

风险：

```text
事件可能被合并、丢弃、清理
```

缓解：

```text
snapshot diff
subtree rescan
full rebuild fallback
periodic verification
```

### 24.2 权限复杂

风险：

```text
普通用户进程无法完整索引全盘
```

缓解：

```text
Full Disk Access
LaunchDaemon
permission filtering
明确安全边界
```

### 24.3 文件 ID 复用

风险：

```text
旧文件删除后新文件复用 file_id，导致误判
```

缓解：

```text
比较 birthtime / ctime / type / size / generation
使用 tombstone 有效期
异常时重扫
```

### 24.4 外接盘和网络盘

风险：

```text
不同文件系统能力不同
事件支持不一致
```

缓解：

```text
按 volume 类型选择策略
不支持快速索引则 fallback
允许用户禁用某些 volume
```

### 24.5 数据库过大

风险：

```text
全盘路径和索引占用大量磁盘
```

缓解：

```text
string interning
压缩 posting lists
不物化完整路径
path cache lazy
可配置索引范围
```

## 25. 预期最终成果

项目完成后，应交付以下成果：

### 25.1 核心 daemon

```text
sfindexed
```

能力：

```text
全量建库
FSEvents 增量更新
离线 replay
异常重扫
volume 管理
权限控制
```

### 25.2 CLI 客户端

```text
sf
```

能力：

```text
快速搜索文件名
按扩展名过滤
按路径过滤
按类型过滤
按时间/大小过滤
显示完整路径
打开文件或所在目录
```

### 25.3 索引数据库

能力：

```text
objects / dirents 对象图
倒排索引
trigram 搜索
path reconstruction
volume 状态记录
last_event_id 持久化
```

### 25.4 可选 GUI

能力：

```text
实时搜索框
结果列表
快捷键唤起
索引状态
配置页面
权限提示
```

### 25.5 文档

包括：

```text
README
架构文档
索引格式文档
FSEvents 一致性说明
权限模型说明
性能测试报告
故障恢复说明
```

## 26. 成功标准

项目成功的核心标准：

```text
1. 查询不扫描文件系统
2. 常见文件名查询达到毫秒级
3. daemon 停止期间的变化可在下次启动后补齐
4. rename / move / delete / create 能正确反映到索引
5. FSEvents 异常时能自动重扫修复
6. 大目录移动不会导致整棵子树路径重写
7. 支持隐藏文件和 package 内容
8. 查询结果不泄露用户无权限访问的路径
9. 支持 APFS 主卷和外接卷的基本索引
10. 用户体验接近 Everything 的文件名搜索
```

## 27. 一句话总结

本项目的核心不是把 `searchfs` 包成后台服务，而是构建一个 macOS 用户态 mini-MFT：

```text
getattrlistbulk 建立对象图
FSEvents 维护增量
snapshot diff 保证一致性
mmap / inverted index 提供毫秒级查询
searchfs 作为辅助而非核心
```

最终目标是在 macOS 上实现一个高性能、可恢复、可增量维护、接近 Everything 体验的文件名搜索系统。
