#include "net/group_http_server.hpp"

#include "tools/logger.hpp"

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <thread>
#include <utility>
#include <vector>

#ifdef _WIN32
    #include <windows.h>
    #include <shellapi.h>
#endif

namespace sc::net
{
namespace
{
const std::string GROUP_FILE = "configs/groups.json";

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
 * @brief 用系统文件管理器打开绝对路径目录
 */
bool openFolderInSystem(const std::string& abs)
{
#ifdef _WIN32
    HINSTANCE ret = ShellExecuteA(nullptr, "open", abs.c_str(),
                                  nullptr, nullptr, SW_SHOWNORMAL);
    return reinterpret_cast<INT_PTR>(ret) > 32;
#else
    const std::string cmd = "xdg-open \"" + abs + "\" >/dev/null 2>&1 &";
    return std::system(cmd.c_str()) == 0;
#endif
}

nlohmann::json calibConfigToJson(sc::functions::CalibrateCamera& c)
{
    return {
        {"commonConfigPath", c.getCommonConfigPath()},
        {"path",             c.getPath()},
        {"matrixName",       c.getMatrixName()},
        {"coeffsName",       c.getCoeffsName()},
        {"cols",             c.getCols()},
        {"rows",             c.getRows()},
        {"distance",         c.getDistance()}
    };
}

nlohmann::json headeyeConfigToJson(sc::functions::CalibrateHeadEye& c)
{
    return {
        {"commonConfigPath",     c.getCommonConfigPath()},
        {"path",                 c.getPath()},
        {"matrixName",           c.getMatrixName()},
        {"coeffsName",           c.getCoeffsName()},
        {"R_gimbal2imubodyName", c.getRGimbal2ImuBodyName()},
        {"R_camera2gimbalName",  c.getRCamera2GimbalName()},
        {"t_camera2gimbalName",  c.getTCamera2GimbalName()},
        {"cols",                 c.getCols()},
        {"rows",                 c.getRows()},
        {"distance",             c.getDistance()}
    };
}

nlohmann::json listToJson(sc::group::SkillList& list)
{
    const auto& info = list.getInfo();

    nlohmann::json j;
    j["name"]     = info.name;
    j["mode"]     = (info.mode == sc::group::SkillListMode::once) ? "once" : "loop";
    j["interval"] = info.interval;
    j["running"]  = list.isRun();
    j["error"]    = list.getError();
    j["time"]     = list.getTime();

    nlohmann::json skills = nlohmann::json::array();
    for (const auto* s : info.skills)
        if (s != nullptr) skills.push_back(s->skill.name);
    j["skills"] = skills;

    return j;
}

nlohmann::json groupToJson(sc::group::SkillGroup& g)
{
    nlohmann::json j;
    j["name"] = g.name();

    std::size_t run = 0, total = 0;
    nlohmann::json lists = nlohmann::json::array();
    for (auto it = g.begin(); it != g.end(); ++it)
    {
        lists.push_back(listToJson(it->second));
        ++total;
        if (it->second.isRun()) ++run;
    }
    j["lists"]        = lists;
    j["running"]      = (run > 0);
    j["runningCount"] = run;
    j["totalCount"]   = total;

    return j;
}
} // namespace

GroupHttpServer::GroupHttpServer(const std::string& config)
    : config_(config)
    , http_(config)
{
    try
    {
        auto y = sc::tools::load(config_);
        enabled_  = y["http_enabled"]   ? y["http_enabled"].as<bool>()   : true;
        autoOpen_ = y["http_auto_open"] ? y["http_auto_open"].as<bool>() : true;
    }
    catch (...)
    {
        enabled_ = true;
    }

    // 标定配置读取失败不应该拖垮整个服务
    try
    {
        calibratecamera_  = sc::functions::CalibrateCamera(config);
        calibrateheadeye_ = sc::functions::CalibrateHeadEye(config);
    }
    catch (const std::exception& e)
    {
        sc::tools::logger()->warn("[Http] 标定配置读取失败: {}", e.what());
    }

    registerAll();
}

GroupHttpServer::~GroupHttpServer() { stop(); }

void GroupHttpServer::reply(HttpHand& h, const nlohmann::json& j, int status)
{
    h.setStatus(status);
    h.setHeader("Content-Type", "application/json; charset=utf-8");
    h.setBody(j.dump());
}

bool GroupHttpServer::parse(const std::string& body, nlohmann::json& out, HttpHand& h)
{
    if (body.empty())
    {
        out = nlohmann::json::object();
        return true;
    }

    try
    {
        out = nlohmann::json::parse(body);
        return true;
    }
    catch (const std::exception& e)
    {
        std::string msg = e.what();
        for (char& c : msg)
            if (c == '\n' || c == '\r') c = ' ';
        if (msg.size() > 200) msg = msg.substr(0, 200) + "...(已截断)";
        reply(h, {{"status", "error"}, {"message", "请求体不是合法 JSON: " + msg}}, 400);
        return false;
    }
}

void GroupHttpServer::registerAll()
{
    // ---- group / list ----
    http_.registerHandler("/api/GetSkills",        [this](std::string b, HttpHand& h){ getSkills(b, h); });
    http_.registerHandler("/api/GetSkillConfig",   [this](std::string b, HttpHand& h){ getSkillConfig(b, h); });
    http_.registerHandler("/api/SaveSkillConfig",  [this](std::string b, HttpHand& h){ saveSkillConfig(b, h); });
    http_.registerHandler("/api/GetCommonConfig",  [this](std::string b, HttpHand& h){ getCommonConfig(b, h); });
    http_.registerHandler("/api/SaveCommonConfig", [this](std::string b, HttpHand& h){ saveCommonConfig(b, h); });
    http_.registerHandler("/api/GetGroups",        [this](std::string b, HttpHand& h){ getGroups(b, h); });
    http_.registerHandler("/api/GetGroup",         [this](std::string b, HttpHand& h){ getGroup(b, h); });
    http_.registerHandler("/api/GetGroupMemory",   [this](std::string b, HttpHand& h){ getMemory(b, h); });
    http_.registerHandler("/api/CreateGroup",      [this](std::string b, HttpHand& h){ createGroup(b, h); });
    http_.registerHandler("/api/DeleteGroup",      [this](std::string b, HttpHand& h){ deleteGroup(b, h); });
    http_.registerHandler("/api/AddList",          [this](std::string b, HttpHand& h){ addList(b, h); });
    http_.registerHandler("/api/DeleteList",       [this](std::string b, HttpHand& h){ deleteList(b, h); });
    http_.registerHandler("/api/SetListSkills",    [this](std::string b, HttpHand& h){ setListSkills(b, h); });
    http_.registerHandler("/api/SetListMode",      [this](std::string b, HttpHand& h){ setListMode(b, h); });
    http_.registerHandler("/api/SetListInterval",  [this](std::string b, HttpHand& h){ setListInterval(b, h); });
    http_.registerHandler("/api/StartList",        [this](std::string b, HttpHand& h){ startList(b, h); });
    http_.registerHandler("/api/StopList",         [this](std::string b, HttpHand& h){ stopList(b, h); });
    http_.registerHandler("/api/StartGroup",       [this](std::string b, HttpHand& h){ startGroup(b, h); });
    http_.registerHandler("/api/StopGroup",        [this](std::string b, HttpHand& h){ stopGroup(b, h); });

    // ---- 相机标定 ----
    http_.registerHandler("/api/GetCalibrateConfig",   [this](std::string b, HttpHand& h){ getCalibConfig(b, h); });
    http_.registerHandler("/api/SetCalibrateConfig",   [this](std::string b, HttpHand& h){ setCalibConfig(b, h); });
    http_.registerHandler("/api/StartCalibrate",       [this](std::string b, HttpHand& h){ startCalib(b, h); });
    http_.registerHandler("/api/GetCalibrateStatus",   [this](std::string b, HttpHand& h){ getCalibStatus(b, h); });
    http_.registerHandler("/api/OpenCalibrateFolder",  [this](std::string b, HttpHand& h){ openCalibFolder(b, h); });

    // ---- 手眼标定 ----
    http_.registerHandler("/api/GetHeadEyeConfig",     [this](std::string b, HttpHand& h){ getHeadEyeConfig(b, h); });
    http_.registerHandler("/api/SetHeadEyeConfig",     [this](std::string b, HttpHand& h){ setHeadEyeConfig(b, h); });
    http_.registerHandler("/api/StartHeadEye",         [this](std::string b, HttpHand& h){ startHeadEye(b, h); });
    http_.registerHandler("/api/GetHeadEyeStatus",     [this](std::string b, HttpHand& h){ getHeadEyeStatus(b, h); });
    http_.registerHandler("/api/OpenHeadEyeFolder",    [this](std::string b, HttpHand& h){ openHeadEyeFolder(b, h); });
}

// ============================================================
// group / list
// ============================================================

void GroupHttpServer::getSkills(std::string, HttpHand& h)
{
    reply(h, sc::group::getSkillsInfoJson());
}

void GroupHttpServer::getSkillConfig(std::string b, HttpHand& h)
{
    nlohmann::json j;
    if (!parse(b, j, h)) return;

    const std::string name = j.value("skill", "");
    if (name.empty())
    {
        reply(h, {{"status", "error"}, {"message", "缺少 skill"}}, 400);
        return;
    }

    auto it = sc::tools::SC_ALL_SKILL_INFO.find(name);
    if (it == sc::tools::SC_ALL_SKILL_INFO.end())
    {
        reply(h, {{"status", "error"}, {"message", "skill 不存在: " + name}}, 404);
        return;
    }

    const std::string path = it->second.skill.config;
    if (path.empty())
    {
        reply(h, {{"status", "error"}, {"message", "该 skill 没有配置 config 路径"}}, 400);
        return;
    }

    std::ifstream in(path, std::ios::binary);
    if (!in)
    {
        reply(h, {{"status", "error"}, {"message", "无法读取配置文件: " + path}}, 500);
        return;
    }

    std::ostringstream ss;
    ss << in.rdbuf();

    reply(h, {
        {"skill",   name},
        {"path",    path},
        {"content", ss.str()}
    });
}

void GroupHttpServer::saveSkillConfig(std::string b, HttpHand& h)
{
    nlohmann::json j;
    if (!parse(b, j, h)) return;

    const std::string name    = j.value("skill", "");
    const std::string content = j.value("content", "");
    if (name.empty())
    {
        reply(h, {{"status", "error"}, {"message", "缺少 skill"}}, 400);
        return;
    }

    std::string error;
    if (!sc::group::saveSkillConfigText(name, content, error))
    {
        reply(h, {{"status", "error"}, {"message", error}}, 400);
        return;
    }

    reply(h, {{"status", "ok"}, {"skill", name}});
}

void GroupHttpServer::getCommonConfig(std::string, HttpHand& h)
{
    const std::string path = sc::group::getCommonConfigPath();

    std::error_code ec;
    if (!std::filesystem::exists(path, ec))
    {
        reply(h, {{"status", "error"}, {"message", "公共配置文件不存在: " + path}}, 500);
        return;
    }

    std::ifstream in(path, std::ios::binary);
    if (!in)
    {
        reply(h, {{"status", "error"}, {"message", "无法读取公共配置文件: " + path}}, 500);
        return;
    }

    std::ostringstream ss;
    ss << in.rdbuf();

    reply(h, {
        {"path",    path},
        {"content", ss.str()}
    });
}

void GroupHttpServer::saveCommonConfig(std::string b, HttpHand& h)
{
    nlohmann::json j;
    if (!parse(b, j, h)) return;

    const std::string content = j.value("content", "");
    std::string error;
    if (!sc::group::saveCommonConfigText(content, error))
    {
        reply(h, {{"status", "error"}, {"message", error}}, 400);
        return;
    }

    reply(h, {{"status", "ok"}, {"path", sc::group::getCommonConfigPath()}});
}

void GroupHttpServer::getGroups(std::string, HttpHand& h)
{
    nlohmann::json arr = nlohmann::json::array();
    for (auto& kv : sc::group::group)
        arr.push_back(groupToJson(kv.second));
    reply(h, arr);
}

void GroupHttpServer::getGroup(std::string b, HttpHand& h)
{
    nlohmann::json j;
    if (!parse(b, j, h)) return;

    auto g = sc::group::group.find(j.value("group", ""));
    if (g == sc::group::group.end())
    {
        reply(h, {{"status", "error"}, {"message", "group 不存在"}}, 400);
        return;
    }
    reply(h, groupToJson(g->second));
}

void GroupHttpServer::getMemory(std::string b, HttpHand& h)
{
    nlohmann::json j;
    if (!parse(b, j, h)) return;

    const std::string n = j.value("group", "");
    if (n.empty())
    {
        reply(h, {{"status", "error"}, {"message", "缺少 group"}}, 400);
        return;
    }
    reply(h, sc::group::getGroupMemoryJson(n));
}

void GroupHttpServer::createGroup(std::string b, HttpHand& h)
{
    nlohmann::json j;
    if (!parse(b, j, h)) return;

    const std::string n = j.value("name", "");
    if (n.empty())
    {
        reply(h, {{"status", "error"}, {"message", "缺少 name"}}, 400);
        return;
    }

    const bool ok = sc::group::group.try_emplace(n, n).second;
    if (ok) sc::group::saveGroups(GROUP_FILE);
    reply(h, {{"status", ok ? "ok" : "error"},
              {"message", ok ? "创建成功" : "group 已存在"}}, ok ? 200 : 400);
}

void GroupHttpServer::deleteGroup(std::string b, HttpHand& h)
{
    nlohmann::json j;
    if (!parse(b, j, h)) return;

    auto g = sc::group::group.find(j.value("name", ""));
    if (g == sc::group::group.end())
    {
        reply(h, {{"status", "error"}, {"message", "group 不存在"}}, 400);
        return;
    }

    // 先停掉所有链，避免析构时线程还在跑
    for (auto it = g->second.begin(); it != g->second.end(); ++it)
        it->second.stop();

    sc::group::group.erase(g);
    sc::group::saveGroups(GROUP_FILE);
    reply(h, {{"status", "ok"}});
}

void GroupHttpServer::addList(std::string b, HttpHand& h)
{
    nlohmann::json j;
    if (!parse(b, j, h)) return;

    auto g = sc::group::group.find(j.value("group", ""));
    const std::string n = j.value("name", "");
    if (g == sc::group::group.end() || n.empty())
    {
        reply(h, {{"status", "error"}, {"message", "group 或 list 不正确"}}, 400);
        return;
    }

    const bool ok = g->second.addList(n, {}) != g->second.end();
    if (ok) sc::group::saveGroups(GROUP_FILE);
    reply(h, {{"status", ok ? "ok" : "error"},
              {"message", ok ? "创建成功" : "list 已存在"}}, ok ? 200 : 400);
}

void GroupHttpServer::deleteList(std::string b, HttpHand& h)
{
    nlohmann::json j;
    if (!parse(b, j, h)) return;

    auto g = sc::group::group.find(j.value("group", ""));
    if (g == sc::group::group.end())
    {
        reply(h, {{"status", "error"}, {"message", "group 不存在"}}, 400);
        return;
    }

    const std::string n = j.value("list", "");
    auto l = g->second.get(n);
    if (l == g->second.end())
    {
        reply(h, {{"status", "error"}, {"message", "list 不存在"}}, 400);
        return;
    }

    l->second.stop();
    g->second.erase(n);
    sc::group::saveGroups(GROUP_FILE);
    reply(h, {{"status", "ok"}});
}

void GroupHttpServer::setListSkills(std::string b, HttpHand& h)
{
    nlohmann::json j;
    if (!parse(b, j, h)) return;

    auto g = sc::group::group.find(j.value("group", ""));
    if (g == sc::group::group.end())
    {
        reply(h, {{"status", "error"}, {"message", "group 不存在"}}, 400);
        return;
    }
    if (!j.contains("skills") || !j["skills"].is_array())
    {
        reply(h, {{"status", "error"}, {"message", "缺少 skills 数组"}}, 400);
        return;
    }

    auto l = g->second.get(j.value("list", ""));
    if (l == g->second.end())
    {
        reply(h, {{"status", "error"}, {"message", "list 不存在"}}, 400);
        return;
    }

    std::vector<std::string> skills;
    skills.reserve(j["skills"].size());
    for (const auto& s : j["skills"])
        if (s.is_string()) skills.push_back(s.get<std::string>());

    const bool ok = l->second.set(skills);
    if (ok) sc::group::saveGroups(GROUP_FILE);
    reply(h, {{"status", ok ? "ok" : "error"},
              {"message", ok ? "Skill 已保存"
                             : "保存失败：skill 不存在/已被同 group 其它链占用/链正在运行"}},
          ok ? 200 : 400);
}

void GroupHttpServer::setListMode(std::string b, HttpHand& h)
{
    nlohmann::json j;
    if (!parse(b, j, h)) return;

    auto g = sc::group::group.find(j.value("group", ""));
    if (g == sc::group::group.end())
    {
        reply(h, {{"status", "error"}, {"message", "group 不存在"}}, 400);
        return;
    }
    auto l = g->second.get(j.value("list", ""));
    if (l == g->second.end())
    {
        reply(h, {{"status", "error"}, {"message", "list 不存在"}}, 400);
        return;
    }

    const std::string mode = j.value("mode", "");
    if (mode != "once" && mode != "loop")
    {
        reply(h, {{"status", "error"}, {"message", "mode 只能是 once 或 loop"}}, 400);
        return;
    }
    if (l->second.isRun())
    {
        reply(h, {{"status", "error"}, {"message", "链正在运行，请先停止"}}, 400);
        return;
    }

    l->second.getInfo().mode =
        (mode == "loop") ? sc::group::SkillListMode::loop
                         : sc::group::SkillListMode::once;
    sc::group::saveGroups(GROUP_FILE);
    reply(h, {{"status", "ok"}, {"mode", mode}});
}

void GroupHttpServer::setListInterval(std::string b, HttpHand& h)
{
    nlohmann::json j;
    if (!parse(b, j, h)) return;

    auto g = sc::group::group.find(j.value("group", ""));
    if (g == sc::group::group.end())
    {
        reply(h, {{"status", "error"}, {"message", "group 不存在"}}, 400);
        return;
    }
    auto l = g->second.get(j.value("list", ""));
    if (l == g->second.end())
    {
        reply(h, {{"status", "error"}, {"message", "list 不存在"}}, 400);
        return;
    }

    if (!j.contains("interval") || !j["interval"].is_number_integer())
    {
        reply(h, {{"status", "error"}, {"message", "缺少 interval 整数"}}, 400);
        return;
    }
    if (l->second.isRun())
    {
        reply(h, {{"status", "error"}, {"message", "链正在运行，请先停止"}}, 400);
        return;
    }

    int interval = j["interval"].get<int>();
    if (interval < 0) interval = 0;
    l->second.getInfo().interval = interval;
    sc::group::saveGroups(GROUP_FILE);
    reply(h, {{"status", "ok"}, {"interval", interval}});
}

void GroupHttpServer::startList(std::string b, HttpHand& h)
{
    nlohmann::json j;
    if (!parse(b, j, h)) return;

    auto g = sc::group::group.find(j.value("group", ""));
    if (g == sc::group::group.end())
    {
        reply(h, {{"status", "error"}, {"message", "group 不存在"}}, 400);
        return;
    }
    auto l = g->second.get(j.value("list", ""));
    if (l == g->second.end())
    {
        reply(h, {{"status", "error"}, {"message", "list 不存在"}}, 400);
        return;
    }

    // 全局约束：同一时刻只允许一个 group 运行
    if (!sc::group::canStartGroup(g->first))
    {
        reply(h, {{"status", "error"},
                  {"message", "当前已有 group 在运行: " +
                              joinNames(sc::group::runningGroups()) +
                              "，同一时刻只能运行一个 group"}}, 409);
        return;
    }

    l->second.run();
    reply(h, {{"status", "ok"}});
}

void GroupHttpServer::stopList(std::string b, HttpHand& h)
{
    nlohmann::json j;
    if (!parse(b, j, h)) return;

    auto g = sc::group::group.find(j.value("group", ""));
    if (g == sc::group::group.end())
    {
        reply(h, {{"status", "error"}, {"message", "group 不存在"}}, 400);
        return;
    }
    auto l = g->second.get(j.value("list", ""));
    if (l == g->second.end())
    {
        reply(h, {{"status", "error"}, {"message", "list 不存在"}}, 400);
        return;
    }

    l->second.stop();
    reply(h, {{"status", "ok"}});
}

void GroupHttpServer::startGroup(std::string b, HttpHand& h)
{
    nlohmann::json j;
    if (!parse(b, j, h)) return;

    auto g = sc::group::group.find(j.value("group", ""));
    if (g == sc::group::group.end())
    {
        reply(h, {{"status", "error"}, {"message", "group 不存在"}}, 400);
        return;
    }

    // 全局约束：同一时刻只允许一个 group 运行
    if (!sc::group::canStartGroup(g->first))
    {
        reply(h, {{"status", "error"},
                  {"message", "当前已有 group 在运行: " +
                              joinNames(sc::group::runningGroups()) +
                              "，同一时刻只能运行一个 group"}}, 409);
        return;
    }

    std::size_t count = 0;
    for (auto it = g->second.begin(); it != g->second.end(); ++it)
    {
        it->second.run();
        ++count;
    }
    reply(h, {{"status", "ok"}, {"count", count}});
}

void GroupHttpServer::stopGroup(std::string b, HttpHand& h)
{
    nlohmann::json j;
    if (!parse(b, j, h)) return;

    auto g = sc::group::group.find(j.value("group", ""));
    if (g == sc::group::group.end())
    {
        reply(h, {{"status", "error"}, {"message", "group 不存在"}}, 400);
        return;
    }

    std::size_t count = 0;
    for (auto it = g->second.begin(); it != g->second.end(); ++it)
    {
        it->second.stop();
        ++count;
    }
    reply(h, {{"status", "ok"}, {"count", count}});
}

// ============================================================
// 相机标定
// ============================================================

void GroupHttpServer::getCalibConfig(std::string, HttpHand& h)
{
    reply(h, {{"status", "ok"}, {"config", calibConfigToJson(calibratecamera_)}});
}

void GroupHttpServer::setCalibConfig(std::string b, HttpHand& h)
{
    if (calibRunning_.load())
    {
        reply(h, {{"status", "error"}, {"message", "标定正在运行，暂不能修改配置"}}, 400);
        return;
    }

    nlohmann::json req;
    if (!parse(b, req, h)) return;
    if (!req.is_object())
    {
        reply(h, {{"status", "error"}, {"message", "body 应为 JSON 对象"}}, 400);
        return;
    }

    try
    {
        if (req.contains("commonConfigPath") && req["commonConfigPath"].is_string())
            calibratecamera_.setCommonConfigPath(req["commonConfigPath"].get<std::string>());
        if (req.contains("path") && req["path"].is_string())
            calibratecamera_.setPath(req["path"].get<std::string>());
        if (req.contains("matrixName") && req["matrixName"].is_string())
            calibratecamera_.setMatrixName(req["matrixName"].get<std::string>());
        if (req.contains("coeffsName") && req["coeffsName"].is_string())
            calibratecamera_.setCoeffsName(req["coeffsName"].get<std::string>());
        if (req.contains("cols") && req["cols"].is_number_integer())
            calibratecamera_.setCols(req["cols"].get<int>());
        if (req.contains("rows") && req["rows"].is_number_integer())
            calibratecamera_.setRows(req["rows"].get<int>());
        if (req.contains("distance") && req["distance"].is_number_integer())
            calibratecamera_.setDistance(req["distance"].get<int>());
    }
    catch (const std::exception& e)
    {
        reply(h, {{"status", "error"}, {"message", std::string("设置失败：") + e.what()}}, 400);
        return;
    }

    sc::tools::logger()->info("[Http] 标定配置已更新");
    reply(h, {{"status", "ok"}, {"config", calibConfigToJson(calibratecamera_)}});
}

void GroupHttpServer::startCalib(std::string, HttpHand& h)
{
    bool expected = false;
    if (!calibRunning_.compare_exchange_strong(expected, true))
    {
        reply(h, {{"status", "error"}, {"message", "标定正在进行中，请等待完成"}}, 400);
        return;
    }

    {
        std::lock_guard<std::mutex> lk(calibMutex_);
        calibState_ = "running";
        calibResult_.clear();
    }

    sc::tools::logger()->info("[Http] 启动标定线程");

    std::thread([this]() {
        std::string result;
        std::string state;
        try
        {
            result = calibratecamera_.start();
            state  = "done";
        }
        catch (const std::exception& e)
        {
            result = std::string("标定异常: ") + e.what();
            state  = "failed";
        }
        catch (...)
        {
            result = "标定异常: 未知错误";
            state  = "failed";
        }

        {
            std::lock_guard<std::mutex> lk(calibMutex_);
            calibState_  = state;
            calibResult_ = result;
        }
        calibRunning_.store(false);
        sc::tools::logger()->info("[Http] 标定线程结束，state={}，result={}", state, result);
    }).detach();

    reply(h, {{"status", "ok"},
              {"message", "标定已启动，请轮询 GetCalibrateStatus 获取结果"},
              {"state", "running"}});
}

void GroupHttpServer::getCalibStatus(std::string, HttpHand& h)
{
    nlohmann::json j;
    {
        std::lock_guard<std::mutex> lk(calibMutex_);
        j["state"]   = calibState_;
        j["running"] = (calibState_ == "running");
        if (!calibResult_.empty()) j["result"] = calibResult_;
    }
    j["status"] = "ok";
    reply(h, j);
}

void GroupHttpServer::openCalibFolder(std::string, HttpHand& h)
{
    const std::string folder = calibratecamera_.getPath();
    if (folder.empty())
    {
        reply(h, {{"status", "error"}, {"message", "标定图片路径为空，请先保存配置"}}, 400);
        return;
    }

    std::error_code ec;
    const std::filesystem::path absPath = std::filesystem::absolute(folder, ec);
    if (ec || !std::filesystem::exists(absPath, ec) || !std::filesystem::is_directory(absPath, ec))
    {
        reply(h, {{"status", "error"}, {"message", "路径不存在或不是目录: " + folder}}, 400);
        return;
    }

    const std::string abs = absPath.string();
    if (openFolderInSystem(abs))
    {
        sc::tools::logger()->info("[Http] 已打开标定文件夹: {}", abs);
        reply(h, {{"status", "ok"}, {"path", abs}});
    }
    else
    {
        sc::tools::logger()->warn("[Http] 打开标定文件夹失败: {}", abs);
        reply(h, {{"status", "error"}, {"message", "打开失败: " + abs}}, 500);
    }
}

// ============================================================
// 手眼标定
// ============================================================

void GroupHttpServer::getHeadEyeConfig(std::string, HttpHand& h)
{
    reply(h, {{"status", "ok"}, {"config", headeyeConfigToJson(calibrateheadeye_)}});
}

void GroupHttpServer::setHeadEyeConfig(std::string b, HttpHand& h)
{
    if (headeyeRunning_.load())
    {
        reply(h, {{"status", "error"}, {"message", "手眼标定正在运行，暂不能修改配置"}}, 400);
        return;
    }

    nlohmann::json req;
    if (!parse(b, req, h)) return;
    if (!req.is_object())
    {
        reply(h, {{"status", "error"}, {"message", "body 应为 JSON 对象"}}, 400);
        return;
    }

    try
    {
        if (req.contains("commonConfigPath") && req["commonConfigPath"].is_string())
            calibrateheadeye_.setCommonConfigPath(req["commonConfigPath"].get<std::string>());
        if (req.contains("path") && req["path"].is_string())
            calibrateheadeye_.setPath(req["path"].get<std::string>());
        if (req.contains("matrixName") && req["matrixName"].is_string())
            calibrateheadeye_.setMatrixName(req["matrixName"].get<std::string>());
        if (req.contains("coeffsName") && req["coeffsName"].is_string())
            calibrateheadeye_.setCoeffsName(req["coeffsName"].get<std::string>());
        if (req.contains("R_gimbal2imubodyName") && req["R_gimbal2imubodyName"].is_string())
            calibrateheadeye_.setRGimbal2ImuBodyName(req["R_gimbal2imubodyName"].get<std::string>());
        if (req.contains("R_camera2gimbalName") && req["R_camera2gimbalName"].is_string())
            calibrateheadeye_.setRCamera2GimbalName(req["R_camera2gimbalName"].get<std::string>());
        if (req.contains("t_camera2gimbalName") && req["t_camera2gimbalName"].is_string())
            calibrateheadeye_.setTCamera2GimbalName(req["t_camera2gimbalName"].get<std::string>());
        if (req.contains("cols") && req["cols"].is_number_integer())
            calibrateheadeye_.setCols(req["cols"].get<int>());
        if (req.contains("rows") && req["rows"].is_number_integer())
            calibrateheadeye_.setRows(req["rows"].get<int>());
        if (req.contains("distance") && req["distance"].is_number_integer())
            calibrateheadeye_.setDistance(req["distance"].get<int>());
    }
    catch (const std::exception& e)
    {
        reply(h, {{"status", "error"}, {"message", std::string("设置失败：") + e.what()}}, 400);
        return;
    }

    sc::tools::logger()->info("[Http] 手眼标定配置已更新");
    reply(h, {{"status", "ok"}, {"config", headeyeConfigToJson(calibrateheadeye_)}});
}

void GroupHttpServer::startHeadEye(std::string, HttpHand& h)
{
    bool expected = false;
    if (!headeyeRunning_.compare_exchange_strong(expected, true))
    {
        reply(h, {{"status", "error"}, {"message", "手眼标定正在进行中，请等待完成"}}, 400);
        return;
    }

    {
        std::lock_guard<std::mutex> lk(headeyeMutex_);
        headeyeState_ = "running";
        headeyeResult_.clear();
    }

    sc::tools::logger()->info("[Http] 启动手眼标定线程");

    std::thread([this]() {
        std::string result;
        std::string state;
        try
        {
            result = calibrateheadeye_.start();
            state  = "done";
        }
        catch (const std::exception& e)
        {
            result = std::string("手眼标定异常: ") + e.what();
            state  = "failed";
        }
        catch (...)
        {
            result = "手眼标定异常: 未知错误";
            state  = "failed";
        }

        {
            std::lock_guard<std::mutex> lk(headeyeMutex_);
            headeyeState_  = state;
            headeyeResult_ = result;
        }
        headeyeRunning_.store(false);
        sc::tools::logger()->info("[Http] 手眼标定线程结束，state={}，result={}", state, result);
    }).detach();

    reply(h, {{"status", "ok"},
              {"message", "手眼标定已启动，请轮询 GetHeadEyeStatus 获取结果"},
              {"state", "running"}});
}

void GroupHttpServer::getHeadEyeStatus(std::string, HttpHand& h)
{
    nlohmann::json j;
    {
        std::lock_guard<std::mutex> lk(headeyeMutex_);
        j["state"]   = headeyeState_;
        j["running"] = (headeyeState_ == "running");
        if (!headeyeResult_.empty()) j["result"] = headeyeResult_;
    }
    j["status"] = "ok";
    reply(h, j);
}

void GroupHttpServer::openHeadEyeFolder(std::string, HttpHand& h)
{
    const std::string folder = calibrateheadeye_.getPath();
    if (folder.empty())
    {
        reply(h, {{"status", "error"}, {"message", "手眼标定图片路径为空，请先保存配置"}}, 400);
        return;
    }

    std::error_code ec;
    const std::filesystem::path absPath = std::filesystem::absolute(folder, ec);
    if (ec || !std::filesystem::exists(absPath, ec) || !std::filesystem::is_directory(absPath, ec))
    {
        reply(h, {{"status", "error"}, {"message", "路径不存在或不是目录: " + folder}}, 400);
        return;
    }

    const std::string abs = absPath.string();
    if (openFolderInSystem(abs))
    {
        sc::tools::logger()->info("[Http] 已打开手眼标定文件夹: {}", abs);
        reply(h, {{"status", "ok"}, {"path", abs}});
    }
    else
    {
        sc::tools::logger()->warn("[Http] 打开手眼标定文件夹失败: {}", abs);
        reply(h, {{"status", "error"}, {"message", "打开失败: " + abs}}, 500);
    }
}

// ============================================================
// 启动 / 停止 / 配置
// ============================================================

bool GroupHttpServer::start()
{
    if (!enabled_) return true;
    // 不自动打开浏览器：地址由 Http::start() 打印到控制台，用户自己点开
    return http_.start();
}
void GroupHttpServer::stop()  { if (enabled_) http_.stop(); }

std::string GroupHttpServer::consoleUrl() const
{
    // 用实际监听地址拼 URL：0.0.0.0 是本机所有网卡，浏览器请用 127.0.0.1
    std::string host = http_.host();
    if (host.empty() || host == "0.0.0.0") host = "127.0.0.1";
    return "http://" + host + ":" + std::to_string(http_.port()) + "/";
}

bool GroupHttpServer::openConsole()
{
    const std::string url = consoleUrl();

#ifdef _WIN32
    HINSTANCE ret = ShellExecuteA(nullptr, "open", url.c_str(),
                                  nullptr, nullptr, SW_SHOWNORMAL);
    const bool ok = reinterpret_cast<INT_PTR>(ret) > 32;
#else
    const std::string cmd = "xdg-open \"" + url + "\" >/dev/null 2>&1 &";
    const bool ok = std::system(cmd.c_str()) == 0;
#endif

    if (ok) sc::tools::logger()->info("[Http] 已打开控制台网页: {}", url);
    else    sc::tools::logger()->warn("[Http] 自动打开浏览器失败，请手动访问: {}", url);
    return ok;
}

bool GroupHttpServer::writeEnabled(bool enabled)
{
    std::ifstream in(config_);
    if (!in) return false;

    std::string s((std::istreambuf_iterator<char>(in)), {});
    const std::string key  = "http_enabled";
    const std::string line = key + " : " + (enabled ? "true" : "false");

    const auto p = s.find(key);
    if (p == std::string::npos)
    {
        s = line + "\n" + s;
    }
    else
    {
        const auto e = s.find('\n', p);
        s.replace(p, e == std::string::npos ? s.size() - p : e - p, line);
    }

    std::ofstream out(config_, std::ios::trunc);
    out << s;
    return static_cast<bool>(out);
}

bool GroupHttpServer::setEnabled(bool enabled)
{
    if (!writeEnabled(enabled)) return false;

    if (enabled && !enabled_)
    {
        enabled_ = true;
        return http_.start();
    }
    if (!enabled && enabled_)
    {
        http_.stop();
        enabled_ = false;
    }
    return true;
}

} // namespace sc::net
