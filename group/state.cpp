#include "group/state.hpp"

#include <filesystem>
#include <fstream>
#include <sstream>

#include <yaml-cpp/yaml.h>

namespace sc::group
{
    namespace
    {
        std::string readText(const std::string& path)
        {
            std::ifstream in(path, std::ios::binary);
            if (!in) return {};

            std::ostringstream ss;
            ss << in.rdbuf();
            return ss.str();
        }

        bool writeYamlAtomic(const std::string& path,
                             const std::string& content,
                             std::string& error)
        {
            if (content.empty())
            {
                error = "配置内容为空";
                return false;
            }

            // 先校验 YAML 能否解析，避免把坏文件写进去
            try
            {
                YAML::Load(content);
            }
            catch (const std::exception& e)
            {
                error = std::string("YAML 格式错误: ") + e.what();
                return false;
            }

            // 先写临时文件，成功后再原子替换，避免写到一半损坏原文件
            const std::string tmp = path + ".tmp";
            {
                std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
                if (!out)
                {
                    error = "无法写入临时文件: " + tmp;
                    return false;
                }

                out << content;
                if (!out)
                {
                    error = "写入临时文件失败: " + tmp;
                    return false;
                }
            }

            std::error_code ec;
            std::filesystem::rename(tmp, path, ec);
            if (ec)
            {
                std::filesystem::remove(tmp, ec);
                error = "替换配置文件失败: " + path;
                return false;
            }

            return true;
        }

        std::string commonConfigPath()
        {
            try
            {
                const YAML::Node cfg = YAML::LoadFile("configs/config.yaml");
                if (cfg["common_configPath"] && cfg["common_configPath"].IsScalar())
                    return cfg["common_configPath"].as<std::string>();
            }
            catch (...)
            {
            }
            return "skills/config.yaml";
        }
    } // namespace

    std::map<std::string,SkillGroup> group; 

    json getGroupsInfoJson()
    {
        json result = json::array();
        for (const auto& item : group)
            result.push_back(getGroupInfoJson(&item.second));
        return result;
    }

    json getSkillsInfoJson()
    {
        json result = json::array();
        for (const auto& item : tools::SC_ALL_SKILL_INFO)
            result.push_back(getSkillInfoJson(&item.second));
        return result;
    }

    std::string getSkillConfigText(const std::string& name)
    {
        auto it = tools::SC_ALL_SKILL_INFO.find(name);
        if (it == tools::SC_ALL_SKILL_INFO.end()) return {};

        const std::string& path = it->second.skill.config;
        if (path.empty()) return {};

        return readText(path);
    }

    bool saveSkillConfigText(const std::string& name,
                             const std::string& content,
                             std::string& error)
    {
        auto it = tools::SC_ALL_SKILL_INFO.find(name);
        if (it == tools::SC_ALL_SKILL_INFO.end())
        {
            error = "skill 不存在: " + name;
            return false;
        }

        const std::string path = it->second.skill.config;
        if (path.empty())
        {
            error = "该 skill 没有配置 config 路径";
            return false;
        }

        return writeYamlAtomic(path, content, error);
    }

    std::string getCommonConfigPath()
    {
        return commonConfigPath();
    }

    std::string getCommonConfigText()
    {
        return readText(commonConfigPath());
    }

    bool saveCommonConfigText(const std::string& content, std::string& error)
    {
        return writeYamlAtomic(commonConfigPath(), content, error);
    }

    json getGroupMemoryJson(const std::string& name)
    {
        json result = json::array();
        auto item = group.find(name);
        if (item == group.end()) return result;
        for (const auto& key : item->second.getMemory().keys())
        {
            result.push_back({{"name", key},
                              {"type", item->second.getMemory().typeName(key)},
                              {"size", item->second.getMemory().sizeOf(key)}});
        }
        return result;
    }

    bool loadGroups(const std::string& path)
    {
        std::ifstream input(path);
        if (!input) return false;

        json data;
        try { input >> data; }
        catch (...) { return false; }
        if (!data.is_array()) return false;

        group.clear();
        for (const auto& groupItem : data)
        {
            if (!groupItem.is_object()) continue;
            const std::string groupName = groupItem.value("name", "");
            if (groupName.empty()) continue;

            auto groupResult = group.try_emplace(groupName, groupName);
            if (!groupResult.second) continue;
            auto& current = groupResult.first->second;
            const auto lists = groupItem.value("lists", json::array());
            if (!lists.is_array()) continue;

            for (const auto& listItem : lists)
            {
                if (!listItem.is_object()) continue;
                const std::string listName = listItem.value("name", "");
                if (listName.empty()) continue;
                std::vector<std::string> skills;
                const auto skillItems = listItem.value("skills", json::array());
                if (skillItems.is_array())
                {
                    for (const auto& skill : skillItems)
                    {
                        if (skill.is_object()) skills.push_back(skill.value("name", ""));
                        else if (skill.is_string()) skills.push_back(skill.get<std::string>());
                    }
                }
                auto list = current.addList(listName, skills);
                if (list == current.end()) continue;
                auto& info = list->second.getInfo();
                info.interval = listItem.value("interval", 50);
                info.mode = listItem.value("mode", "loop") == "loop"
                                ? SkillListMode::loop : SkillListMode::once;
            }
        }
        return true;
    }

    bool saveGroups(const std::string& path)
    {
        std::ofstream output(path, std::ios::trunc);
        if (!output) return false;
        output << getGroupsInfoJson().dump(4) << '\n';
        return static_cast<bool>(output);
    }

    std::vector<std::string> runningGroups()
    {
        std::vector<std::string> result;
        for (auto& item : group)
        {
            bool running = false;
            for (auto it = item.second.begin(); it != item.second.end(); ++it)
            {
                if (it->second.isRun())
                {
                    running = true;
                    break;
                }
            }
            if (running) result.push_back(item.first);
        }
        return result;
    }

    bool canStartGroup(const std::string& name)
    {
        for (auto& item : group)
        {
            if (item.first == name) continue;   // 自己不算冲突
            for (auto it = item.second.begin(); it != item.second.end(); ++it)
            {
                if (it->second.isRun()) return false;
            }
        }
        return true;
    }
}
