/*************************************************
 * 描述: 零 Boost 依赖的类型词法转换工具（基于 C++20 <charconv>）
 *
 * File: lexical_cast.h
 * Author: Rare
 * Date: 2026/12/25
 * ************************************************/
#ifndef __RARE_LEXICAL_CAST_H__
#define __RARE_LEXICAL_CAST_H__

#include <charconv>
#include <concepts>
#include <string>
#include <string_view>
#include <system_error>
#include <type_traits>
#include <typeinfo>

namespace rare {

    /**
     * @brief 词法类型转换失败异常（继承自 std::bad_cast -> std::exception）
     */
    class bad_lexical_cast : public std::bad_cast {
    public:
        explicit bad_lexical_cast(
                const char* msg = "bad lexical cast: source type value could not be interpreted as target") noexcept
            : m_msg(msg) {
        }

        const char* what() const noexcept override {
            return m_msg;
        }

    private:
        const char* m_msg;
    };

    namespace detail {
        template<class T>
        concept StringSource = std::same_as<T, std::string> || std::same_as<T, std::string_view> ||
                               std::same_as<std::decay_t<T>, const char*> || std::same_as<std::decay_t<T>, char*>;

        // bool 和 char 单独处理，int8_t 和 uint8_t 按数值转换。
        template<class T>
        concept LexicalScalar = std::same_as<T, bool> || std::same_as<T, char> ||
                                (std::is_arithmetic_v<T> &&
                                 requires(const char* p, T& v) { std::from_chars(p, p, v); });

        template<class From, class To>
        concept LexicalCastable = std::same_as<From, To> ||
                                  (StringSource<From> && (LexicalScalar<To> || std::same_as<To, std::string>)) ||
                                  (LexicalScalar<From> && std::same_as<To, std::string>);

        template<class T>
        bool parse_number(std::string_view text, T& out) {
            if (text.empty()) {
                return false;
            }
            // from_chars 不接受前导加号，只允许跳过一个合法的 '+'。
            if (text.front() == '+') {
                text.remove_prefix(1);
                if (text.empty() || text.front() == '-' || text.front() == '+') {
                    return false;
                }
            }
            T value{};
            const char* end = text.data() + text.size();
            auto [ptr, ec] = std::from_chars(text.data(), end, value);
            if (ec != std::errc{} || ptr != end) {
                return false;
            }
            out = value;
            return true;
        }
    }// namespace detail

    /// 同类型直接赋值，字符串与标量双向转换。格式错误或越界时返回 false，保留 out 原值。
    template<class To, class From>
        requires detail::LexicalCastable<From, To> bool
    try_lexical_cast(const From& from, To& out) {
        if constexpr (std::same_as<From, To>) {
            out = from;
        } else if constexpr (detail::StringSource<From>) {
            std::string_view text;
            if constexpr (std::is_array_v<From>) {
                // 只在数组边界内查找 '\0'，也支持未以 '\0' 结尾的字符数组。
                text = std::string_view(from, std::extent_v<From>);
                text = text.substr(0, text.find('\0'));
            } else {
                if constexpr (std::is_pointer_v<From>) {
                    if (!from) {
                        return false;
                    }
                }
                text = from;
            }

            if constexpr (std::same_as<To, std::string>) {
                out = text;
            } else if constexpr (std::same_as<To, bool>) {
                if (text == "1" || text == "true" || text == "True" || text == "TRUE") {
                    out = true;
                } else if (text == "0" || text == "false" || text == "False" || text == "FALSE") {
                    out = false;
                } else {
                    return false;
                }
            } else if constexpr (std::same_as<To, char>) {
                if (text.size() != 1) {
                    return false;
                }
                out = text.front();
            } else {
                return detail::parse_number(text, out);
            }
        } else if constexpr (std::same_as<From, bool>) {
            out = from ? "true" : "false";
        } else if constexpr (std::same_as<From, char>) {
            out.assign(1, from);
        } else {
            char buf[128];
            auto [ptr, ec] = std::to_chars(buf, buf + sizeof(buf), from);
            if (ec != std::errc{}) {
                return false;
            }
            out.assign(buf, ptr);
        }
        return true;
    }

    /// 配置解析等需要异常的调用方使用此接口。
    template<class To, class From>
        requires detail::LexicalCastable<From, To>
    To lexical_cast(const From& from) {
        To out{};
        if (!try_lexical_cast(from, out)) {
            throw bad_lexical_cast();
        }
        return out;
    }

}// namespace rare

#endif
