#include "hook.h"


namespace rare {
    static auto g_logger = RARE_ROOT_NAME("system");

    static thread_local bool t_enable_hook = false;

    static ConfigVar<int>::ptr g_tcp_connect_timeout =
            Config::Lookup("tcp.connect.timeout", 5000, "tcp connect timeout");

    // HOOK_FUN() 函数名列表 XX是真正展开的
#define HOOK_FUN(XX) \
    XX(sleep)        \
    XX(usleep)       \
    XX(nanosleep)    \
    XX(socket)       \
    XX(connect)      \
    XX(accept)       \
    XX(read)         \
    XX(readv)        \
    XX(recv)         \
    XX(recvfrom)     \
    XX(recvmsg)      \
    XX(write)        \
    XX(writev)       \
    XX(send)         \
    XX(sendto)       \
    XX(sendmsg)      \
    XX(close)        \
    XX(fcntl)        \
    XX(ioctl)        \
    XX(getsockopt)   \
    XX(setsockopt)

    void hook_init() {
        static bool is_inited = false;
        if (is_inited) {
            return;
        }
#define XX(name) name##_f = (name##_fun)dlsym(RTLD_NEXT, #name);
        // 宏展开如下
        // sleep_f = (sleep_fun)dlsym(RTLD_NEXT,"sleep");
        HOOK_FUN(XX);
#undef XX
    }

    // 连接超时事件
    static uint64_t s_connect_timeout = -1;
    struct _HookIniter {
        _HookIniter() {
            hook_init();
            s_connect_timeout = g_tcp_connect_timeout->getValue();
            // 添加监听，如果数值改变则直接修改
            g_tcp_connect_timeout->addListener([](const int& old_value, const int& new_value) {
                RARE_LOG_INFO(g_logger) << "tcp connect timeout changed from" << old_value << " to " << new_value;
                s_connect_timeout = new_value;
            });
        }
    };


    bool is_hook_enable() {
        return t_enable_hook;
    }

    void set_hook_enable(bool flag) {
        t_enable_hook = flag;
    }

    static _HookIniter s_hook_initer;

    struct timer_info {
        int cancleled = 0;
    };


    /*
     * 	fd 			 	文件描述符
     * 	fun				原始函数
     *	hook_fun_name	hook的函数名称
     *	event			事件
     *	timeout_so		超时时间类型
     *	args			可变参数
     * 	例如：return do_io(fd, read_f, "read", sylar::IOManager::READ, SO_RCVTIMEO, buf, count);
     */
    template<typename OriginFun, typename... Args>
    static ssize_t do_io(int fd, OriginFun fun, const char* hook_fun_name, uint32_t event, int timeout_so,
                         Args&&... args) {
        if (!rare::is_hook_enable()) {
            return fun(fd, std::forward<Args>(args)(...));
        }
    }

    extern "C" {
#define XX(name) name##_fun name##_f = nullptr;
    HOOK_FUN(XX);
#undef XX
    }
}// namespace rare