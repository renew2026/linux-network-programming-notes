
#pragma once

#include "new_epoll.h"
#include "new_connect.h"
#include "EventNotifier.h"
#include "ReactorTask.h"

#include <unordered_map>
#include <memory>
#include <queue>
#include <mutex>
#include <cstdint>
#include <iostream>
#include <sys/epoll.h>
#include <cerrno>
#include <atomic>

using namespace std;

class SubReactor
{
private:
    size_t reactor_id;
    Epoll epoll;

    EventNotifier notifier;

    unordered_map<int, unique_ptr<Connection>> clients;

    unordered_map<uint64_t, int> token_to_fd;

    queue<ReactorTask> tasks;
    mutex task_mtx;
    vector<SubReactor *> peers;

    atomic<bool> running = false;
    bool accepting_tasks = false;

    static constexpr int MAX_EVENTS = 128;
    static constexpr int MAX_PENDING = 4 * 1024 * 1024;

public:
    explicit SubReactor(size_t id) : reactor_id(id) {};

    SubReactor(const SubReactor &) = delete;
    SubReactor &operator=(const SubReactor &) = delete;

    bool addTask(int client_fd, uint64_t token)
    {
        {
            lock_guard<mutex> lock(task_mtx);
            if (!accepting_tasks)
            {
                return false;
            }

            tasks.push({ReactorTask::Type::NEW_CONNECTION, client_fd, token});
        }
        notifier.notify();
        return true;
    }

    bool tryPopTask(ReactorTask &task)
    {
        lock_guard<mutex> lock(task_mtx);

        if (tasks.empty())
            return false;

        task = move(tasks.front());
        tasks.pop();

        return true;
    }

    bool addConnection(int client_fd, uint64_t token)
    {
        auto conn = make_unique<Connection>(client_fd, token);

        if (!epoll.add(client_fd, EPOLLIN | EPOLLET | EPOLLRDHUP, token))
        {
            perror("add connection failed");
            close(client_fd);
            return false;
        }

        clients[client_fd] = move(conn);
        token_to_fd[token] = client_fd;

        return true;
    }

    void clearpendingtasks()
    {
        ReactorTask task;

        while (tryPopTask(task))
        {
            if (task.type == ReactorTask::Type::NEW_CONNECTION)
                close(task.client_fd);
        }
    }

    void handleNotifier()
    {
        uint64_t value = 0;

        NotifyStatus status = notifier.consume(value);

        if (status == NotifyStatus::ERROR)
        {
            disable_accepttask();
            return;
        }

        ReactorTask task;

        while (tryPopTask(task))
        {
            if (task.type == ReactorTask::Type::NEW_CONNECTION)
            {
                if (!addConnection(task.client_fd, task.token))
                {
                    continue;
                }
            }
            else if (task.type == ReactorTask::Type::NEW_MESSAGE)
            {
                handleNewMessage(task);
            }
        }
    }

    bool updateInterest(Connection &client)
    {
        uint32_t events = EPOLLET;

        if (!client.isPeerEof())
        {
            events |= EPOLLIN | EPOLLRDHUP;
        }

        if (client.outputBytes() > 0)
        {
            events |= EPOLLOUT;
        }

        return epoll.modify(client.getFd(), events, client.getToken());
    };

    void removeClient(int fd)
    {
        auto it = clients.find(fd);

        if (it == clients.end())
            return;

        uint64_t token = it->second->getToken();
        epoll.remove(fd);
        token_to_fd.erase(token);

        clients.erase(it);
        close(fd);
    }

    void handleClientEvent(uint64_t token, uint32_t events)
    {
        auto it1 = token_to_fd.find(token);
        if (it1 == token_to_fd.end())
        {
            return;
        }
        int fd = it1->second;
        auto it = clients.find(fd);
        if (it == clients.end())
        {
            return;
        }
        auto &c = *it->second;

        if (events & EPOLLERR)
        {
            int error = 0;
            socklen_t len = sizeof(error);

            if (getsockopt(fd, SOL_SOCKET, SO_ERROR, &error, &len) == -1)
                perror("getsockopt");
            else
                cerr << "客户端发生错误,fd = " << fd << " error = " << error << endl;
            removeClient(fd);
            return;
        }

        if (events & (EPOLLIN | EPOLLRDHUP | EPOLLHUP))
        {
            IOStatus status = c.handleRead();

            if (status == IOStatus::ERROR)
            {
                removeClient(fd);
                return;
            }

            // 即使对端关闭了连接，也先处理已经收到的数据
            vector<string> messages;

            if (!c.extractMessages(messages))
            {
                c.markClosed();
            }
            else
            {
                handleMessages(token, messages);
            }
            if (c.isPeerEof() && c.inputBytes() > 0)
            {
                c.markClosed();
            }
        }

        if (events & EPOLLOUT)
        {
            IOStatus status = c.handleWrite();

            if (status == IOStatus::ERROR)
            {
                removeClient(fd);
                return;
            }
        }

        if (c.shouldClose())
        {
            removeClient(fd);
            return;
        }

        if (!updateInterest(c))
        {
            removeClient(fd);
            return;
        }
    };

