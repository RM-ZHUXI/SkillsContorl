/**
 * @file        http.hpp
 * @brief       http服务器(多线程)net头文件
 * @author      o_O a17398481273@163.com
 * @date        2026-12-02
 * @version     1.0.0
 */

#ifndef GROUP_HTTP_SERVER_HPP
#define GROUP_HTTP_SERVER_HPP

#include "net/http.hpp"
#include "group/state.hpp"
#include "functions/calibrate_camera.hpp"
#include "functions/calibrate_headeye.hpp"

#include <atomic>
#include <mutex>
#include <string>

namespace sc::net
{
/**
 * @brief 基于 group + list 架构的 HTTP 控制台
 * @note  旧的 skill-chain 版 HttpServer 已废弃；本类直接操作 sc::group::group
 */
class API GroupHttpServer
{
public:
    explicit GroupHttpServer(const std::string& config);
    ~GroupHttpServer();

    GroupHttpServer(const GroupHttpServer&) = delete;
    GroupHttpServer& operator=(const GroupHttpServer&) = delete;

    bool start();
    void stop();
    bool enabled() const { return enabled_; }
    bool setEnabled(bool enabled);
    std::string consoleUrl() const;

    /**
     * @brief 用系统默认浏览器打开控制台网页
     * @return true 已成功唤起浏览器
     */
    bool openConsole();

private:
    void registerAll();

    // ---------------- group / list ----------------
    void getSkills(std::string, HttpHand&);
    void getSkillConfig(std::string, HttpHand&);
    void saveSkillConfig(std::string, HttpHand&);
    void getCommonConfig(std::string, HttpHand&);
    void saveCommonConfig(std::string, HttpHand&);
    void getGroups(std::string, HttpHand&);
    void getGroup(std::string, HttpHand&);
    void getMemory(std::string, HttpHand&);
    void createGroup(std::string, HttpHand&);
    void deleteGroup(std::string, HttpHand&);
    void addList(std::string, HttpHand&);
    void deleteList(std::string, HttpHand&);
    void setListSkills(std::string, HttpHand&);
    void setListMode(std::string, HttpHand&);
    void setListInterval(std::string, HttpHand&);
    void startList(std::string, HttpHand&);
    void stopList(std::string, HttpHand&);
    void startGroup(std::string, HttpHand&);
    void stopGroup(std::string, HttpHand&);

    // ---------------- 相机标定 ----------------
    void getCalibConfig(std::string, HttpHand&);
    void setCalibConfig(std::string, HttpHand&);
    void startCalib(std::string, HttpHand&);
    void getCalibStatus(std::string, HttpHand&);
    void openCalibFolder(std::string, HttpHand&);

    // ---------------- 手眼标定 ----------------
    void getHeadEyeConfig(std::string, HttpHand&);
    void setHeadEyeConfig(std::string, HttpHand&);
    void startHeadEye(std::string, HttpHand&);
    void getHeadEyeStatus(std::string, HttpHand&);
    void openHeadEyeFolder(std::string, HttpHand&);

    // ---------------- 工具 ----------------
    static bool parse(const std::string&, nlohmann::json&, HttpHand&);
    static void reply(HttpHand&, const nlohmann::json&, int status = 200);
    bool writeEnabled(bool enabled);

    std::string config_;
    bool        enabled_ = true;
    bool        autoOpen_ = true;   ///< 启动成功后自动打开浏览器（config: http_auto_open）
    Http        http_;

    sc::functions::CalibrateCamera  calibratecamera_;
    sc::functions::CalibrateHeadEye calibrateheadeye_;

    std::atomic<bool> calibRunning_{false};
    std::mutex        calibMutex_;
    std::string       calibState_ = "idle";
    std::string       calibResult_;

    std::atomic<bool> headeyeRunning_{false};
    std::mutex        headeyeMutex_;
    std::string       headeyeState_ = "idle";
    std::string       headeyeResult_;
};
} // namespace sc::net

#endif // GROUP_HTTP_SERVER_HPP
