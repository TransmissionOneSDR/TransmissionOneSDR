#pragma once

#include <atomic>
#include <random>

#include <QtGlobal>

// Test helper (2026-10-09): a TCP port that nothing in this test run has used before. The TCI tests each start a real server on
// loopback; reusing the same few ports back to back let a connection meant for one test's server land on a listener that a
// previous test was still tearing down, which made exactly one test fail now and then. Handing out fresh ports in turn from a
// random starting point removes the overlap.
// The connection waits in the TCI tests are 15 s, not 3 s: on this machine one loopback connection per test run takes about 7.5 s to
// establish (the pattern of dropped SYN packets being re-sent after 1, 3 and 7 s), at a random point, which made a different test fail
// every run. It is the machine's network stack, not the server; a real connection is not affected.
namespace hl2::tci::testing {

inline quint16 NextPort() {
    static std::atomic<unsigned> next{20000u + std::random_device{}() % 20000u};
    return static_cast<quint16>(next.fetch_add(1));
}

} // namespace hl2::tci::testing
