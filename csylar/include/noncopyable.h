/*************************************************
 * 描述：不可拷贝类的封装
 *
 * File：noncopyable.h
 * Author：Rare
 * Date：2026/9/4 15:38
 * Update：
 * ************************************************/
#ifndef __RARE_NONCOPYABLE__H
#define __RARE_NONCOPYABLE__H

// @brife: 对象无法拷贝, 赋值
class Noncopyable {
public:
    Noncopyable() = default;
    ~Noncopyable() = default;

    Noncopyable(const Noncopyable&) = delete;
    Noncopyable& operator=(const Noncopyable&) = delete;
    Noncopyable(const Noncopyable&&) = delete;
    Noncopyable& operator=(const Noncopyable&&) = delete;
};

#endif