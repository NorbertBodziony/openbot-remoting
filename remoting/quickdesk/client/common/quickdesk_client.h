// Copyright 2025 The Chromium Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef REMOTING_QUICKDESK_CLIENT_COMMON_QUICKDESK_CLIENT_H_
#define REMOTING_QUICKDESK_CLIENT_COMMON_QUICKDESK_CLIENT_H_

#include <memory>
#include <string>
#include <string_view>

#include "base/functional/callback.h"
#include "base/memory/scoped_refptr.h"
#include "base/memory/weak_ptr.h"
#include "base/observer_list.h"
#include "remoting/base/http_status.h"
#include "remoting/base/oauth_token_info.h"
#include "remoting/protocol/client_stub.h"
#include "remoting/protocol/connection_to_host.h"
#include "remoting/signaling/signal_strategy.h"

namespace network {
class SharedURLLoaderFactory;
}

namespace remoting {

class ClientStatusObserver;
class QuickDeskNetworkService;

namespace protocol {
class ConnectionToHost;
class FrameConsumer;
class SessionManager;
class VideoRenderer;
}  // namespace protocol

// A simple, native QuickDesk client implementation.
class QuickDeskClient : public SignalStrategy::Listener,
                        public protocol::ConnectionToHost::HostEventCallback,
                        public protocol::ClientStub {
 public:
  QuickDeskClient(
      base::OnceClosure quit_closure,
      protocol::FrameConsumer* frame_consumer,
      scoped_refptr<network::SharedURLLoaderFactory> url_loader_factory);

  QuickDeskClient(const QuickDeskClient&) = delete;
  QuickDeskClient& operator=(const QuickDeskClient&) = delete;

  ~QuickDeskClient() override;

  // Start a QuickDesk session with the specified host.
  // device_id: 7-character host device ID
  // access_code: 5-character access code
  // server_url: WebSocket signaling server URL (default: ws://localhost:8000)
  void StartSession(const std::string& device_id,
                    const std::string& access_code,
                    const std::string& server_url = "ws://localhost:8000");

  void StopSession();

  void AddObserver(ClientStatusObserver* observer);
  void RemoveObserver(ClientStatusObserver* observer);

  base::WeakPtr<QuickDeskClient> GetWeakPtr();

 private:
  // ClientStub implementation.
  void SetCapabilities(const protocol::Capabilities& capabilities) override;
  void SetPairingResponse(
      const protocol::PairingResponse& pairing_response) override;
  void DeliverHostMessage(const protocol::ExtensionMessage& message) override;
  void SetVideoLayout(const protocol::VideoLayout& layout) override;
  void SetTransportInfo(const protocol::TransportInfo& transport_info) override;
  void SetActiveDisplay(const protocol::ActiveDisplay& active_display) override;
  void InjectClipboardEvent(const protocol::ClipboardEvent& event) override;
  void SetCursorShape(const protocol::CursorShapeInfo& cursor_shape) override;
  void SetKeyboardLayout(const protocol::KeyboardLayout& layout) override;

  // ConnectionToHost::HostEventCallback implementation.
  void OnConnectionState(protocol::ConnectionToHost::State state,
                         protocol::ErrorCode error) override;
  void OnConnectionReady(bool ready) override;
  void OnRouteChanged(const std::string& channel_name,
                      const protocol::TransportRoute& route) override;

  // SignalStrategy::StatusObserver interface.
  void OnSignalStrategyStateChange(SignalStrategy::State state) override;
  bool OnSignalStrategyIncomingStanza(
      const jingle_xmpp::XmlElement* stanza) override;

  void StartConnection();
  void RunQuitClosure();

  std::string host_id_;
  std::string host_secret_;
  base::OnceClosure quit_closure_;
  base::ObserverList<ClientStatusObserver> observers_;

  // Network service for WebSocket connections (must outlive signal_strategy_)
  std::unique_ptr<QuickDeskNetworkService> network_service_;
  std::unique_ptr<SignalStrategy> signal_strategy_;

  // |frame_consumer_| must outlive |video_renderer_|.
  const raw_ptr<protocol::FrameConsumer> frame_consumer_;

  // Session related members.
  std::unique_ptr<protocol::ConnectionToHost> connection_;
  std::unique_ptr<protocol::SessionManager> session_manager_;
  std::unique_ptr<protocol::VideoRenderer> video_renderer_;

  // Used to make service requests.
  scoped_refptr<network::SharedURLLoaderFactory> url_loader_factory_;

  base::WeakPtrFactory<QuickDeskClient> weak_factory_{this};
};

}  // namespace remoting

#endif  // REMOTING_QUICKDESK_CLIENT_COMMON_QUICKDESK_CLIENT_H_
