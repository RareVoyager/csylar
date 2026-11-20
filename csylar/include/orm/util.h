/*************************************************
 * 描述: orm 使用到的util封装
 *
 * File: util.h
 * Author: Rare
 * Date: 2026/11/19-10:50
 * Update:
 * ************************************************/
#ifndef __RARE_UTIL_H__
#define __RARE_UTIL_H__

#include <tinyxml2.h>

#include <string>


namespace rare {
    namespace orm {
        std::string GetAsVariable(const std::string& v);
        std::string GetAsClassName(const std::string& v);
        std::string GetAsMemberName(const std::string& v);
        std::string GetAsGetFunName(const std::string& v);
        std::string GetAsSetFunName(const std::string& v);
        std::string XmlToString(const tinyxml2::XMLNode& node);
        std::string GetAsDefineMacro(const std::string& v);
    }// namespace orm
}// namespace rare

#endif