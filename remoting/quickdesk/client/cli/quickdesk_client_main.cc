// Copyright 2025 The Chromium Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include <iostream>
#include <memory>

#include "base/at_exit.h"
#include "base/command_line.h"
#include "base/functional/callback_helpers.h"
#include "base/logging.h"
#include "base/message_loop/message_pump_type.h"
#include "base/run_loop.h"
#include "base/task/single_thread_task_executor.h"
#include "base/task/thread_pool/thread_pool_instance.h"
#include "base/threading/thread.h"
#if BUILDFLAG(IS_LINUX)
#include "base/linux_util.h"
#endif
#include "mojo/core/embedder/embedder.h"
#include "mojo/core/embedder/scoped_ipc_support.h"
#include "net/base/network_change_notifier.h"
#include "remoting/base/logging.h"
#include "remoting/quickdesk/client/cli/logging_frame_consumer.h"
#include "remoting/quickdesk/client/common/quickdesk_client.h"
#include "services/network/public/cpp/shared_url_loader_factory.h"
#include "services/network/public/cpp/weak_wrapper_shared_url_loader_factory.h"

#define CLIENT_LOG LOG(INFO)

namespace {

void PrintUsage() {
  std::cerr << "QuickDesk Client - Native Chromium Remoting Client\n\n"
            << "Usage:\n"
            << "  quickdesk_client_main.exe --device-id=<id> --access-code=<code> [options]\n\n"
            << "Required Arguments:\n"
            << "  --device-id=<id>         7-character device ID (e.g., test123)\n"
            << "  --access-code=<code>     5-character access code (e.g., 12345)\n\n"
            << "Optional Arguments:\n"
            << "  --server-url=<url>       Signaling server URL\n"
            << "                           (default: ws://localhost:8000)\n"
            << "  --v=<level>              Logging verbosity level (0-3)\n"
            << "  --vmodule=<module>=<level>\n"
            << "                           Per-module verbose level\n\n"
            << "Example:\n"
            << "  quickdesk_client_main.exe --device-id=abc1234 --access-code=56789\n"
            << std::endl;
}

}  // namespace

int main(int argc, char** argv) {
  base::AtExitManager exit_manager;

  // Initialize CommandLine first
  base::CommandLine::Init(argc, argv);
  auto* command_line = base::CommandLine::ForCurrentProcess();

  // Parse command line arguments
  std::string device_id = command_line->GetSwitchValueASCII("device-id");
  std::string access_code = command_line->GetSwitchValueASCII("access-code");
  std::string server_url = command_line->GetSwitchValueASCII("server-url");
  
  if (server_url.empty()) {
    server_url = "ws://localhost:8000";
  }

  // Validate required arguments
  if (device_id.empty() || access_code.empty()) {
    PrintUsage();
    return 1;
  }

  // QuickDesk: No length validation for device_id and access_code
  // Host uses: access_code = device_id + host_secret
  // So access_code can be longer than 5 characters

  // Initialize logging
  remoting::InitHostLogging();

#if BUILDFLAG(IS_LINUX)
  // Required on Linux to avoid DCHECK failures
  base::GetLinuxDistro();
#endif

  CLIENT_LOG << "========================================";
  CLIENT_LOG << "QuickDesk Client Starting";
  CLIENT_LOG << "========================================";
  CLIENT_LOG << "Device ID: " << device_id;
  CLIENT_LOG << "Server URL: " << server_url;

  base::ThreadPoolInstance::CreateAndStartWithDefaultParams("QuickDeskClient");

  mojo::core::Init();

  base::Thread ipc_thread("IPC thread");
  ipc_thread.StartWithOptions(
      base::Thread::Options(base::MessagePumpType::IO, 0));

  mojo::core::ScopedIPCSupport ipc_support(
      ipc_thread.task_runner(),
      mojo::core::ScopedIPCSupport::ShutdownPolicy::CLEAN);

  // Create task executor BEFORE NetworkChangeNotifier
  base::SingleThreadTaskExecutor io_task_executor(base::MessagePumpType::IO);

  std::unique_ptr<net::NetworkChangeNotifier> network_change_notifier(
      net::NetworkChangeNotifier::CreateIfNeeded());

  base::RunLoop run_loop;

  remoting::LoggingFrameConsumer frame_consumer;

  remoting::QuickDeskClient quickdesk_client(
      run_loop.QuitClosure(), &frame_consumer,
      base::MakeRefCounted<network::WeakWrapperSharedURLLoaderFactory>(
          nullptr));

  // Quit handler for Ctrl+C
  base::SingleThreadTaskRunner::GetCurrentDefault()->PostDelayedTask(
      FROM_HERE,
      base::BindOnce(&remoting::QuickDeskClient::StopSession,
                     quickdesk_client.GetWeakPtr()),
      base::Seconds(300));  // Auto-quit after 5 minutes

  CLIENT_LOG << "Starting QuickDesk client session...";
  quickdesk_client.StartSession(device_id, access_code, server_url);

  run_loop.Run();

  CLIENT_LOG << "========================================";
  CLIENT_LOG << "QuickDesk Client Stopped";
  CLIENT_LOG << "========================================";

  return 0;
}
