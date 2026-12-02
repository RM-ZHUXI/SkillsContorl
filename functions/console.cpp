#include "functions/console.hpp"
#include "functions/calibrate_camera.hpp"
#include "functions/calibrate_headeye.hpp"
#include "group/state.hpp"
#include "tools/time.hpp"
#include <iostream>
#include <sstream>
#include <vector>
#include <map>
#include <fstream>
#include <iomanip>
#include <algorithm>
#include <cstdio>
#include <thread>
#include <chrono>
#include <atomic>
#include <mutex>
#ifdef _WIN32
    #include <conio.h>
    #include <io.h>
    #include <windows.h>
    #ifndef ENABLE_VIRTUAL_TERMINAL_PROCESSING
        #define ENABLE_VIRTUAL_TERMINAL_PROCESSING 0x0004
    #endif
#else
    #include <unistd.h>
#endif
namespace sc::functions
{
namespace { const std::string GROUP_FILE = "configs/groups.json"; }
namespace
{
// ---- 控制台着色：命令提示符绿色，程序输出青色 ----
constexpr const char* kColorReset  = "\033[0m";
constexpr const char* kColorPrompt = "\033[1;32m";  // 绿色
constexpr const char* kColorOutput = "\033[0;36m";  // 青色

bool stdoutIsTerminal()
{
#if defined(_WIN32)
    return _isatty(_fileno(stdout)) != 0;
#else
    return isatty(STDOUT_FILENO) != 0;
#endif
}

void enableVirtualTerminal()
{
#if defined(_WIN32)
    HANDLE handle = GetStdHandle(STD_OUTPUT_HANDLE);
    DWORD  mode   = 0;
    if (handle != INVALID_HANDLE_VALUE && GetConsoleMode(handle, &mode))
        SetConsoleMode(handle, mode | ENABLE_VIRTUAL_TERMINAL_PROCESSING);
#endif
}

void printSkills(std::ostream& output)
{
    const auto skills = sc::group::getSkillsInfoJson();
    output << "Skill 列表（" << skills.size() << " 个）\n";
    if (skills.empty())
    {
        output << "  暂无可用 Skill\n";
        return;
    }

    for (std::size_t i = 0; i < skills.size(); ++i)
    {
        const auto& item = skills[i];
        output << "\n[" << (i + 1) << "] " << item.value("name", "") << '\n';
        output << "    版本: " << item.value("version", "") << '\n';
        output << "    作者: ";
        if (item.contains("author") && item["author"].is_array())
        {
            for (std::size_t j = 0; j < item["author"].size(); ++j)
            {
                if (j > 0) output << ", ";
                output << item["author"][j].get<std::string>();
            }
        }
        output << "\n";
        output << "    描述: " << item.value("description", "") << '\n';
        output << "    路径: " << item.value("url", "") << '\n';
    }
}

void printGroups(std::ostream& output)
{
    const auto groups = sc::group::getGroupsInfoJson();
    output << "Group 列表（" << groups.size() << " 个）\n";
    if (groups.empty())
    {
        output << "  暂无 Group\n";
        return;
    }

    for (std::size_t i = 0; i < groups.size(); ++i)
    {
        const auto& item = groups[i];
        output << "\n[" << (i + 1) << "] " << item.value("name", "") << '\n';
        const auto lists = item.value("lists", nlohmann::json::array());
        if (lists.empty())
        {
            output << "    List: 0\n";
            continue;
        }
        output << "    List: " << lists.size() << '\n';
        for (const auto& list : lists)
        {
            const auto skills = list.value("skills", nlohmann::json::array());
            output << "      - " << list.value("name", "")
                   << "  mode=" << list.value("mode", "once")
                   << "  interval=" << list.value("interval", 1000)
                   << " ms  skills=" << skills.size() << '\n';
        }
    }
}

void printGroup(std::ostream& output, const nlohmann::json& item)
{
    output << "Group: " << item.value("name", "") << '\n';
    const auto lists = item.value("lists", nlohmann::json::array());
    if (lists.empty())
    {
        output << "  List: 0\n";
        return;
    }

    for (const auto& list : lists)
    {
        output << "  List: " << list.value("name", "")
               << "  mode=" << list.value("mode", "once")
               << "  interval=" << list.value("interval", 1000) << " ms\n";
        const auto skills = list.value("skills", nlohmann::json::array());
        if (skills.empty())
        {
            output << "    Skill: 0\n";
            continue;
        }
        for (std::size_t i = 0; i < skills.size(); ++i)
        {
            const auto& skill = skills[i];
            output << "    [" << (i + 1) << "] "
                   << skill.value("name", "") << '\n';
        }
    }
}

/// 把微秒格式化成 "850us" / "12.3ms"
std::string formatTime(int us)
{
    if (us <= 0) return "0us";
    if (us < 1000) return std::to_string(us) + "us";

    char buf[32];
    std::snprintf(buf, sizeof(buf), "%.1fms", us / 1000.0);
    return buf;
}

void printList(std::ostream& output, sc::group::SkillList& list)
{
    const auto& info = list.getInfo();
    output << "List: " << info.name << '\n'
           << "  mode: " << (info.mode == sc::group::SkillListMode::once ? "once" : "loop") << '\n'
           << "  interval: " << info.interval << " ms\n"
           << "  running: " << (list.isRun() ? "true" : "false") << '\n'
           << "  last run: " << formatTime(list.getTime()) << '\n';
    if (info.skills.empty())
    {
        output << "  Skill: 0\n";
        return;
    }
    output << "  Skill 顺序:\n";
    for (std::size_t i = 0; i < info.skills.size(); ++i)
        output << "    [" << (i + 1) << "] " << info.skills[i]->skill.name << '\n';
}

/**
 * @brief 把名字列表拼成 "a, b, c"
 */
std::string joinNames(const std::vector<std::string>& names)
{
    std::string out;
    for (std::size_t i = 0; i < names.size(); ++i)
    {
        if (i > 0) out += ", ";
        out += names[i];
    }
    return out;
}


/**
 * @brief 以可读表格形式输出 Group Memory（不输出 JSON）
 */
void printMemory(std::ostream& output,
                 const std::string& groupName,
                 const nlohmann::json& items)
{
    output << "Group: " << groupName << "  Memory（" << items.size() << " 项）\n";
    if (items.empty())
    {
        output << "  暂无数据\n";
        return;
    }

    output << "  " << std::left
           << std::setw(18) << "NAME"
           << std::setw(24) << "TYPE"
           << "SIZE\n";

    for (const auto& item : items)
    {
        output << "  " << std::left
               << std::setw(18) << item.value("name", std::string())
               << std::setw(24) << item.value("type", std::string())
               << item.value("size", std::size_t{0}) << " B\n";
    }

    output << std::right;   // 恢复默认对齐
}

/// 当前运行状态：哪个 group 在跑、哪条 list 在跑（含 init 错误）、这个 group 的 memory
void printRuntimeStatus(std::ostream& output)
{
    const auto running = sc::group::runningGroups();
    if (running.empty())
    {
        output << "当前没有 group 在运行\n";

        // 仍然列出有错误记录的链，方便排查“为什么没跑”
        bool anyError = false;
        for (auto& kv : sc::group::group)
        {
            for (auto it = kv.second.begin(); it != kv.second.end(); ++it)
            {
                const std::string err = it->second.getError();
                if (err.empty()) continue;
                if (!anyError)
                {
                    output << "\n最近的错误:\n";
                    anyError = true;
                }
                output << "  " << kv.first << "/" << it->second.getInfo().name
                       << "  " << err << '\n';
            }
        }
        return;
    }

    for (const auto& name : running)
    {
        auto g = sc::group::group.find(name);
        if (g == sc::group::group.end()) continue;

        output << "运行中 group: " << name << '\n';
        for (auto it = g->second.begin(); it != g->second.end(); ++it)
        {
            const auto& info = it->second.getInfo();
            const std::string err = it->second.getError();

            output << "  " << (it->second.isRun() ? "[运行] " : "[停止] ")
                   << info.name
                   << "  mode=" << (info.mode == sc::group::SkillListMode::once ? "once" : "loop")
                   << "  interval=" << info.interval << "ms"
                   << "  skills=" << info.skills.size()
                   << "  time=" << formatTime(it->second.getTime());
            if (!err.empty()) output << "  错误: " << err;
            output << '\n';
        }
        output << '\n';
        printMemory(output, name, sc::group::getGroupMemoryJson(name));
    }
}
}

void Console::run(std::istream& input, std::ostream& output)
{
    // 只在真正写到终端时着色：重定向到文件/管道时保持纯文本
    const bool color = (&output == &std::cout) && stdoutIsTerminal();
    if (color) enableVirtualTerminal();

    const char* reset = color ? kColorReset : "";

    output << (color ? kColorOutput : "")
           << "skillcontorl 控制台，输入 help 查看命令\n"
           << reset;

    std::string line;
    while (std::getline(input, line))
    {
        // 提示符用绿色：和后面的输出区分开
        output << (color ? kColorPrompt : "") << "> " << reset;
        output.flush();

        // 程序输出统一用青色（日志由 spdlog 自己按级别着色）
        output << (color ? kColorOutput : "");
        const bool keep = execute(line, output);
        output << reset;
        output.flush();

        if (!keep) break;
    }
}
bool Console::execute(const std::string& line, std::ostream& output)
{
    std::istringstream command(line);
    std::string action;
    command >> action;
    if (action.empty()) return true;
    if (action == "help")
    {
        output << "可用命令:\n"
               << "  help\n"
               << "      显示本帮助。\n"
               << "  skills\n"
               << "      显示已经扫描并加载的全部 Skill。\n"
               << "  groups\n"
               << "      显示全部 Group、List、运行模式和 Skill 数量。\n"
               << "  addgroup <group>\n"
               << "      创建 Group，并立即保存到 configs/groups.json。\n"
               << "      示例: addgroup camera\n"
               << "  delgroup <group>\n"
               << "      删除 Group（会先停止它下面的所有链），并立即保存配置。\n"
               << "      示例: delgroup camera\n"
               << "  use <group>\n"
               << "      设置当前 Group，后续 show/memory 可省略 Group 参数。\n"
               << "      示例: use camera\n"
               << "  where\n"
               << "      显示当前指定的 Group。\n"
               << "  status\n"
               << "      显示当前正在运行的 Group、它的 List 运行状态（含 init 错误）和 Memory。\n"
               << "  show [group]\n"
               << "      显示指定 Group 的详细配置。省略参数时使用当前 Group。\n"
               << "      示例: show camera\n"
               << "  showlist [group] <list>\n"
               << "      显示单条 List 的模式、间隔、运行状态和 Skill 顺序。\n"
               << "      示例: showlist capture\n"
               << "  addlist <group> <list>\n"
               << "      创建空 List，并立即保存配置。\n"
               << "      示例: addlist camera capture\n"
               << "  dellist <group> <list>\n"
               << "      删除 List（会先停止它），并立即保存配置。\n"
               << "      示例: dellist camera capture\n"
               << "  setlist <group> <list> [mode] [interval]\n"
               << "      进入 Skill 选择界面。上下键移动，空格选择，回车保存。\n"
               << "      [x] 表示该 Skill 已被同 group 的其它链占用，不可选（后面会标出占用的链）。\n"
               << "      可选参数：mode = once|loop，interval = 毫秒（只在 loop 下生效）。\n"
               << "      示例: setlist camera capture\n"
               << "      示例: setlist camera capture loop 500\n"
               << "      示例: setlist capture loop            (当前 group 下)\n"
               << "  setmode <group> <list> <once|loop>\n"
               << "      设置链的运行模式：once 只跑一次，loop 循环运行。\n"
               << "      示例: setmode camera capture loop\n"
               << "  setinterval <group> <list> <ms>\n"
               << "      设置 loop 模式下的轮间隔（毫秒，0 表示不等待）。\n"
               << "      示例: setinterval camera capture 500\n"
               << "  start <group> [list]\n"
               << "      启动指定 List；不写 list 时启动整个 Group 的所有链。\n"
               << "      示例: start camera capture   (启动单条链)\n"
               << "      示例: start camera           (启动整个 group)\n"
               << "  stop <group> [list]\n"
               << "      停止指定 List；不写 list 时停止整个 Group 的所有链。\n"
               << "      示例: stop camera capture   (停止单条链)\n"
               << "      示例: stop camera           (停止整个 group)\n"
               << "  memory [group]\n"
               << "      显示 Group Memory 的键名、类型和大小。\n"
               << "      示例: memory camera\n"
               << "  calibcam [config]\n"
               << "      相机标定：读取配置里 calibrate_camera_path 的圆点板照片，\n"
               << "      结果写入 common_configPath 的 camera_matrix / distort_coeffs。\n"
               << "      示例: calibcam\n"
               << "  calibeye [config]\n"
               << "      手眼标定：读取配置里 calibrate_headeye_path 的图片和同名 txt 四元数，\n"
               << "      结果写入 R_camera2gimbal / t_camera2gimbal。\n"
               << "      示例: calibeye\n"
               << "  http on|off\n"
               << "      修改 HTTP 服务开关，重启程序后生效。\n"
               << "      示例: http off\n"
               << "  quit 或 exit\n"
               << "      退出程序。\n";
        return true;
    }
    if (action == "quit" || action == "exit") return false;
    if (action == "http")
    {
        std::string value;
        command >> value;
        if (value != "on" && value != "off")
        {
            output << "用法: http on 或 http off\n";
            return true;
        }
        std::ifstream input("configs/config.yaml");
        std::string text((std::istreambuf_iterator<char>(input)), {});
        const std::string line = "http_enabled : " + std::string(value == "on" ? "true" : "false");
        const std::size_t pos = text.find("http_enabled");
        if (pos == std::string::npos) text = line + "\n" + text;
        else
        {
            const std::size_t end = text.find('\n', pos);
            text.replace(pos, end == std::string::npos ? text.size() - pos : end - pos, line);
        }
        std::ofstream outputFile("configs/config.yaml", std::ios::trunc);
        outputFile << text;
        output << (outputFile ? "HTTP配置已保存，重启程序后生效\n" : "HTTP配置保存失败\n");
        return true;
    }
    if (action == "groups")
    {
        printGroups(output);
        return true;
    }
    if (action == "group")
    {
        printGroups(output);
        return true;
    }
    if (action == "skills")
    {
        printSkills(output);
        return true;
    }
    if (action == "where")
    {
        if (currentGroup_.empty())
            output << "当前未指定 group，请先 use <group>\n";
        else
            output << "当前 group: " << currentGroup_ << '\n';
        return true;
    }
    if (action == "status" || action == "state")
    {
        printRuntimeStatus(output);
        return true;
    }
    if (action == "calibcam" || action == "calibeye")
    {
        std::string config;
        command >> config;
        if (config.empty()) config = "configs/config.yaml";

        const bool isCamera = (action == "calibcam");
        output << "开始" << (isCamera ? "相机标定" : "手眼标定")
               << "，配置文件: " << config << '\n';

        try
        {
            std::string result;
            if (isCamera)
            {
                CalibrateCamera calib(config);
                result = calib.start();
            }
            else
            {
                CalibrateHeadEye calib(config);
                result = calib.start();
            }
            output << result << '\n';
        }
        catch (const std::exception& e)
        {
            output << "标定失败：" << e.what() << '\n';
        }
        catch (...)
        {
            output << "标定失败：未知异常\n";
        }
        return true;
    }
    std::string groupName;
    command >> groupName;
    if (action == "addgroup")
    {
        if (groupName.empty()) { output << "缺少 group 名称\n"; return true; }
        auto result = sc::group::group.try_emplace(groupName, groupName);
        if (result.second) { currentGroup_ = groupName; sc::group::saveGroups(GROUP_FILE); }
        output << (result.second ? "创建成功\n" : "group 已存在\n");
        return true;
    }

    if (action == "use")
    {
        if (sc::group::group.find(groupName) == sc::group::group.end())
            output << "group 不存在: " << groupName << '\n';
        else
        {
            currentGroup_ = groupName;
            output << "当前 group: " << currentGroup_ << '\n';
        }
        return true;
    }

    if (action == "delgroup")
    {
        if (groupName.empty()) { output << "缺少 group 名称\n"; return true; }

        auto g = sc::group::group.find(groupName);
        if (g == sc::group::group.end()) { output << "group 不存在\n"; return true; }

        // 先停掉所有链，避免析构时线程还在跑
        for (auto it = g->second.begin(); it != g->second.end(); ++it)
            it->second.stop();

        sc::group::group.erase(g);
        sc::group::saveGroups(GROUP_FILE);

        if (currentGroup_ == groupName) currentGroup_.clear();
        output << "group 已删除: " << groupName << '\n';
        return true;
    }

    if (action == "start")
    {
        // start <group> [list]
        //   不写 list -> 启动整个 group 的所有链
        //   写了 list -> 启动指定链
        // 只给一个参数时：若它是 group 名，按「整个 group」处理；
        //                 否则按「当前 group 下的链」处理（保持旧用法）。
        const std::string first = groupName;
        std::string second;
        command >> second;

        std::string startGroup;
        std::string startList;
        if (!first.empty() && sc::group::group.find(first) != sc::group::group.end())
        {
            startGroup = first;
            startList  = second;
        }
        else if (!first.empty())
        {
            startGroup = currentGroup_.empty() ? first : currentGroup_;
            startList  = first;
        }
        else
        {
            startGroup = currentGroup_;
        }

        if (startGroup.empty())
        {
            output << "未指定 group，请先 use <group> 或 start <group>\n";
            return true;
        }
        auto startIt = sc::group::group.find(startGroup);
        if (startIt == sc::group::group.end())
        {
            output << "group 不存在: " << startGroup << '\n';
            return true;
        }

        // 全局约束：同一时刻只允许一个 group 运行
        if (!sc::group::canStartGroup(startGroup))
        {
            output << "当前已有 group 在运行: " << joinNames(sc::group::runningGroups())
                   << "，同一时刻只能运行一个 group，请先 stop\n";
            return true;
        }

        if (startList.empty())
        {
            // 不带 skill：启动整个 group 的所有链
            std::size_t started = 0;
            for (auto it = startIt->second.begin(); it != startIt->second.end(); ++it)
            {
                it->second.run();
                ++started;
            }
            output << "group " << startGroup << " 已启动（共 " << started << " 条链）\n";
        }
        else
        {
            auto list = startIt->second.get(startList);
            if (list == startIt->second.end()) { output << "list 不存在\n"; return true; }
            list->second.run();
            output << "list 已启动\n";
        }
        return true;
    }

    if (action == "stop")
    {
        // stop <group> [list]
        //   不写 list -> 停止整个 group 的所有链
        //   写了 list -> 停止指定链
        // 只给一个参数时：若它是 group 名，按「整个 group」处理；
        //                 否则按「当前 group 下的链」处理（保持旧用法）。
        const std::string first = groupName;
        std::string second;
        command >> second;

        std::string stopGroup;
        std::string stopList;
        if (!first.empty() && sc::group::group.find(first) != sc::group::group.end())
        {
            stopGroup = first;
            stopList  = second;
        }
        else if (!first.empty())
        {
            stopGroup = currentGroup_.empty() ? first : currentGroup_;
            stopList  = first;
        }
        else
        {
            stopGroup = currentGroup_;
        }

        if (stopGroup.empty())
        {
            output << "未指定 group，请先 use <group> 或 stop <group>\n";
            return true;
        }
        auto stopIt = sc::group::group.find(stopGroup);
        if (stopIt == sc::group::group.end())
        {
            output << "group 不存在: " << stopGroup << '\n';
            return true;
        }

        if (stopList.empty())
        {
            // 不带 skill：停止整个 group 的所有链
            std::size_t stopped = 0;
            for (auto it = stopIt->second.begin(); it != stopIt->second.end(); ++it)
            {
                it->second.stop();
                ++stopped;
            }
            output << "group " << stopGroup << " 已停止（共 " << stopped << " 条链）\n";
        }
        else
        {
            auto list = stopIt->second.get(stopList);
            if (list == stopIt->second.end()) { output << "list 不存在\n"; return true; }
            list->second.stop();
            output << "list 已停止\n";
        }
        return true;
    }

    if (action == "setlist")
    {
        // 用法：
        //   setlist <group> <list> [mode] [interval]
        //   setlist <list> [mode] [interval]        （使用当前 group）
        // mode: once|loop    interval: 毫秒
        std::string a1 = groupName;   // 已读到的第一个参数
        std::string a2, a3, a4;
        command >> a2;
        command >> a3;
        command >> a4;

        std::string selGroup, selList, modeArg, intervalArg;
        if (!a1.empty() && sc::group::group.find(a1) != sc::group::group.end())
        {
            // 第一个参数是 group 名
            selGroup    = a1;
            selList     = a2;
            modeArg     = a3;
            intervalArg = a4;
        }
        else
        {
            // 第一个参数是「当前 group 下的 list」
            selGroup    = currentGroup_;
            selList     = a1;
            modeArg     = a2;
            intervalArg = a3;
        }

        if (selGroup.empty())
        {
            output << "未指定 group，请先 use <group> 或 setlist <group> <list>\n";
            return true;
        }
        if (selList.empty())
        {
            output << "缺少 list 名称\n";
            return true;
        }
        auto selIt = sc::group::group.find(selGroup);
        if (selIt == sc::group::group.end())
        {
            output << "group 不存在: " << selGroup << '\n';
            return true;
        }
        auto list = selIt->second.get(selList);
        if (list == selIt->second.end()) { output << "list 不存在\n"; return true; }

        // 运行中拒绝修改
        if (list->second.isRun())
        {
            output << "list 正在运行，请先 stop 再修改\n";
            return true;
        }

        // 解析可选的 mode / interval
        sc::group::SkillListMode newMode = list->second.getInfo().mode;
        int newInterval = list->second.getInfo().interval;
        bool hasMode = false, hasInterval = false;

        if (!modeArg.empty())
        {
            if (modeArg == "once" || modeArg == "loop")
            {
                hasMode = true;
                newMode = (modeArg == "loop") ? sc::group::SkillListMode::loop
                                              : sc::group::SkillListMode::once;
            }
            else
            {
                // 只给了 interval，没给 mode
                try
                {
                    int v = std::stoi(modeArg);
                    if (v < 0) v = 0;
                    hasInterval = true;
                    newInterval = v;
                }
                catch (...)
                {
                    output << "用法: setlist <group> <list> [once|loop] [毫秒]\n";
                    return true;
                }
            }
        }
        if (!intervalArg.empty())
        {
            int v = 0;
            try { v = std::stoi(intervalArg); }
            catch (...)
            {
                output << "用法: setlist <group> <list> [once|loop] [毫秒]\n";
                return true;
            }
            if (v < 0) v = 0;
            hasInterval = true;
            newInterval = v;
        }

        const auto skills = sc::group::getSkillsInfoJson();
        std::vector<std::string> selected;
        for (const auto* skill : list->second.getInfo().skills)
            if (skill != nullptr) selected.push_back(skill->skill.name);

        // 统计当前 group 内、除当前链之外，每个 skill 被哪些链占用
        // skill 名称 -> 占用它的链名列表
        std::map<std::string, std::vector<std::string>> usedByList;
        for (auto it = selIt->second.begin(); it != selIt->second.end(); ++it)
        {
            if (it->first == selList) continue;   // 跳过正在编辑的链本身
            for (const auto* skill : it->second.getInfo().skills)
            {
                if (skill == nullptr) continue;
                usedByList[skill->skill.name].push_back(it->first);
            }
        }

        // 返回占用该 skill 的链名列表；没人占用返回 nullptr
        auto lockedBy = [&usedByList](const std::string& name)
            -> const std::vector<std::string>*
        {
            auto it = usedByList.find(name);
            if (it == usedByList.end() || it->second.empty()) return nullptr;
            return &it->second;
        };

        output << "当前 mode: " << (newMode == sc::group::SkillListMode::once ? "once" : "loop")
               << "    interval: " << newInterval << " ms\n"
               << "使用上下键选择 Skill，空格切换，回车保存\n";
        std::size_t cursor = 0;
        while (true)
        {
            output << "\n";
            for (std::size_t i = 0; i < skills.size(); ++i)
            {
                const std::string name = skills[i].value("name", "");
                const auto selectedIt = std::find(selected.begin(), selected.end(), name);

                std::string mark;
                std::string suffix;
                if (selectedIt != selected.end())
                {
                    // 当前链已选：显示它在链中的序号
                    mark = "[" + std::to_string(std::distance(selected.begin(), selectedIt) + 1) + "] ";
                }
                else if (const auto* lists = lockedBy(name))
                {
                    // 同 group 其它链已占用：不可选
                    mark = "[x] ";
                    suffix = "  (已被链使用: " + joinNames(*lists) + ")";
                }
                else
                {
                    mark = "[ ] ";
                }

                output << (i == cursor ? "> " : "  ") << mark << name << suffix << '\n';
            }
#ifdef _WIN32
            const int key = _getch();
            if (key == 0 || key == 224)
            {
                const int arrow = _getch();
                if (arrow == 72 && cursor > 0) --cursor;
                if (arrow == 80 && cursor + 1 < skills.size()) ++cursor;
            }
            else if (key == ' ')
            {
                const std::string name = skills[cursor].value("name", "");
                const bool selectedNow =
                    std::find(selected.begin(), selected.end(), name) != selected.end();
                // 被同 group 其它链占用且当前链没选它 -> 不可选，忽略空格
                if (!(lockedBy(name) != nullptr && !selectedNow))
                {
                    const auto selectedIt = std::find(selected.begin(), selected.end(), name);
                    if (selectedIt == selected.end()) selected.push_back(name);
                    else selected.erase(selectedIt);
                }
            }
            else if (key == 13) break;
#else
            std::string index;
            std::getline(std::cin, index);
            if (index.empty()) break;
            cursor = static_cast<std::size_t>(std::stoul(index));
#endif
            if (skills.empty()) break;
        }

        if (list->second.set(selected))
        {
            if (hasMode)     list->second.getInfo().mode = newMode;
            if (hasInterval) list->second.getInfo().interval = newInterval;
            sc::group::saveGroups(GROUP_FILE);
            output << "List Skill 配置完成\n";
        }
        else
        {
            output << "List Skill 配置失败（请检查是否有 skill 不可用）\n";
        }
        return true;
    }

    if (groupName.empty()) groupName = currentGroup_;
    std::string listName;
    command >> listName;
    if ((action == "addlist" || action == "dellist" ||
         action == "showlist") &&
        listName.empty() && !currentGroup_.empty())
    {
        listName = groupName;
        groupName = currentGroup_;
    }
    auto group = sc::group::group.find(groupName);
    if (group == sc::group::group.end()) { output << "group 不存在\n"; return true; }
    if (action == "show")
    {
        printGroup(output, sc::group::getGroupInfoJson(&group->second));
        return true;
    }
    if (action == "showlist")
    {
        if (listName.empty()) { output << "缺少 list 名称\n"; return true; }
        auto list = group->second.get(listName);
        if (list == group->second.end()) { output << "list 不存在\n"; return true; }
        printList(output, list->second);
        return true;
    }
    if (action == "setmode")
    {
        if (listName.empty()) { output << "缺少 list 名称\n"; return true; }
        auto list = group->second.get(listName);
        if (list == group->second.end()) { output << "list 不存在\n"; return true; }
        std::string mode;
        command >> mode;
        if (mode != "once" && mode != "loop")
        {
            output << "用法: setmode <group> <list> once|loop\n";
            return true;
        }
        if (list->second.isRun())
        {
            output << "list 正在运行，请先 stop 再修改\n";
            return true;
        }
        list->second.getInfo().mode =
            (mode == "loop") ? sc::group::SkillListMode::loop
                             : sc::group::SkillListMode::once;
        sc::group::saveGroups(GROUP_FILE);
        output << "mode 已设置为 " << mode << '\n';
        return true;
    }
    if (action == "setinterval")
    {
        if (listName.empty()) { output << "缺少 list 名称\n"; return true; }
        auto list = group->second.get(listName);
        if (list == group->second.end()) { output << "list 不存在\n"; return true; }
        std::string value;
        command >> value;
        int interval = 0;
        try { interval = std::stoi(value); }
        catch (...)
        {
            output << "用法: setinterval <group> <list> <毫秒>\n";
            return true;
        }
        if (interval < 0) interval = 0;
        if (list->second.isRun())
        {
            output << "list 正在运行，请先 stop 再修改\n";
            return true;
        }
        list->second.getInfo().interval = interval;
        sc::group::saveGroups(GROUP_FILE);
        output << "interval 已设置为 " << interval << " ms\n";
        return true;
    }
    if (action == "memory")
    {
        printMemory(output, groupName, sc::group::getGroupMemoryJson(groupName));
        return true;
    }
    if (action == "addlist")
    {
        if (listName.empty()) { output << "缺少 list 名称\n"; return true; }
        const bool ok = group->second.addList(listName, {}) != group->second.end();
        if (ok) sc::group::saveGroups(GROUP_FILE);
        output << (ok ? "创建成功\n" : "创建失败\n");
        return true;
    }
    if (action == "dellist")
    {
        if (listName.empty()) { output << "缺少 list 名称\n"; return true; }
        auto l = group->second.get(listName);
        if (l == group->second.end()) { output << "list 不存在\n"; return true; }

        // 先停掉，再删除
        l->second.stop();
        group->second.erase(listName);
        sc::group::saveGroups(GROUP_FILE);
        output << "list 已删除: " << groupName << " / " << listName << '\n';
        return true;
    }

    output << "未知命令，输入 help 查看帮助\n";
    return true;
}
} // namespace sc::functions
