#include "group/memory.hpp"

#include <opencv2/core.hpp>

#include <string>
#include <typeinfo>
#include <utility>
#include <vector>

namespace sc::group
{
namespace
{

/**
 * @brief 把 std::any 里的类型翻译成可读名字
 * @note  未知类型退回 typeid(...).name()，不会抛异常
 */
std::string describeType(const std::any& value)
{
    const std::type_info& t = value.type();

#define SC_SCALAR_NAME(T) if (t == typeid(T)) return #T;
    SC_SCALAR_NAME(bool)
    SC_SCALAR_NAME(char)
    SC_SCALAR_NAME(signed char)
    SC_SCALAR_NAME(unsigned char)
    SC_SCALAR_NAME(short)
    SC_SCALAR_NAME(unsigned short)
    SC_SCALAR_NAME(int)
    SC_SCALAR_NAME(unsigned int)
    SC_SCALAR_NAME(long)
    SC_SCALAR_NAME(unsigned long)
    SC_SCALAR_NAME(long long)
    SC_SCALAR_NAME(unsigned long long)
    SC_SCALAR_NAME(float)
    SC_SCALAR_NAME(double)
    SC_SCALAR_NAME(long double)
#undef SC_SCALAR_NAME

    if (t == typeid(std::string)) return "string";
    if (t == typeid(cv::Mat))     return "cv::Mat";

#define SC_VEC_NAME(T) \
    if (t == typeid(std::vector<T>)) return std::string("vector<") + #T + ">";
    SC_VEC_NAME(int)
    SC_VEC_NAME(unsigned int)
    SC_VEC_NAME(long long)
    SC_VEC_NAME(unsigned long long)
    SC_VEC_NAME(float)
    SC_VEC_NAME(double)
    SC_VEC_NAME(char)
    SC_VEC_NAME(unsigned char)
    SC_VEC_NAME(short)
    SC_VEC_NAME(unsigned short)
#undef SC_VEC_NAME

    if (t == typeid(std::vector<std::string>)) return "vector<string>";
    if (t == typeid(std::vector<cv::Mat>))     return "vector<cv::Mat>";

    return t.name();
}

/**
 * @brief 计算 std::any 里数据实际占用的字节数
 * @note  cv::Mat 用 total()*elemSize()；vector 用 size()*sizeof(T)；
 *        未知类型返回 0
 */
std::size_t describeSize(const std::any& value)
{
    const std::type_info& t = value.type();

    if (t == typeid(std::string))
        return std::any_cast<const std::string&>(value).size();

    if (t == typeid(cv::Mat))
    {
        const cv::Mat& m = std::any_cast<const cv::Mat&>(value);
        return m.total() * m.elemSize();
    }

#define SC_VEC_SIZE(T) \
    if (t == typeid(std::vector<T>)) \
        return std::any_cast<const std::vector<T>&>(value).size() * sizeof(T);
    SC_VEC_SIZE(int)
    SC_VEC_SIZE(unsigned int)
    SC_VEC_SIZE(long long)
    SC_VEC_SIZE(unsigned long long)
    SC_VEC_SIZE(float)
    SC_VEC_SIZE(double)
    SC_VEC_SIZE(char)
    SC_VEC_SIZE(unsigned char)
    SC_VEC_SIZE(short)
    SC_VEC_SIZE(unsigned short)
#undef SC_VEC_SIZE

    if (t == typeid(std::vector<std::string>))
    {
        std::size_t total = 0;
        for (const auto& s : std::any_cast<const std::vector<std::string>&>(value))
            total += s.size();
        return total;
    }

    if (t == typeid(std::vector<cv::Mat>))
    {
        std::size_t total = 0;
        for (const auto& m : std::any_cast<const std::vector<cv::Mat>&>(value))
            total += m.total() * m.elemSize();
        return total;
    }

#define SC_SCALAR_SIZE(T) if (t == typeid(T)) return sizeof(T);
    SC_SCALAR_SIZE(bool)
    SC_SCALAR_SIZE(char)
    SC_SCALAR_SIZE(signed char)
    SC_SCALAR_SIZE(unsigned char)
    SC_SCALAR_SIZE(short)
    SC_SCALAR_SIZE(unsigned short)
    SC_SCALAR_SIZE(int)
    SC_SCALAR_SIZE(unsigned int)
    SC_SCALAR_SIZE(long)
    SC_SCALAR_SIZE(unsigned long)
    SC_SCALAR_SIZE(long long)
    SC_SCALAR_SIZE(unsigned long long)
    SC_SCALAR_SIZE(float)
    SC_SCALAR_SIZE(double)
    SC_SCALAR_SIZE(long double)
#undef SC_SCALAR_SIZE

    return 0;
}

} // namespace

bool memory::set(std::string name)
{
    std::lock_guard<std::mutex> lock(mutex_);
    if (content_.find(name) != content_.end())
        return false;

    content_.emplace(std::move(name), std::any(0));
    return true;
}

bool memory::set(std::string name, std::any content)
{
    std::lock_guard<std::mutex> lock(mutex_);
    content_.insert_or_assign(std::move(name), std::move(content));
    return true;
}

bool memory::erase(std::string name)
{
    std::lock_guard<std::mutex> lock(mutex_);
    return content_.erase(name) > 0;
}

std::vector<std::string> memory::keys() const
{
    std::lock_guard<std::mutex> lock(mutex_);
    std::vector<std::string> result;
    for (const auto& item : content_) result.push_back(item.first);
    return result;
}

std::string memory::typeName(const std::string& name) const
{
    std::lock_guard<std::mutex> lock(mutex_);
    auto item = content_.find(name);
    return item == content_.end() ? std::string() : describeType(item->second);
}

std::size_t memory::sizeOf(const std::string& name) const
{
    std::lock_guard<std::mutex> lock(mutex_);
    auto item = content_.find(name);
    return item == content_.end() ? 0 : describeSize(item->second);
}

} // namespace sc::group
