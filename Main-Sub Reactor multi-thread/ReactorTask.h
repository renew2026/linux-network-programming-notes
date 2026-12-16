#pragma once

#include <cstdint>
#include <string>

struct ReactorTask
{
    enum class Type
    {
        NEW_CONNECTION,
        NEW_MESSAGE
    };

    Type type;
    int client_fd;
    uint64_t token = 0;

    uint64_t sender_token = 0;
    std::string message;
};