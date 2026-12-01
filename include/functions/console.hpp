/**
 * @file        console.hpp
 * @brief       控制台控制程序
 * @author      o_O a17398481273@163.com
 * @date        2026-12-01
 */

#ifndef FUNCTIONS_CONSOLE_HPP
#define FUNCTIONS_CONSOLE_HPP
#include <iosfwd>
#include <string>

#ifdef _WIN32
    #ifdef FUNCTIONS_EXPORTS
        #define FUNCTIONS_API __declspec(dllexport)
    #else
        #define FUNCTIONS_API __declspec(dllimport)
    #endif
#else
    #define FUNCTIONS_API
#endif
namespace sc::functions
{
class FUNCTIONS_API Console
{
public:
    /**
     * @brief 运行控制台
     * @param input 输入流
     * @param output 输出流
     */
    void run(std::istream& input, std::ostream& output);
    
    /**
     * @brief 执行一条命令
     * @param line 命令行
     * @param output 输出流
     * @return true 执行成功
     * @return false 执行失败
     */
    bool execute(const std::string& line, std::ostream& output);

private:
    std::string currentGroup_; /// 当前操作的技能组名称
};
} // namespace sc::functions
#endif // FUNCTIONS_CONSOLE_HPP
