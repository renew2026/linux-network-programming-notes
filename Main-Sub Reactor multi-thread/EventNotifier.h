#pragma once

#include <cstdint>
#include <unistd.h>
#include <sys/eventfd.h>
#include <cerrno>
#include <stdexcept>
enum class NotifyStatus
{
    SUCCESS,
    EMPTY,
    ERROR
};
class EventNotifier
{
private:
    int efd = -1;

public:
    EventNotifier()
    {
        efd = eventfd(0, EFD_NONBLOCK | EFD_CLOEXEC);

        if (efd == -1)
        {
            throw std::runtime_error("eventfd creation failed");
        }
    }

    EventNotifier(const EventNotifier &) = delete;
    EventNotifier &operator=(const EventNotifier &) = delete;

    ~EventNotifier()
    {
        if (efd != -1)
        {
            close(efd);
        }
    }

    // Worker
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

    // Reactor
    NotifyStatus consume(uint64_t &value)
    {
        ssize_t n;

        do
        {
            n = read(efd, &value, sizeof(value));
        } while (n == -1 && errno == EINTR);

        if (n == sizeof(value))
            return NotifyStatus::SUCCESS;

        if (n == -1 && errno == EAGAIN)
            return NotifyStatus::EMPTY;

        return NotifyStatus::ERROR;
    }

    int getFd() const
    {
        return efd;
    }
};
