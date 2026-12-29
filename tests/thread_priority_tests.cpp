#include <catch2/catch_test_macros.hpp>

#include "hl2/audio/thread_priority.hpp"

#include <sys/resource.h>
#include <sys/syscall.h>
#include <unistd.h>

#include <thread>

TEST_CASE("A thread that is granted a higher priority has it", "[priority]") {
    std::thread([] {
        if (!t1_raise_thread_priority(-6)) return;   // no RealtimeKit and no right to ask directly: nothing to check
        CHECK(getpriority(PRIO_PROCESS, static_cast<id_t>(syscall(SYS_gettid))) == -6);
    }).join();
}
