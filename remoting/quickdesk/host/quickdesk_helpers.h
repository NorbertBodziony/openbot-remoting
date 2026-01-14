// Copyright 2021 The Chromium Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef REMOTING_HOST_QUICKDESK_QUICKDESK_HELPERS_H_
#define REMOTING_HOST_QUICKDESK_QUICKDESK_HELPERS_H_

#include <string>

namespace remoting {

enum class QuickDeskHostState;

// Provides a human readable name for a given QuickDeskHostState. This is used both
// for logging and in host state changed JSON messages.
std::string QuickDeskHostStateToString(QuickDeskHostState host_state);

}  // namespace remoting

#endif  // REMOTING_HOST_QUICKDESK_QUICKDESK_HELPERS_H_
