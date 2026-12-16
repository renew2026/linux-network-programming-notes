#pragma once

#include <cstdint>
#include <string>
#include <queue>
#include <mutex>
#include <utility>

// 业务完成结果
struct Completion
{
    uint64_t token = 0;
    std::string message;
    bool success = true;
};

class CompletionQueue
{
private:
    std::queue<Completion> tasks;
    std::mutex mtx;

public:
    void push(Completion completion)
    {
        std::lock_guard<std::mutex> lk(mtx);
        tasks.push(std::move(completion));
    };

    bool tryPop(Completion &completion)
    {

        std::lock_guard<std::mutex> lk(mtx);
        if (tasks.empty())
            return false;
        completion = std::move(tasks.front());
        tasks.pop();
        return true;
    };
};