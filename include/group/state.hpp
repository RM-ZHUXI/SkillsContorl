/**
 * @file        state.hpp
 * @brief       group组状态管理器,负责上层封装,整体状态管理
 * @author      o_O a17398481273@163.com
 * @date        2026-12-02
 */

#ifndef GROUP_STATE_HPP
#define GROUP_STATE_HPP

#include <nlohmann/json.hpp>

#include "tools_api.hpp"
#include "group/skillgroup.hpp"

using json = nlohmann::json;

namespace sc::group
{
    extern std::map<std::string,SkillGroup> TOOLS_API group;  ///< group组集合

    /**
     * @brief 获取全部Group信息
     */
    json TOOLS_API getGroupsInfoJson();

    /**
     * @brief 获取全部Skill信息
     */
    json TOOLS_API getSkillsInfoJson();

    /**
     * @brief 读取指定 skill 的 YAML 配置文件内容
     * @param name skill 名称
     * @return 文件内容；skill 不存在或读取失败返回空串
     */
    std::string TOOLS_API getSkillConfigText(const std::string& name);

    /**
     * @brief 覆盖写入指定 skill 的 YAML 配置文件
     * @param name    skill 名称
     * @param content 新的 YAML 文本
     * @param error   失败原因
     * @return true 写入成功
     * @note  写入前会校验 YAML 能否解析；先写临时文件再原子替换
     */
    bool TOOLS_API saveSkillConfigText(const std::string& name,
                                    const std::string& content,
                                    std::string& error);

    /**
     * @brief 技能公共配置文件路径
     * @return configs/config.yaml 里的 common_configPath；缺省 "skills/config.yaml"
     */
    std::string TOOLS_API getCommonConfigPath();

    /**
     * @brief 读取技能公共配置文件内容
     */
    std::string TOOLS_API getCommonConfigText();

    /**
     * @brief 覆盖写入技能公共配置文件
     * @param content 新 YAML 文本
     * @param error   失败原因
     */
    bool TOOLS_API saveCommonConfigText(const std::string& content, std::string& error);

    /**
     * @brief 获取指定Group memory的键名、类型和大小
     */
    json TOOLS_API getGroupMemoryJson(const std::string& name);

    /**
     * @brief 从配置文件读取Group
     */
    bool TOOLS_API loadGroups(const std::string& path);

    /**
     * @brief 保存Group到配置文件
     */
    bool TOOLS_API saveGroups(const std::string& path);

    //========================================
    //            全局运行约束
    //========================================

    /**
     * @brief 当前正在运行的 Group 名称列表
     * @return 正在运行的 group 名（正常情况下最多一个）
     * @note  只要该 group 下有任意一条链在跑，就算这个 group 在运行
     */
    std::vector<std::string> TOOLS_API runningGroups();

    /**
     * @brief 是否允许启动指定 Group
     * @return true  当前没有其它 group 在运行，或只有它在运行
     * @return false 已有另一个 group 在运行
     * @note  全局约束：同一时刻只允许一个 group 运行，
     *        与 skill 是否被多个 group 引用无关
     */
    bool TOOLS_API canStartGroup(const std::string& name);

    //========================================
    //               json处理
    //========================================

    /**
     * @brief skill模块处理
     */

    /**
     * @brief 获取指定的skill信息并且打包为json数据
     * @param  name skill名称
     * @return json 打包json
     */    
    inline json getSkillInfoJson(const std::string& name)
    {
    json item;
    auto temp = tools::SC_ALL_SKILL_INFO.find(name);
    if(temp == tools::SC_ALL_SKILL_INFO.end())
    return item;

    item["name"] = temp->second.skill.name;
    item["author"] = temp->second.skill.author;
    item["description"] = temp->second.skill.description;
    item["url"] = temp->second.skill.url;
    item["version"] = temp->second.skill.version;
    item["config"] = temp->second.skill.config;
    return std::move(item);
    }

    /**
     * @brief 获取指定的skill信息并且打包为json数据
     * @param  skill 指定skill的指针
     * @return json 打包json
     */    
    inline json getSkillInfoJson(const tools::SkillInfo* skill)
    {
    json item;
    item["name"] = skill->skill.name;
    item["author"] = skill->skill.author;
    item["description"] = skill->skill.description;
    item["url"] = skill->skill.url;
    item["version"] = skill->skill.version;
    item["config"] = skill->skill.config;
    return std::move(item);
    }

