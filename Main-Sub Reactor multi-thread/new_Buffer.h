#pragma once

#include <string>
#include <cstddef>
#include <stdexcept>
#include <sys/socket.h>
#include <sys/epoll.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <fcntl.h>
#include <unistd.h>
#include <cerrno>

using namespace std;

class Buffer
{
private:
    string data;
    size_t read_pos = 0;

public:
    void append(const char *buf, int len)
    {
        data.append(buf, len);
    }

    void append(const string &msg)
    {
        data += msg;
    }

    size_t readableBytes() const
    {
        return data.size() - read_pos;
    }

    const char *peek() const
    {
        return &data[(int)read_pos];
    }

    void retrieve(size_t len)
    {
        if (len > readableBytes())
        {
            throw out_of_range("Buffer::retrieve out of range");
        }

        read_pos += len;

        if (read_pos == data.size())
        {
            compact();
        }
        else if (read_pos >= 4096 && read_pos >= data.size() / 2)
        {
            compact();
        }
        else if (read_pos >= 1024 * 1024)
        {
            compact();
        }
    }

    void clear()
    {
        data.clear();
        read_pos = 0;
    }

    void compact()
    {
        if (read_pos == 0)
            return;

        data.erase(0, read_pos);
        read_pos = 0;
    }
};