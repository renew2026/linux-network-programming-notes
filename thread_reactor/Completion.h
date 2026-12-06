#pragma once

#include "ThreadPool.h"
#include <cstdint>
#include <string>
#include <queue>
#include <mutex>
#include <utility>

// 业务完成结果
struct Completion
{
    uint64_t token;
    std::string message;
    bool success = true;
};

// 线程安全完成队列
class CompletionQueue
{
private:
    std::queue<Completion> tasks;
    std::mutex mtx;

public:
    // 放入完成结果
    void push(Completion completion)
    {
        std::lock_guard<std::mutex> lk(mtx);
        tasks.push(std::move(completion));
    };

    // 尝试取出完成结果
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