    /**
     * @brief 获取指定的skill被使用的信息并且打包为json数据
     * @param  name skill名称
     * @return json 打包json(数组)
     */    
    inline json getSkillUsedJson(const std::string& name)
    {
    json item = json::array();
    auto temp = tools::SC_ALL_SKILL_INFO.find(name);
    if(temp == tools::SC_ALL_SKILL_INFO.end())
    return item;

    for(auto &e:temp->second.used)
    {
    if(e.second)
        item.push_back(e.first->name());
    }
    return std::move(item);
    }

    /**
     * @brief 获取指定的skill被使用的信息并且打包为json数据
     * @param  skill 指定skill的指针
     * @return json 打包json(数组)
     */    
    inline json getSkillUsedJson(const tools::SkillInfo* skill)
    {
    json item = json::array();
    for(auto &e:skill->used)
    {
    if(e.second)
        item.push_back(e.first->name());
    }
    return std::move(item);
    }

    /**
     * @brief 获取指定的skill信息并且打包为jsonStr数据
     * @param  name skill名称
     * @return std::string 打包jsonStr
     */
    inline std::string getSkillInfoJsonStr(const std::string& name)
    {
    return getSkillInfoJson(name).dump(4);
    }

    /**
     * @brief 获取指定的skill信息并且打包为jsonStr数据
     * @param  skill 指定skill的指针
     * @return std::string 打包jsonStr
     */
    inline std::string getSkillInfoJsonStr(const tools::SkillInfo* skill)
    {
    return getSkillInfoJson(std::move(skill)).dump(4);
    }

    /**
     * @brief 获取指定的skill被使用并且打包为jsonStr数据
     * @param  name skill名称
     * @return std::string 打包jsonStr
     */
    inline std::string getSkillUsedJsonStr(const std::string& name)
    {
    return getSkillUsedJson(name).dump(4);
    }

    /**
     * @brief 获取指定的skill被使用并且打包为jsonStr数据
     * @param  skill 指定skill的指针
     * @return std::string 打包jsonStr
     */
    inline std::string getSkillUsedJsonStr(const tools::SkillInfo* skill)
    {
    return getSkillUsedJson(std::move(skill)).dump(4);
    }

    /**
     * @brief list模块处理
     */

    /**
     * @brief  获取指定的list信息
     * @param  list SkillListInfo*指针
     * @return json 打包json
     */
    inline json getListInfoJson(const SkillListInfo* list)
    {
    json item;
    item["name"] = list->name;
    item["mode"] = list->mode == SkillListMode::once ? std::string("once") : std::string("loop"); 
    item["interval"] = list->interval;

    json skillArray = json::array();
    for(auto &e:list->skills)
    {
    skillArray.push_back(getSkillInfoJson(e));
    }

    item["skills"] = skillArray;
    return std::move(item);
    }

    /**
     * @brief  获取指定的list信息
     * @param  list SkillListInfo*指针
     * @return jsonStr 打包jsonStr
     */
    inline std::string getListInfoJsonStr(SkillListInfo* list)
    {
    return getListInfoJson(list).dump(4);
    }

    /**
     * @brief group模块处理
     */ 

    /**
     * @brief  获取指定的group信息
     * @param  name group名称
     * @return json 打包json
     */
    inline json getGroupInfoJson(const std::string& name)
    {
    json item;
    auto temp = group.find(name);
    if(temp == group.end())
    return item;

    item["name"] = temp->second.name();

    json groupArray = json::array();

    for(auto e = temp->second.begin();e != temp->second.end();e++)
    {
    groupArray.push_back(getListInfoJson(&e->second.getInfo()));
    }

    item["lists"] = std::move(groupArray);

    return std::move(item);
    }

    /**
     * @brief  获取指定的group信息
     * @param  group group指针
     * @return json 打包json
     */
    inline json getGroupInfoJson(const SkillGroup* group)
    {
    json item;

    item["name"] = group->name();

    json groupArray = json::array();

    for(auto e = group->begin();e != group->end();e++)
    {
    groupArray.push_back(getListInfoJson(&e->second.getInfo()));
    }

    item["lists"] = std::move(groupArray);

    return std::move(item);
    }

    /**
     * @brief  获取指定的group信息 
     * @param  name group名称
     * @return jsonStr 打包jsonStr
     */
    inline std::string getGroupInfoJsonStr(const std::string& name)
    {
    return getGroupInfoJson(name).dump(4);
    }

    /**
     * @brief  获取指定的group信息 
     * @param  name group名称
     * @return jsonStr 打包jsonStr
     */
    inline std::string getGroupInfoJsonStr(const SkillGroup* group)
    {
    return getGroupInfoJson(group).dump(4);
    }

} // namespace sc::group

#endif

