// SPDX-License-Identifier: MIT
#pragma once

namespace t1sdrplay {

struct Api;

/// The whole helper: opens the receiver, then obeys commands from standard input until it ends. `api` null: the installed one.
int RunServer(int argc, char** argv, const Api* api);

} // namespace t1sdrplay
