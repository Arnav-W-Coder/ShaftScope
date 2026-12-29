#pragma once
#include <atomic>
#include "spectrum.hpp"
#include <condition_variable>
#include <csignal>
#include <iostream>
#include <mutex>
#include <random>

// Fixed capacity. Never splice a discontinuity into a spectrum.
template<size_t N>
class Ring {
    std::array<Sample,N> slots{};
    size_t head=0, count=0;
    bool closed=false;
    std::mutex lock;
    std::condition_variable ready;
public:
    bool push(Sample s) {
        std::lock_guard guard(lock);
        if (closed) return false;
        if (count==N) throw std::runtime_error("Analysis fell behind acquisition");
        slots[(head+count++)%N]=s;
        if (count==1) ready.notify_one();
        return true;
    }
    bool pop(Sample& s) {
        std::unique_lock guard(lock);
        ready.wait(guard,[&]{return count || closed;});
        if (!count) return false;
        s=slots[head];
        head=(head+1)%N;
        --count;
        return true;
    }
    void close() {
        std::lock_guard guard(lock);
        closed=true;
        ready.notify_all();
    }
};

static_assert(std::atomic<bool>::is_always_lock_free);
inline std::atomic<bool> stopping=false;
inline void finish(int) { stopping=1; }

inline void emit(const std::vector<Sample>& frame, double hz, uint64_t end) {
    auto p=analyze(frame);
    auto peak=std::max_element(p.begin()+3,p.end())-p.begin();
    std::cout << end << ',' << band(p,200,200) << ',' << band(p,hz)
              << ',' << band(p,2*hz) << ',' << peak*spacing;
    // Maxima in 2 Hz buckets keep narrow peaks visible on a compact display.
    for (int i=0; i<200; ++i) {
        auto begin=p.begin()+static_cast<int>(std::ceil(2*i/spacing));
        auto last=p.begin()+static_cast<int>(std::ceil(2*(i+1)/spacing));
        std::cout << ',' << std::sqrt(*std::max_element(begin,last));
    }
    if (!(std::cout << std::endl)) throw std::runtime_error("Output closed");
}

inline void stream(std::string source, double hz, unsigned limit=0) {
    using namespace std::chrono;
    std::signal(SIGTERM,finish);
    std::signal(SIGINT,finish);
    std::signal(SIGPIPE,SIG_IGN);
    Ring<block*4> queue;
    std::exception_ptr failure;
    std::jthread producer([&] {
        try {
            auto send=[&](Sample s){return !stopping && queue.push(s);};
            if (source=="demo" || source=="fixture") {
                auto start=steady_clock::now();
                std::mt19937 gen(44);
                std::normal_distribution<double> noise(0,.004);
                for (uint64_t i=0; !limit || i<limit; ++i) {
                    if (source=="demo" && i%40==0)
                        std::this_thread::sleep_until(start+milliseconds(i*1000/rate));
                    double t=tau*i/rate;
                    bool fault=i/rate%36>=12 && i/rate%36<24;
                    if (!send({(fault?.32:.09)*sin(t*hz)+noise(gen),
                               .03*sin(2*t*hz)+noise(gen),1+.04*sin(93*t)+noise(gen)})) break;
                    if (source=="fixture" && i%1024==0)
                        std::this_thread::sleep_for(milliseconds(5));
                }
            } else acquire(source.c_str(),send);
        } catch (...) { failure=std::current_exception(); }
        queue.close();
    });
    try {
        std::vector<Sample> frame;
        frame.reserve(block);
        Sample s;
        uint64_t end=0;
        while (queue.pop(s)) {
            ++end;
            frame.push_back(s);
            if (frame.size()==block) {
                emit(frame,hz,end);
                frame.erase(frame.begin(),frame.begin()+block/2);
            }
        }
    } catch (...) {
        queue.close();
        throw;
    }
    producer.join();
    if (failure) std::rethrow_exception(failure);
}
