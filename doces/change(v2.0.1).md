# v2.0.1 变更方案

## 1. 目标与范围

v2.0.1 以现有 `group -> list -> skill` 雏形为基础，完成一套可运行、可监控、可维护的 Group 控制框架。

目标如下：

1. 以 Group 作为运行隔离单元。一个 Group 包含多个 SkillList，每个 SkillList 包含有序 Skill 链。
2. 同一个 Group 内，一个 Skill 只能被一个 SkillList 使用一次，禁止重复引用。
3. 同一时刻只允许一个 Group 处于运行状态。
4. Group 内的每条 SkillList 可以独立启动和停止，不能跨 Group 操作。
5. 每个 Group 使用自己的 memory，Skill 只访问所属 Group 的 memory。
6. 提供快捷、清晰的控制台，完成 Group、List、Skill 的配置和运行控制。
7. 控制台只展示当前运行 Group memory 的键名、类型和大小，不展示具体数据内容。
8. 让现有 `haikang_camera` 和 `camera_test` 适配新的 Group memory。

本阶段先完成控制台和两个示例 Skill 的 memory 适配，不修改 HTTP 后端接口，不引入跨进程 Skill 执行和复杂的数据可视化。控制台优先复用现有 HTTP API，Group 专属接口放到后续阶段。

## 2. 当前工程现状

### 2.1 已有能力

- `include/group/skillgroup.hpp` 已提供 `SkillGroup`，内部维护 Group 名称、组级 memory 和多个 `SkillList`。
- `include/group/skillList.hpp` 与 `group/skillList.cpp` 已提供 SkillList 的模式、周期、线程、init/run/end 调用流程。
- `include/group/memory.hpp` 与 `group/memory.cpp` 已提供基于 `std::map<std::string, std::any>` 的组级键值存储。
- `include/tools/threadController.hpp` 与 `tools/threadController.cpp` 已提供线程创建、运行、停止和 join。
- `include/tools/loadskills.hpp` 与 `tools/loadskills.cpp` 已将动态库入口拆成 `load()`、`runOnce()`、`end()`，并已改为接收 `sc::group::Memory*`。
- `www/index.html` 已有旧版 SkillList 控制台，可复用其 HTTP 调用、状态轮询、按钮反馈和整体视觉风格。
- `configs/skills.json` 已能描述现有两个 Skill，`configs/config.yaml` 已有运行路径和 Skill 独占配置。

### 2.2 需要先处理的基础问题

1. `group::Memory` 当前没有互斥保护，也没有键枚举、类型查询和大小查询接口，无法安全支持多 List 并发运行和控制台监控。
2. `group::Memory` 当前是独立的 `std::any` 实现，设计目标是不提前注册键值，Skill 在运行时直接创建和更新自己的键。它和旧版 `sc::tools::Memory` 的类型注册、JSON 处理、线程安全能力不属于同一条运行路径。
3. `LoadSkills` 已使用 `sc::group::Memory*`，但两个现有 Skill 的入口和成员仍按 `sc::tools::Memory*` 编写，存在 ABI 和编译接口断层。
4. `SkillGroup` 的生命周期清理、Skill 使用标记、List 删除和 Group 运行状态还没有统一的上层管理器。
5. 当前 `projects/main.cpp` 仍是旧版初始化骨架，尚未把 Group 状态、HTTP 服务和控制台真正接通。
6. 顶层构建配置中 `net`、`functions` 的接线仍处于注释或过渡状态，需要在实现阶段统一整理。

## 3. v2.0.1 总体架构

### 3.1 运行层级

```text
GroupManager
  └── SkillGroup
        ├── group::Memory
        └── SkillList
              ├── SkillInfo* -> LoadSkills
              ├── ThreadItem
              └── group::Memory*
```

- `GroupManager` 负责 Group 的创建、删除、选择、启动和停止。
- `SkillGroup` 负责本组 SkillList 集合、组级 memory 和本组 Skill 占用关系。
- `SkillList` 负责单条链的配置、线程和 Skill 生命周期。
- `LoadSkills` 负责 DLL 加载及 `init/run/end` 调用。
- 控制台只通过 HTTP API 操作 `GroupManager`，不直接操作线程或 Skill。

### 3.2 运行约束

- `GroupManager` 保存 `activeGroup`，启动任意 List 前必须确认目标 Group 是当前活动 Group。
- 启动某个 Group 时，若已有其他 Group 运行，直接返回业务错误，不自动抢占。
- 停止 Group 时停止其全部 List，并等待线程退出后再返回。
- 停止单个 List 只影响当前 Group 的这一条链。
- 同组 Skill 占用在配置阶段检查，运行阶段再次检查，避免配置变更与启动并发造成重复使用。
- Group memory 在 Group 生命周期内保留。停止 List 不清空 memory，删除 Group 或显式清理时才释放。

## 4. Group memory 设计

### 4.1 接口调整

统一使用 `sc::group::Memory` 名称。该类型继续采用运行时动态键值，不要求启动前注册键名，补齐以下能力：

