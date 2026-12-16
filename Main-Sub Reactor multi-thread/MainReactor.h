#pragma once

#include "new_epoll.h"
#include "SubReactor.h"

#include <vector>
#include <memory>
#include <thread>
#include <cstdint>

class MainReactor
{
private:
    Epoll epoll;
    int listen_fd = -1;
    int port = 8080;
    static constexpr int MAX_EVENTS = 128;
    std::atomic<uint64_t> next_token = 2;

    EventNotifier notifier;

    std::vector<std::unique_ptr<SubReactor>> subreactors;
    std::vector<std::thread> threads;

    size_t next_index = 0;
    static constexpr uint64_t LISTEN_TOKEN = 1;

    std::atomic<bool> running = false;

public:
    MainReactor(int port, size_t reactor_count) : port(port)
    {
        for (size_t i = 1; i <= reactor_count; i++)
        {
            subreactors.push_back(std::make_unique<SubReactor>(i));
        }

        for (size_t i = 0; i < subreactors.size(); i++)
        {
            vector<SubReactor *> others;

            for (size_t j = 0; j < subreactors.size(); j++)
            {
                if (i == j)
                    continue;
                others.push_back(subreactors[j].get());
            }
            subreactors[i]->setPeers(others);
        }
    }

    bool createListenSocket()
    {
        listen_fd = socket(AF_INET, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);

        if (listen_fd == -1)
        {
            perror("socket");
            return false;
        }

        int opt = 1;
        if (setsockopt(listen_fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt)) == -1)
        {
            perror("setsockopt");
            close(listen_fd);
            listen_fd = -1;
            return false;
        }
        sockaddr_in addr{};
        addr.sin_family = AF_INET;
        addr.sin_port = htons(port);
        addr.sin_addr.s_addr = htonl(INADDR_ANY);

        if (bind(listen_fd, (sockaddr *)&addr, sizeof(addr)) == -1)
        {
            perror("bind");
            close(listen_fd);
            listen_fd = -1;
            return false;
        }

        if (listen(listen_fd, SOMAXCONN) == -1)
        {
            perror("listen");
            close(listen_fd);
            listen_fd = -1;
            return false;
        }
        return true;
    }

    bool startSubReactors()
    {
        for (size_t i = 0; i < subreactors.size(); i++)
        {
            bool ok = subreactors[i]->start();
            if (!ok)
            {
                perror("start subreactor failed");
                for (size_t j = 0; j < i; j++)
                {
                    subreactors[j]->stop();
                }
                return false;
            }
        }
        try
        {
            for (size_t i = 0; i < subreactors.size(); i++)
            {
                threads.emplace_back(&SubReactor::eventloop, subreactors[i].get());
            }
        }
        catch (const std::system_error &e)
        {
            std::cerr << "create thread failed: " << e.what() << std::endl;

            stopSubReactors();
            joinThreads();
            return false;
        }
        return true;
    }

    void dispatchConnection(int client_fd)
    {
        if (subreactors.empty())
        {
            close(client_fd);
            return;
        }
        size_t n = subreactors.size();
        uint64_t token = next_token;
        for (size_t i = 0; i < n; i++)
        {
            size_t index = (next_index + i) % n;
            if (subreactors[index]->addTask(client_fd, token))
            {
                next_token++;
                next_index = (index + 1) % n;
                return;
            }
        }
        close(client_fd);
    }

    void acceptConnections()
    {
        while (running.load())
        {
            int client_fd = accept4(listen_fd, nullptr, nullptr, SOCK_NONBLOCK | SOCK_CLOEXEC);
            if (client_fd == -1)
            {
                if (errno == EINTR)
                    continue;
                if (errno == EAGAIN || errno == EWOULDBLOCK)
                    break;
                perror("accept4");
                break;
            }
            dispatchConnection(client_fd);
        }
    }

    void stopSubReactors()
    {
        for (auto &sub : subreactors)
        {
            sub->stop();
        }
    }

    void joinThreads()
    {
        for (auto &thr : threads)
        {
            if (thr.joinable())
                thr.join();
        }
    }

    void shutdown()
    {
        stopSubReactors();
        joinThreads();

        if (listen_fd != -1)
        {
            close(listen_fd);
            listen_fd = -1;
        }
    }

public:
    bool start()
    {
        if (!createListenSocket())
        {
            return false;
        }
        if (!startSubReactors())
        {
            close(listen_fd);
            listen_fd = -1;
            return false;
        }
        if (!epoll.add(listen_fd, EPOLLIN, LISTEN_TOKEN))
        {
            stopSubReactors();
            joinThreads();

            close(listen_fd);
            listen_fd = -1;
            return false;
        }
        if (!epoll.add(notifier.getFd(), EPOLLIN, 0))
        {
            perror("epoll add notifier failed");
            stopSubReactors();
            joinThreads();

            close(listen_fd);
            listen_fd = -1;
            return false;
        }
        running.store(true);
        return true;
    }

    void eventloop()
    {
        epoll_event events[MAX_EVENTS];

        while (running.load())
        {
            int n = epoll.wait(events, MAX_EVENTS, -1);
            if (n < 0)
            {
                if (errno == EINTR)
                    continue;
                perror("main epoll wait failed");
                running.store(false);
                break;
            }

            for (int i = 0; i < n; i++)
            {
                uint64_t token = events[i].data.u64;
                uint32_t revents = events[i].events;

                if (!running.load())
                    break;

                if (token == LISTEN_TOKEN)
                {
                    if (revents & EPOLLIN)
                        acceptConnections();
                }
                else if (token == 0)
                {
                    uint64_t value = 0;
                    auto situation = notifier.consume(value);
                    if (situation == NotifyStatus::ERROR)
                    {
                        perror("main notifier consume failed");
                        running.store(false);
                    }
                }
            }
        }

        shutdown();
    }
    void stop()
    {
        running.store(false);
        notifier.notify();
    }
};