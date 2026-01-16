// Copyright 2026 The Chromium Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef REMOTING_QUICKDESK_SIGNALING_QUICKDESK_NETWORK_SERVICE_H_
#define REMOTING_QUICKDESK_SIGNALING_QUICKDESK_NETWORK_SERVICE_H_

#include <memory>

#include "base/memory/raw_ptr.h"
#include "mojo/public/cpp/bindings/remote.h"
#include "services/network/public/mojom/network_context.mojom.h"

namespace base {
class SingleThreadTaskRunner;
}  // namespace base

namespace network {
class NetworkContext;
class NetworkService;
}  // namespace network

namespace remoting {

// QuickDeskNetworkService provides a lightweight in-process NetworkService
// and NetworkContext for QuickDesk to use WebSocket and other network features.
// This is needed because ChromotingHostContext uses the old URLRequestContext
// API which doesn't support WebSocket creation.
class QuickDeskNetworkService {
 public:
  explicit QuickDeskNetworkService(
      scoped_refptr<base::SingleThreadTaskRunner> network_task_runner);
  ~QuickDeskNetworkService();

  QuickDeskNetworkService(const QuickDeskNetworkService&) = delete;
  QuickDeskNetworkService& operator=(const QuickDeskNetworkService&) = delete;

  // Returns the NetworkContext that can be used to create WebSockets.
  // Must be called on the network thread.
  network::mojom::NetworkContext* network_context();

 private:
  void InitializeOnNetworkThread();
  void ShutdownOnNetworkThread();

  scoped_refptr<base::SingleThreadTaskRunner> network_task_runner_;

  // NetworkService instance (in-process)
  std::unique_ptr<network::NetworkService> network_service_;

  // Mojo remote to the NetworkContext
  mojo::Remote<network::mojom::NetworkContext> network_context_remote_;

  // Actual NetworkContext implementation
  std::unique_ptr<network::NetworkContext> network_context_;
};

}  // namespace remoting

#endif  // REMOTING_QUICKDESK_SIGNALING_QUICKDESK_NETWORK_SERVICE_H_
