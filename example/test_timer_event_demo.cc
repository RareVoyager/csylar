#include <sys/socket.h>
#include <unistd.h>

#include <cerrno>
#include <cstdio>

#include "iomanager.h"
#include "logger.h"

static auto g_logger = RARE_LOG_ROOT();

bool test_event_apis() {
    int fds[2];
    if (::socketpair(AF_UNIX, SOCK_STREAM | SOCK_NONBLOCK, 0, fds) != 0) {
        std::perror("socketpair");
        return false;
    }

    bool deleted_callback_ran = false;
    int cancelled_callbacks = 0;
    char received = '\0';
    bool registered = false;

    // 不创建工作线程，最后由 stop() 进入调度。
    rare::IOManager iom(1, true, "event_apis");

    do {
        // 1. delEvent：删除等待，不执行回调。
        if (iom.addEvent(fds[0], rare::IOManager::READ, [&]() {
                deleted_callback_ran = true;
                RARE_LOG_ERROR(g_logger) << "这个回调不应该执行";
            }) != 0)
            break;

        if (!iom.delEvent(fds[0], rare::IOManager::READ))
            break;

        // 2. cancelEvent：删除等待，并把回调加入任务队列。
        if (iom.addEvent(fds[0], rare::IOManager::READ, [&]() {
                ++cancelled_callbacks;
                RARE_LOG_INFO(g_logger) << "[1] cancelEvent：READ回调执行";
            }) != 0)
            break;

        if (!iom.cancelEvent(fds[0], rare::IOManager::READ))
            break;

        // 3. cancelAll：取消这个 fd 的全部等待，分别触发对应回调。
        // READ 和 WRITE 必须分别登记。
        if (iom.addEvent(fds[0], rare::IOManager::READ, [&]() {
                ++cancelled_callbacks;
                RARE_LOG_INFO(g_logger) << "[2] cancelAll：READ回调执行";
            }) != 0)
            break;

        if (iom.addEvent(fds[0], rare::IOManager::WRITE, [&]() {
                ++cancelled_callbacks;
                RARE_LOG_INFO(g_logger) << "[3] cancelAll：WRITE回调执行";
            }) != 0)
            break;

        if (!iom.cancelAll(fds[0]))
            break;

        // 4. 正常触发：登记 READ，再向 socket 对的另一端发送数据。
        if (iom.addEvent(fds[0], rare::IOManager::READ, [&]() {
                // 本例只发送一个字节，读取这一个字节即可。
                ssize_t n;
                do {
                    RARE_LOG_INFO(g_logger) << "还没收到数据";
                    n = ::recv(fds[0], &received, 1, MSG_DONTWAIT);
                } while (n < 0 && errno == EINTR);

                if (n != 1)
                    received = '\0';

                RARE_LOG_INFO(g_logger) << "[4] 正常READ回调：收到 " << received;
            }) != 0)
            break;

        ssize_t n;
        do {
            n = ::send(fds[1], "A", 1, MSG_NOSIGNAL);
        } while (n < 0 && errno == EINTR);

        if (n != 1)
            break;
        registered = true;
    } while (false);// 操作失败时统一跳到下面清理。

    if (!registered) {
        RARE_LOG_ERROR(g_logger) << "登记或发送失败";
        iom.cancelAll(fds[0]);// 避免留下未完成的等待。
    }

    RARE_LOG_INFO(g_logger) << "[0] 登记结束，进入调度";
    iom.stop();// 此时才开始执行前面入队的回调、处理正常就绪事件。

    ::close(fds[0]);
    ::close(fds[1]);

    return registered && !deleted_callback_ran && cancelled_callbacks == 3 && received == 'A';
}

int main() {
    bool ok = test_event_apis();
    RARE_LOG_INFO(g_logger) << (ok ? "检查通过" : "检查失败");
    return ok ? 0 : 1;
}