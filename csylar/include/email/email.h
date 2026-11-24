/*************************************************
 * 描述:
 *
 * File: email.h
 * Author: Rare
 * Date: 2026/11/24-18:34
 * Update:
 * ************************************************/
#ifndef __RARE_EMAIL_H__
#define __RARE_EMAIL_H__

#include <map>
#include <memory>
#include <string>
#include <vector>

class EMailEntity {
public:
    typedef std::shared_ptr<EMailEntity> ptr;
    static EMailEntity::ptr CreateAttach(const std::string& filename);

    void addHeader(const std::string& key, const std::string& val);
    std::string getHeader(const std::string& key, const std::string& def = "");

    const std::string& getContent() const {
        return m_content;
    }
    void setContent(const std::string& v) {
        m_content = v;
    }

    std::string toString() const;

private:
    std::map<std::string, std::string> m_headers;
    std::string m_content;
};

class EMail {
public:
    typedef std::shared_ptr<EMail> ptr;
    static EMail::ptr Create(const std::string& from_address, const std::string& from_passwd, const std::string& title,
                             const std::string& body, const std::vector<std::string>& to_address,
                             const std::vector<std::string>& cc_address = {},
                             const std::vector<std::string>& bcc_address = {});
    const std::string& getFromEMailAddress() const {
        return m_fromEMailAddress;
    }


private:
    std::string m_fromEMailAddress;
    std::string m_fromEMailPasswd;
    std::string m_title;
    std::string m_body;
    std::vector<std::string> m_toEMailAddress;
    std::vector<std::string> m_ccEMailAddress;
    std::vector<std::string> m_bccEMailAddress;
    std::vector<EMailEntity::ptr> m_entitys;
};
#endif