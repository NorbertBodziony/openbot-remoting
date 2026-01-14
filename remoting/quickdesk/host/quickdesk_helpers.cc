// Copyright 2021 The Chromium Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "remoting/quickdesk/host/quickdesk_helpers.h"

#include "base/json/json_reader.h"
#include "base/logging.h"
#include "base/notreached.h"
#include "base/values.h"
#include "remoting/base/name_value_map.h"
#include "remoting/quickdesk/host/quickdesk_constants.h"

namespace remoting {

namespace {

const NameMapElement<QuickDeskHostState> kQuickDeskHostStates[] = {
    {QuickDeskHostState::kDisconnected, kHostStateDisconnected},
    {QuickDeskHostState::kStarting, kHostStateStarting},
    {QuickDeskHostState::kRequestedAccessCode, kHostStateRequestedAccessCode},
    {QuickDeskHostState::kReceivedAccessCode, kHostStateReceivedAccessCode},
    {QuickDeskHostState::kConnecting, kHostStateConnecting},
    {QuickDeskHostState::kConnected, kHostStateConnected},
    {QuickDeskHostState::kError, kHostStateError},
    {QuickDeskHostState::kInvalidDomainError, kHostStateDomainError},
};

}

std::string QuickDeskHostStateToString(QuickDeskHostState host_state) {
  return ValueToName(kQuickDeskHostStates, host_state);
}

}  // namespace remoting
