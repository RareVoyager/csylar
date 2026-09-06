#include "thread/mutex.h"

#include "logger.h"
#include "thread/thread.h"
#include "util.h"

volatile static int count = 0;
rare::Mutex mutex;
void func1()
{
    RARE_LOG_INFO(RARE_LOG_ROOT()) << "name = " << rare::Thread::GetName() << std::endl
                                   << "this.name = " << rare::Thread::GetThis()->GetName() << std::endl
                                   << "id = " << rare::GetThreadId() << std::endl
                                   << "this.id = " << rare::Thread::GetThis()->getId();
    for (int i = 0; i < 1000000; i++)
    {
        rare::Mutex::Lock lock(&mutex);
        ++count;
    }
}

void func2()
{
}

int main()
{
    std::vector<rare::Thread::ptr> threads;
    for (int i = 0; i < 5; i++)
    {
        auto* thread = new rare::Thread(&func1, "name_" + std::to_string(i));
        threads.emplace_back(thread);
    }

    for (int i = 0; i < 5; i++)
    {
        threads[i]->join();
    }
    RARE_LOG_INFO(RARE_LOG_ROOT()) << "thread test end";
    RARE_LOG_INFO(RARE_LOG_ROOT()) << count;
    return 0;
}