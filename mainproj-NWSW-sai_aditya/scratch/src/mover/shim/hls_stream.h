#ifndef SHIM_HLS_STREAM_H
#define SHIM_HLS_STREAM_H

#include <queue>
#include <stddef.h>

namespace hls {
template <class T>
class stream {
    std::queue<T> q;

public:
    void write(const T &v) { q.push(v); }
    T read()
    {
        T v = q.front();
        q.pop();
        return v;
    }
    bool empty() const { return q.empty(); }
    size_t size() const { return q.size(); }
};
}

#endif
