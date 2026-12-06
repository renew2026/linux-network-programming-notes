
#pragma once

#include <cstdint>
#include <unistd.h>
#include <sys/eventfd.h>
#include <cerrno>
#include <stdexcept>

class EventNotifier
{
private:
    int efd = -1;

public:
    // 创建 eventfd
    EventNotifier()
    {
        efd = eventfd(0, EFD_NONBLOCK | EFD_CLOEXEC);

        if (efd == -1)
        {
            throw std::runtime_error("eventfd creation failed");
        }
    }

    // 禁止拷贝
    EventNotifier(const EventNotifier &) = delete;
    EventNotifier &operator=(const EventNotifier &) = delete;

    // 析构
    ~EventNotifier()
    {
        if (efd != -1)
        {
            close(efd);
        }
    }

    // Worker 调用：发送通知
    bool notify()
    {
        u_int64_t value = 1;
        int n;
        do
        {

            n = write(efd, &value, sizeof(value));
        } while (n == -1 && errno == EINTR);
        if (n == sizeof(value))
            return true;
        if (n == -1 && errno == EAGAIN)
            return true;
        return false;
    }

    // Reactor 调用：读取通知
    bool consume(uint64_t &value)
    {
        ssize_t n;

        do
        {
            n = read(efd, &value, sizeof(value));
        } while (n == -1 && errno == EINTR);

        if (n == sizeof(value))
            return true;

        if (n == -1 && errno == EAGAIN)
            return false;

        return false;
    }

    // 获取 eventfd
    int getFd() const
    {
        return efd;
    }
};
