#include "group/state.hpp"
#include <fstream>

namespace sc::group
{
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
                info.interval = listItem.value("interval", 1000);
                info.mode = listItem.value("mode", "once") == "loop"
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
