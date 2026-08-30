#include <iostream>
#include <utility>
#include <sstream>
#include <include/logger/logger.h>
#include <yaml-cpp/yaml.h>


namespace rare
{
	void StdoutLogAppender::log(std::shared_ptr<Logger> logger, LogLevel::Level level, LogEvent::ptr event)
	{
		// 为了实现日志过滤
		if (level >= m_level)
		{
			Mutex::Lock lock(&m_mutex);
			// 循环遍历m_items 输出完整日志信息
			std::cout << m_formatter->format(logger, level, event);
		}
	}

	std::string StdoutLogAppender::toYamlString() {
		// MutexType::Lock lock(m_mutex);
		YAML::Node node;
		node["type"] = "StdoutLogAppender";
		if(m_level != LogLevel::UNKNOW) {
			node["level"] = LogLevel::ToString(m_level);
		}
		if(m_hasFormatter && m_formatter) {
			node["formatter"] = m_formatter->getPattern();
		}
		std::stringstream ss;
		ss << node;
		return ss.str();
	}

	FileLogAppender::FileLogAppender(std::string  filename)
		: m_filename(std::move(filename))
	{
		reopen();
	}

	void FileLogAppender::log(std::shared_ptr<Logger> logger, LogLevel::Level level, LogEvent::ptr event)
	{
		if (level >= m_level)
		{
			uint64_t now = time(nullptr);
			if (now != m_lastTime)
			{
				reopen();
				m_lastTime = now;
			}
			Mutex::Lock lock(&m_mutex);
			m_fileStream << m_formatter->format(logger, level, event);
		}

	}

	std::string FileLogAppender::toYamlString() {
		Mutex::Lock lock(&m_mutex);
		YAML::Node node;
		node["type"] = "FileLogAppender";
		node["file"] = m_filename;
		if(m_level != LogLevel::UNKNOW) {
			node["level"] = LogLevel::ToString(m_level);
		}
		if(m_hasFormatter && m_formatter) {
			node["formatter"] = m_formatter->getPattern();
		}
		std::stringstream ss;
		ss << node;
		return ss.str();
	}

	bool FileLogAppender::reopen()
	{
		Mutex::Lock lock(&m_mutex);
		if (m_fileStream)
		{
			m_fileStream.close();
		}
		m_fileStream.open(m_filename, std::ios::app);
		return m_fileStream.is_open();
	}

	void LogAppender::setFormatter(LogFormatter::ptr formatter)
	{
		Mutex::Lock lock(&m_mutex);
		m_formatter = std::move(formatter);
		if (m_formatter)
		{
			m_hasFormatter = true;
		}
		else
		{
			m_hasFormatter = false;
		}
	}

	void LogAppender::setLevel(LogLevel::Level level)
	{
		m_level = level;
	}
}