    void handleMessages(uint64_t token, const vector<string> &messages)
    {
        for (const auto &msg : messages)
        {
            cout << "客户端 " << token << " 发送消息：" << msg << endl;
            ReactorTask task;
            task.type = ReactorTask::Type::NEW_MESSAGE;
            task.sender_token = token;
            task.message = msg;

            handleNewMessage(task);

            for (auto *peer : peers)
            {
                if (!peer->addMessageTask(token, msg))
                {
                    cerr << "消息投递失败,目标SubReactor为: " << peer->reactor_id << endl;
                }
                // cout << reactor_id << "->" << peer->reactor_id << endl;
            }
        }
    };

    void disable_accepttask()
    {
        lock_guard<mutex> lock(task_mtx);
        accepting_tasks = false;
    }

    void clearclient()
    {
        while (!clients.empty())
        {
            int fd = clients.begin()->first;
            removeClient(fd);
        }
    }

    string encodeMessage(const string &msg)
    {
        uint32_t len = htonl(static_cast<uint32_t>(msg.size()));

        string packet(sizeof(len), '\0');

        memcpy(packet.data(), &len, sizeof(len));

        packet += msg;

        return packet;
    }

    void handleNewMessage(const ReactorTask &task)
    {
        vector<int> to_close;
        string str = encodeMessage(task.message);

        for (auto it = clients.begin(); it != clients.end(); it++)
        {
            int fd = it->first;
            auto &client = *it->second;

            if (client.getToken() == task.sender_token)
            {
                continue;
            }

            if (client.outputBytes() + str.size() > MAX_PENDING)
            {
                to_close.emplace_back(fd);
                continue;
            }

            client.appendOutput(str);

            if (!updateInterest(client))
            {
                to_close.emplace_back(fd);
            }
        }
        for (int fd : to_close)
        {
            removeClient(fd);
        }
    }

    bool addMessageTask(uint64_t sender_token, const string &message)
    {
        {
            lock_guard<mutex> lock(task_mtx);
            if (!accepting_tasks)
                return false;

            ReactorTask task;
            task.type = ReactorTask::Type::NEW_MESSAGE;
            task.sender_token = sender_token;
            task.message = message;
            tasks.push(move(task));
        }

        notifier.notify();
        return true;
    }

    void setPeers(const vector<SubReactor *> &others)
    {
        peers = others;
    }

    bool isAvailable()
    {
        lock_guard<mutex> lock(task_mtx);
        return accepting_tasks && running.load();
    }

public:
    bool start()
    {
        int efd = notifier.getFd();

        if (!epoll.add(efd, EPOLLIN, 0))
        {
            perror("epoll add failed");
            return false;
        }
        {
            lock_guard<mutex> lock(task_mtx);
            accepting_tasks = true;
        }
        running.store(true);
        return true;
    }

    void eventloop()
    {
        try
        {
            epoll_event events[MAX_EVENTS];

            while (running.load())
            {
                int n = epoll.wait(events, MAX_EVENTS, -1);
                if (n < 0)
                {
                    if (errno == EINTR)
                    {
                        continue;
                    }
                    running = false;
                    perror("sub epoll wait failed");
                    break;
                }
                for (int i = 0; i < n; i++)
                {
                    if (!running.load())
                        break;

                    uint64_t token = events[i].data.u64;
                    uint32_t revents = events[i].events;

                    if (token == 0)
                    {
                        handleNotifier();
                    }
                    else
                    {
                        handleClientEvent(token, revents);
                    }
                }
            }
        }
        catch (const exception &e)
        {
            {
                lock_guard<mutex> lk(task_mtx);
                accepting_tasks = false;
            }
            cerr << "Subreactor exception: " << e.what() << endl;
        }
        catch (...)
        {
            {
                lock_guard<mutex> lk(task_mtx);
                accepting_tasks = false;
            }

            cerr << "Unknown SubReactor exception\n";
        }
        clearpendingtasks();
        clearclient();
    }

    void stop()
    {
        {
            lock_guard<mutex> lock(task_mtx);
            accepting_tasks = false;
        }
        running.store(false);
        if (!notifier.notify())
        {
            cerr << "failed to wake up SubReactor" << endl;
        }
    }
};