- `set()`、`get<T>()`、`operator[]`、`erase()`
- `insertOrAssign<T>()`，用于 Skill 在重复启动后更新自己的键
- `exist()`、`keys()`、`size()`、`getTypeName()`、`getSize()`、`clear()`
- `snapshot()`，一次性返回键名、类型、大小的快照
- 所有读写操作使用同一把 mutex，快照期间不暴露 `std::any` 内容

大小统计统一使用字节数。字符串按实际字节长度统计，连续容器按元素数量乘元素大小统计，已注册类型按自定义 size 函数统计，未知类型返回 0 并保留类型名。

### 4.2 控制台监控数据

新增组级接口，例如：

```json
{
  "group": "camera_group",
  "items": [
    {"name": "image", "type": "cv::Mat", "size": 2764800},
    {"name": "camera.status", "type": "string", "size": 6}
  ]
}
```

接口只返回键名、类型和大小，不返回 `value`。默认只允许查询当前运行 Group，空闲时返回当前选中 Group 或空数组并带状态字段。

### 4.3 与旧版 Memory 的兼容

保留旧版 `tools::Memory` 供旧接口和旧代码过渡使用，但两个现有 Skill 以及新的 Group 运行路径统一使用 `sc::group::Memory`。不把两套 memory 互相转换，也不让 Skill 同时持有两种 memory 指针，避免数据不一致。

## 5. 两个现有 Skill 的适配

### 5.1 `haikang_camera`

- `main.hpp`、`main.cpp`、`camera.hpp` 和相关实现统一包含 `group/memory.hpp`，入口和成员统一使用 `sc::group::Memory*`。
- `init(sc::group::Memory*)`、成员 `mem` 和相机对象构造参数统一改为 `sc::group::Memory*`。
- 写入 `image` 时使用 `insertOrAssign`，支持停止后再次启动同一 Group。
- 保留现有采集、重启、释放和日志行为，不把采集循环塞回 `run()`。
- 如需清理，由 Group 删除或显式清理接口处理，`end()` 继续只负责设备释放。

### 5.2 `camera_test`

- `main.hpp`、`main.cpp`、`display.hpp` 统一改为接收 `sc::group::Memory*`。
- 读取图像改用新的 `get("image", frame)` 接口。
- 保留现有按需创建窗口、暂停显示、重复启动和窗口线程生命周期处理。
- `end()` 继续暂停显示，不在每次 List 停止时反复销毁 HighGUI 窗口。

### 5.3 动态库 ABI 约定

统一导出：

```cpp
extern "C" SKILL_API void init(sc::group::Memory *memory);
extern "C" SKILL_API void run();
extern "C" SKILL_API void end();
```

`LoadSkills` 的符号解析、错误提示和技能模板同步更新，避免旧提示继续写 `tools::Memory*`。

## 6. 本阶段边界与后续 HTTP 接口

本阶段不修改 `net/`、`include/net/` 和现有 `/api/` 路由。控制台先复用现有 Skill、SkillList、运行状态和公共内存接口完成页面布局、状态展示和交互框架。Group 专属 HTTP 接口列为后续阶段，待控制台静态交互稳定后再接入。

后续接口草案如下。

| 方法 | 路径 | 作用 |
| --- | --- | --- |
| GET | `/api/GetGroups` | 返回 Group 配置、List 数量和运行状态 |
| POST | `/api/CreateGroup` | 创建 Group |
| POST | `/api/DeleteGroup` | 删除空闲 Group |
| POST | `/api/SelectGroup` | 选择当前操作 Group |
| POST | `/api/UpdateGroup` | 覆盖保存 Group 与 List 配置 |
| POST | `/api/StartGroup` | 启动 Group 中指定 List 或全部 List |
| POST | `/api/StopGroup` | 停止 Group 中指定 List 或全部 List |
| GET | `/api/GetGroupStatus` | 返回当前 Group、各 List、Skill 和错误状态 |
| GET | `/api/GetGroupMemory` | 返回当前运行 Group memory 的键名、类型和大小 |
| POST | `/api/ClearGroupMemory` | 按键名、前缀或全部清理当前 Group memory |

旧版 SkillList 接口保留兼容映射。映射只能指向默认 Group，新的控制台不再直接依赖旧接口。

## 7. 控制台方案

### 7.1 页面布局

沿用 `www/index.html` 的单页和现有深色视觉风格，新增三块核心区域：

1. Group 顶栏。显示当前 Group、运行状态、切换、创建、删除、启动全部、停止全部。
2. List 工作区。每条 List 显示模式、周期、Skill 顺序、运行状态、启动/停止按钮和错误信息。
3. Memory 监控区。显示当前运行 Group 的键名、类型、大小和刷新时间，默认 1 秒刷新，不提供值预览。

### 7.2 交互约束

- 其他 Group 运行时，切换 Group 和编辑配置置灰。
- 当前 Group 的 List 可以单独启动或停止。
- 启动其他 Group 时，前端先展示后端返回的占用错误，不自动停止当前 Group。
- 删除 Group 前要求所有 List 已停止。
- 保存配置前在前端做名称、空 List、重复 Skill 和模式校验，后端再次校验。
- Memory 表格支持按键名搜索和按大小排序，不做图表和具体值展开。

