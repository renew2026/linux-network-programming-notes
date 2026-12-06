
#pragma once

#include "new_clients.h"

#include <string>
#include <vector>
#include <cstdint>
#include <cstddef>

class Connection
{
private:
    Client client;

    bool closed = false;

public:
    Connection(int fd, uint64_t token) : client(fd, token) {};

    Connection(const Connection &) = delete;
    Connection &operator=(const Connection &) = delete;

    Connection(Connection &&) = delete;
    Connection &operator=(Connection &&) = delete;

    int getFd() const
    {
        return client.getFd();
    };
    uint64_t getToken() const
    {
        return client.getToken();
    };

    IOStatus handleRead()
    {
        return client.handleRead();
    };

    IOStatus handleWrite()
    {
        return client.handleWrite();
    };

    bool extractMessages(std::vector<std::string> &messages)
    {
        return client.extractMessages(messages);
    };

    void appendOutput(const std::string &msg)
    {
        client.appendOutput(msg);
    };

    size_t inputBytes() const
    {
        return client.inputBytes();
    };
    size_t outputBytes() const
    {
        return client.outputBytes();
    };

    bool isPeerEof() const
    {
        return client.isPeerEof();
    };

    bool shouldClose() const
    {
        return closed || client.shouldClose();
    }

    void markClosed()
    {
        closed = true;
    };

    bool isClosed() const
    {
        return closed;
    };
};
