/**
 * @file        skillList.hpp
 * @brief       技能链管理器
 * @author      o_O a17398481273@163.com
 * @date        2026-12-01
 */

#ifndef GROUP_SKILLLIST_HPP
#define GROUP_SKILLLIST_HPP

#include "tools/loadskills.hpp"
#include "tools_api.hpp"
#include "tools/state.hpp"
#include "memory.hpp"

#include <atomic>

namespace sc::group { class SkillGroup; }

namespace sc::group
{

/**
 * @brief 模式设置
 */
enum SkillListMode
{
    once = 0,    ///< 只需要运行一次                                           
    loop = 1     ///< 一直运行
};

/**
 * @brief skill链信息(新版)
 */
struct SkillListInfo
{
    std::string name;                                       ///< 名称(唯一ID)
    SkillListMode mode = SkillListMode::loop;               ///< 模式 once / loop（新建默认 loop）
    int         interval = 50;                              ///< while 轮间隔(毫秒)，0 = 不等待，<0 按 0（新建默认 50）
    std::vector<tools::SkillInfo*> skills;                  ///< 技能列表(按顺序执行)
    
    std::string threadName;                                 ///< 线程池所对应的名称/如果后面reset了name但是threadName不变
    tools::ThreadItem *thread = nullptr;                    ///< 指向线程

    Memory *mem = nullptr;                                  ///< 公共内存池
};

class TOOLS_API SkillList
{
private:
SkillListInfo info_;              ///< skill信息
SkillGroup* group_;               ///< 所属group

std::atomic<int> time{0};         ///< 上一次 runOnce 的耗时(µs)
std::string error;                ///< 上一次错误情况
std::mutex  mtx_error;            ///< 错误情况互斥锁     
private:
/**
 * @brief 线程功能函数
 */
void func(tools::ThreadInfo* input);

/**
 * @brief 睡到指定时刻（可被 stop 打断）
 * @param list     线程信息
 * @param until    目标时刻(steady_clock)
 * @return true 正常睡到点；false 被 stop 打断
 */
static bool sleepUntil(tools::ThreadInfo *list,std::chrono::steady_clock::time_point until);

/**
 * @brief  跑一轮
 * @param  list     线程信息
 * @return true 正常运行 false run异常记录/停止线程
 * @note   运行chain中的所有run()
 */
bool runOnce(tools::ThreadInfo *list);

/**
 * @brief  跑chain链的init
 * @param  list     线程信息
 * @return true 正常运行 false run异常记录logger但是不会影响主线程
 * @note   运行chain中的所有init()
 */
bool runInit(tools::ThreadInfo *list);

/**
 * @brief  跑chain链的end
 * @param  list     线程信息
 * @return true 正常运行 false run异常记录logger但是不会影响主线程
 * @note   运行chain中的所有end()
 */
bool runEnd(tools::ThreadInfo *list);

public:
/**
 * @brief 默认构造
 * @param name list名称
 * @param mem  memory公共内存
 * @note  skillList加入线程池统一名称为"list.xxx"
 */
SkillList(const std::string &name,Memory *mem,SkillGroup* group)
{
    info_.name = name;
    info_.mem = mem;
    this->group_ = group;

    std::string thname = "list." + name;
    info_.threadName = thname;
    tools::threadController.addThread(thname,
        [this](tools::ThreadInfo* input)
        {
            this->func(input);
        });
    this->info_.thread = &tools::threadController[thname];
}

/**
 * @brief  设置skills链name
 * @param  name 名称链
 * @return true  成功设置
 * @return false 设置失败(没有skill/skill被使用/skill正在运行/未知错误)
 */
bool set(const std::string &name)
{
    if(this->isRun())
    {
        return false;
    }
    
    if(!tools::threadController.erase(this->info_.threadName))
    {
        return false;
    }

    info_.thread = nullptr;
    info_.threadName = "list." + name;
    tools::threadController.addThread(info_.threadName,
        [this](tools::ThreadInfo* input)
        {
            this->func(input);
        });
    this->info_.thread = &tools::threadController[info_.threadName];

    this->info_.name = name;
    return true;
}

/**
 * @brief  设置skills链list
 * @param  std::vector<std::string> list 名称链
 * @return true  成功设置
 * @return false 设置失败(没有skill/skill被使用/未知错误)
 * @note   没有做线程防护
 */
bool set(const std::vector<std::string> &list);


/**
 * @brief 构系函数
 * @note  删除线程池对象
 */
~SkillList()
{
    if (info_.thread)info_.thread->stop();
    clear();
    tools::threadController.erase(info_.threadName);
    info_.thread = nullptr;
}

/**
 * @brief 清除skill链，但是不删除线程池对象
 */
bool clear()
{
    if(this->info_.thread->isRun())
    {
        return false;
    }
    for(auto &e:info_.skills)
    {
        e->used[this->group_] = false;
    }
    this->info_.skills.clear();
    return true;
}

/**
 * @brief 返回技能链信息
 */
SkillListInfo& getInfo()
{
    return info_;
}

/**
 * @brief 返回技能链信息const
 */
const SkillListInfo& getInfo() const
{
    return info_;
}

/**
 * @brief 上一次启动/运行/收尾失败的原因（空 = 最近一次没有错误）
 * @note  init 抛异常时会记录在这里，方便控制台/网页看到“为什么这条链没跑”
 */
std::string getError()
{
    std::lock_guard<std::mutex> lk(mtx_error);
    return error;
}

/**
 * @brief 上一次 runOnce 的耗时（微秒；0 = 还没跑过）
 */
int getTime() const
{
    return time.load();
}

/**
 * @brief 运行当前链
 */
void run()
{
    this->info_.thread->run();
}

/**
 * @brief 停止链
 */
void stop()
{
    this->info_.thread->stop();
}

/**
 * @brief 是否正在运行
 * @return true  正在运行
 * @return false 没有运行 
 */
bool isRun()
{
    return this->info_.thread->isRun();
}

};

} // namespace sc::group

#endif
