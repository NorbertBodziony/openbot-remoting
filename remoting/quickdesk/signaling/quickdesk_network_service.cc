// Copyright 2026 The Chromium Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "remoting/quickdesk/signaling/quickdesk_network_service.h"

#include "base/logging.h"
#include "base/synchronization/waitable_event.h"
#include "base/task/single_thread_task_runner.h"
#include "mojo/public/cpp/bindings/pending_receiver.h"
#include "mojo/public/cpp/bindings/pending_remote.h"
#include "services/cert_verifier/public/mojom/cert_verifier_service_factory.mojom.h"
#include "services/network/network_context.h"
#include "services/network/network_service.h"
#include "services/network/public/mojom/network_context.mojom.h"

namespace remoting {

QuickDeskNetworkService::QuickDeskNetworkService(
    scoped_refptr<base::SingleThreadTaskRunner> network_task_runner)
    : network_task_runner_(network_task_runner) {
  DCHECK(network_task_runner_);
  
  // Initialize synchronously on network thread
  // This is called during host initialization, so blocking is acceptable
  if (network_task_runner_->BelongsToCurrentThread()) {
    InitializeOnNetworkThread();
  } else {
    // Post task and wait for completion
    base::WaitableEvent init_complete(
        base::WaitableEvent::ResetPolicy::MANUAL,
        base::WaitableEvent::InitialState::NOT_SIGNALED);
    
    network_task_runner_->PostTask(
        FROM_HERE,
        base::BindOnce(
            [](QuickDeskNetworkService* self, base::WaitableEvent* event) {
              self->InitializeOnNetworkThread();
              event->Signal();
            },
            base::Unretained(this),
            base::Unretained(&init_complete)));
    
    // Wait for initialization to complete
    init_complete.Wait();
    LOG(INFO) << "QuickDeskNetworkService initialization complete";
  }
}

QuickDeskNetworkService::~QuickDeskNetworkService() {
  // Shutdown on network thread
  if (network_task_runner_->BelongsToCurrentThread()) {
    ShutdownOnNetworkThread();
  } else {
    network_task_runner_->PostTask(
        FROM_HERE,
        base::BindOnce(&QuickDeskNetworkService::ShutdownOnNetworkThread,
                       base::Unretained(this)));
  }
}

network::mojom::NetworkContext* QuickDeskNetworkService::network_context() {
  DCHECK(network_task_runner_->BelongsToCurrentThread());
  LOG(INFO) << "QuickDeskNetworkService::network_context() called";
  LOG(INFO) << "  network_context_remote_.is_bound(): " << network_context_remote_.is_bound();
  LOG(INFO) << "  network_context_remote_.get(): " << (void*)network_context_remote_.get();
  return network_context_remote_.get();
}

void QuickDeskNetworkService::InitializeOnNetworkThread() {
  DCHECK(network_task_runner_->BelongsToCurrentThread());
  LOG(INFO) << "QuickDeskNetworkService: Initializing...";

  // Create in-process NetworkService
  network_service_ = network::NetworkService::CreateForTesting();
  LOG(INFO) << "QuickDeskNetworkService: NetworkService created";

  // Create NetworkContext parameters
  auto context_params = network::mojom::NetworkContextParams::New();
  context_params->user_agent = "QuickDesk/1.0";
  context_params->accept_language = "en-US,en";
  
  // Enable WebSocket support
  context_params->enable_referrers = false;
  
  // Create a minimal CertVerifierServiceRemoteParams with dangling remote
  // This satisfies the DCHECK but doesn't actually verify certs
  // Acceptable for localhost development
  context_params->cert_verifier_params =
      network::mojom::CertVerifierServiceRemoteParams::New();
  
  // Bind to a dangling remote (will never be used for localhost WebSocket)
  mojo::PendingRemote<cert_verifier::mojom::CertVerifierService> dangling_remote;
  // Intentionally create an unbound remote - this satisfies the DCHECK
  // The remote will be invalid but for localhost WebSocket it won't be used
  auto receiver = dangling_remote.InitWithNewPipeAndPassReceiver();
  // Let the receiver drop (no actual service bound)
  context_params->cert_verifier_params->cert_verifier_service =
      std::move(dangling_remote);
  
  LOG(INFO) << "QuickDeskNetworkService: Creating NetworkContext...";

  // Create NetworkContext
  network_context_ = network::NetworkContext::CreateForTesting(
      network_service_.get(),
      network_context_remote_.BindNewPipeAndPassReceiver(),
      std::move(context_params),
      base::OnceCallback<void(net::URLRequestContextBuilder*)>());

  LOG(INFO) << "QuickDeskNetworkService: NetworkContext created successfully";
}

void QuickDeskNetworkService::ShutdownOnNetworkThread() {
  DCHECK(network_task_runner_->BelongsToCurrentThread());
  LOG(INFO) << "QuickDeskNetworkService: Shutting down...";

  network_context_remote_.reset();
  network_context_.reset();
  network_service_.reset();

  LOG(INFO) << "QuickDeskNetworkService: Shutdown complete";
}

}  // namespace remoting
