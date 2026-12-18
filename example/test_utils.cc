#include <unistd.h>

#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

#include "logger.h"
#include "macro.h"
#include "util.h"

namespace fs = std::filesystem;
rare::Logger::ptr g_logger = RARE_LOG_ROOT();

void test_assert() {
    RARE_LOG_INFO(g_logger) << rare::BacktraceToString(10, 0, "    ");
    RARE_ASSERT(false);
    RARE_ASSERT2(0 == 1, "abcdd d");
}

void test_fsutil() {
    const std::string root = "/home/gs/Documents/chenanqi/tmp";
    rare::FSUtil::Rm(root);

    // 1. Mkdir
    bool ok = rare::FSUtil::Mkdir(root + "/a/b/c");
    RARE_ASSERT(ok && fs::is_directory(root + "/a/b/c"));
    ok = rare::FSUtil::Mkdir(root + "/a/b/c");// 已存在 -> true
    RARE_ASSERT(ok);
    ok = rare::FSUtil::Mkdir("");// 空路径 -> false
    RARE_ASSERT(!ok);

    // 2. OpenForWrite & OpenForRead
    std::ofstream ofs;
    ok = rare::FSUtil::OpenForWrite(ofs, root + "/auto/data.txt", std::ios::out);
    RARE_ASSERT(ok);
    ofs << "hello world";
    ofs << "\nhello csylar";
    ofs.close();

    std::ifstream ifs;
    ok = rare::FSUtil::OpenForRead(ifs, root + "/auto/data.txt", std::ios::in);
    RARE_ASSERT(ok);
    std::string content;
    ifs >> content;
    RARE_LOG_DEBUG(g_logger) << content;
    ifs.close();

    ok = rare::FSUtil::OpenForRead(ifs, root + "/no_such.txt", std::ios::in);
    RARE_ASSERT(!ok);

    // 3. ListAllFile
    std::ofstream f1, f2;
    RARE_ASSERT(rare::FSUtil::OpenForWrite(f1, root + "/scan/1.yml", std::ios::out));
    RARE_ASSERT(rare::FSUtil::OpenForWrite(f2, root + "/scan/sub/2.txt", std::ios::out));
    f1.close();
    f2.close();

    std::vector<std::string> files;
    rare::FSUtil::ListAllFile(files, root + "/scan", ".yml");
    RARE_ASSERT(files.size() == 1);
    files.clear();
    rare::FSUtil::ListAllFile(files, root + "/scan", "");
    RARE_ASSERT(files.size() == 2);
    files.clear();
    rare::FSUtil::ListAllFile(files, root + "/no_dir", ".yml");
    RARE_ASSERT(files.empty());

    // 4. Mv
    ok = rare::FSUtil::Mv(root + "/auto/data.txt", root + "/auto/moved.txt");
    RARE_ASSERT(ok && !fs::exists(root + "/auto/data.txt") && fs::exists(root + "/auto/moved.txt"));
    ok = rare::FSUtil::Mv(root + "/auto/moved.txt", root + "/scan/1.yml");// 覆盖目标
    RARE_ASSERT(ok);
    ok = rare::FSUtil::Mv(root + "/no_src.txt", root + "/x.txt");// 源不存在 -> false
    RARE_ASSERT(!ok);

    // 5. Symlink & Realpath
    ok = rare::FSUtil::Symlink(root + "/scan/1.yml", root + "/link.yml");
    RARE_ASSERT(ok && fs::is_symlink(root + "/link.yml"));
    std::string r1, r2;
    RARE_ASSERT(rare::FSUtil::Realpath(root + "/scan/1.yml", r1));
    RARE_ASSERT(rare::FSUtil::Realpath(root + "/link.yml", r2) && r1 == r2);
    RARE_ASSERT(!rare::FSUtil::Realpath(root + "/no_such", r2));

    // 6. Unlink
    ok = rare::FSUtil::Unlink(root + "/link.yml", true);// 存在 -> true
    RARE_ASSERT(ok);
    ok = rare::FSUtil::Unlink(root + "/link.yml", false);// 不存在 + 幂等 -> true
    RARE_ASSERT(ok);
    ok = rare::FSUtil::Unlink(root + "/link.yml", true);// 不存在 + 严格 -> false
    RARE_ASSERT(!ok);

    // 7. Rm
    ok = rare::FSUtil::Rm(root + "/scan/1.yml");// 删单文件
    RARE_ASSERT(ok && !fs::exists(root + "/scan/1.yml"));
    ok = rare::FSUtil::Rm(root + "/scan");// 递归删非空目录
    RARE_ASSERT(ok && !fs::exists(root + "/scan"));
    ok = rare::FSUtil::Rm(root + "/no_such");// 删不存在路径 -> true
    RARE_ASSERT(ok);

    // 8. Dirname & Basename
    RARE_ASSERT(rare::FSUtil::Dirname("/home/gs/test.cc") == "/home/gs");
    RARE_ASSERT(rare::FSUtil::Basename("/home/gs/test.cc") == "test.cc");
    RARE_ASSERT(rare::FSUtil::Dirname("a.txt") == "." && rare::FSUtil::Basename("a.txt") == "a.txt");
    RARE_ASSERT(rare::FSUtil::Dirname("/a.txt") == "/" && rare::FSUtil::Basename("/a.txt") == "a.txt");

    // 9. IsRunningPidfile
    std::ofstream pfs;
    RARE_ASSERT(rare::FSUtil::OpenForWrite(pfs, root + "/self.pid", std::ios::out));
    pfs << getpid() << "\n";
    pfs.close();
    RARE_ASSERT(rare::FSUtil::IsRunningPidfile(root + "/self.pid"));// 当前进程存活 -> true
    RARE_ASSERT(!rare::FSUtil::IsRunningPidfile(root + "/no.pid")); // 文件不存在 -> false
    RARE_ASSERT(rare::FSUtil::OpenForWrite(pfs, root + "/bad.pid", std::ios::out));
    pfs << "0\n";
    pfs.close();
    RARE_ASSERT(!rare::FSUtil::IsRunningPidfile(root + "/bad.pid"));// 非法 PID -> false

    // 清理沙箱
    RARE_ASSERT(rare::FSUtil::Rm(root));
    RARE_LOG_DEBUG(g_logger) << "test_fsutil success";
}

int main() {
    // test_assert();
    test_fsutil();
    return 0;
}
