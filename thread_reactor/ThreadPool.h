#pragma once

#include <iostream>
#include <vector>
#include <queue>
#include <thread>
#include <mutex>
#include <condition_variable>
#include <functional>
#include <stdexcept>
#include <memory>
#include <type_traits>
#include <future>

class ThreadPool
{
private:
    std::vector<std::thread> workers;

    // 任务队列
    std::queue<std::function<void()>> tasks;

    std::mutex mtx;
    std::condition_variable cv;

    bool stop = false;

public:
    explicit ThreadPool(int n)
    {
        for (int i = 1; i <= n; i++)
        {
            workers.emplace_back([this]()
                                 {
                while(true){
                    std::function<void()>task;
                    {
                        std::unique_lock<std::mutex>lk(mtx);

                        cv.wait(lk,[this](){
                            return stop || !tasks.empty();
                        });

                        if(stop && tasks.empty())return;
                        task = std::move(tasks.front());

                        tasks.pop();
                    }

                    task();
                } });
        }
    }

    // 禁止拷贝
    ThreadPool(const ThreadPool &) = delete;
    ThreadPool &operator=(const ThreadPool &) = delete;

    // 禁止移动
    ThreadPool(ThreadPool &&) = delete;
    ThreadPool &operator=(ThreadPool &&) = delete;

    // 提交任务
    template <class F, class... Args>
    auto submit(F &&func, Args &&...args)
        -> std::future<std::invoke_result_t<F &&, std::decay_t<Args>...>>
    {
        using R = std::invoke_result_t<F &&, std::decay_t<Args>...>;

        auto task = std::make_shared<std::packaged_task<R()>>([f = std::forward<F>(func),
                                                               ... a = std::forward<Args>(args)]() mutable -> R
                                                              { return std::invoke(std::move(f), std::move(a)...); });

        std::future<R> fut = task->get_future();
        std::function<void()> wrapper = [task]()
        { (*task)(); };
        {
            std::unique_lock<std::mutex> lk(mtx);
            if (stop)
            {
                throw std::runtime_error("submit() on a stopped ThreadPool");
            }
            tasks.emplace(std::move(wrapper));
        }
        cv.notify_one();
        return fut;
    }

    // 析构函数：停止线程池并回收线程
    ~ThreadPool()
    {
        {
            std::unique_lock<std::mutex> lk(mtx);

            stop = true;
        }
        cv.notify_all();
        for (int i = 0; i < workers.size(); i++)
        {
            workers[i].join();
        }
    }
};