## 8. 配置文件调整

建议将 `configs/skillsList.json` 升级为 Group 数组，保留旧数组格式读取兼容：

```json
[
  {
    "name": "camera_group",
    "lists": [
      {
        "name": "capture",
        "mode": "while",
        "interval": 33,
        "list": ["haikang_camera"]
      },
      {
        "name": "preview",
        "mode": "while",
        "interval": 33,
        "list": ["camera_test"]
      }
    ]
  }
]
```

`configs/config.yaml` 增加：

```yaml
groups_file: "configs/groups.json"
active_group: "camera_group"
group_memory_monitor_interval: 1000
```

具体文件名可在实现阶段沿用现有 `skillsList_file`，以减少发布目录和旧脚本改动。建议先以新字段读取，旧字段作为回退。

## 9. 实施阶段

### 阶段一：底层 memory 和 ABI

- 完成 `group::Memory` 线程安全和快照接口。
- 修正 `LoadSkills`、Skill 头文件和两个 Skill 的 memory 类型。
- 补充内置类型名称和大小注册。
- 更新错误信息、技能模板和注释。

验收：两个 Skill 能在同一 Group 的不同 List 中加载，重复 start/stop 不发生类型错误或内存接口崩溃。

### 阶段二：GroupManager 和运行规则

- 新增 Group 集合、当前 Group 和全局运行互斥。
- 完善 Skill 使用标记，支持 List 单独启动/停止。
- 完成 Group、List、Skill 的 JSON 读取、校验和保存。
- 让 `projects/main.cpp` 统一装配 GroupManager、HTTP Server 和主循环。

验收：同时只能运行一个 Group，同组 Skill 不重复，List 可独立操作，跨 Group 操作被拒绝。

### 阶段三：HTTP API

- 本阶段不实施。保留为后续版本任务，届时再注册 Group 配置、运行、状态和 memory 监控接口。
- 统一错误码、`message` 字段和并发访问保护。
- 保留旧 API 的兼容映射。

验收：使用 curl 或现有前端可完成创建、配置、启动、停止、删除和 memory 快照查询。

### 阶段四：控制台

- 按现有页面风格增加 Group 顶栏、List 卡片和 memory 表格。
- 补充按钮状态、错误提示、轮询和空状态。
- 复用现有转义、loading、toast 和响应解析逻辑。

验收：不刷新页面即可切换 Group、启动/停止 List、看到运行状态和键值大小变化。

### 阶段五：验证和文档

- 构建主工程和两个 Skill DLL。
- 做单 Group、多 List、重复 Skill、跨 Group、停止重启、内存快照和异常 Skill 测试。
- 更新 README、Skill 编写模板和变更记录。

## 10. 验收清单

- [ ] Group、List、Skill 三层配置可以读写，旧配置可回退读取。
- [ ] 同一 Group 内 Skill 不能被两个 List 同时使用。
- [ ] 同一时刻只能有一个 Group 运行。
- [ ] 当前 Group 的 List 可以独立 start/stop。
- [ ] 停止后再次启动，两个现有 Skill 的 init/run/end 生命周期正常。
- [ ] `haikang_camera` 使用 Group memory 写入 `image`。
- [ ] `camera_test` 使用 Group memory 读取 `image`。
- [ ] memory 监控只显示键名、类型和字节大小。
- [ ] memory 读写在多线程下不会产生数据竞争。\n- [ ] Skill 不需要预注册键名即可写入和读取 Group Memory。
- [ ] 控制台操作失败时显示后端真实错误原因。
- [ ] 代码、注释、命名和现有工程保持一致，新增接口有中文 Doxygen 注释。

## 11. 风险与处理

| 风险 | 处理 |
| --- | --- |
| `std::any` 跨 DLL 类型不一致 | memory 由宿主统一创建，Skill 只通过导出的 Group memory 接口访问 |
| List 停止时 Skill 仍在 run | 延续当前软停止模型，等待当前 run 返回后 join |
| camera_test 重复建窗导致阻塞 | 保留现有 Displayer 长生命周期，只在 end 中暂停 |
| 旧 API 和新 Group API 同时修改状态 | 旧接口只映射默认 Group，并在运行中拒绝歧义操作 |
| 配置升级导致旧文件无法读取 | 新解析器先识别 Group 数组，失败后按旧 SkillList 数组解析 |
| memory 快照与 Skill 写入并发 | 快照只在锁内复制元信息，不暴露 `std::any` 引用 |

## 12. 版本交付结果

v2.0.1 交付以下内容：

- 可运行的 GroupManager 和 Group/通道约束。
- 线程安全、可监控的 Group memory。
- 适配新 memory 的 `haikang_camera` 与 `camera_test`。
- Group、List、Memory 控制台和对应 HTTP API。
- 新旧配置和旧接口的过渡兼容。
- 构建、运行、异常和并发验证记录。


