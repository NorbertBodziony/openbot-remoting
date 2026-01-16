// Copyright 2025 The Chromium Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "remoting/quickdesk/client/common/quickdesk_client.h"

#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <utility>

#include "base/functional/callback.h"
#include "base/location.h"
#include "base/logging.h"
#include "base/memory/scoped_refptr.h"
#include "base/notimplemented.h"
#include "base/task/sequenced_task_runner.h"
#include "base/time/time.h"
#include "base/uuid.h"
#include "components/webrtc/thread_wrapper.h"
#include "remoting/base/oauth_token_info.h"
#include "remoting/quickdesk/client/common/client_status_observer.h"
#include "remoting/quickdesk/client/common/frame_consumer_wrapper.h"
#include "remoting/quickdesk/client/common/logging.h"
#include "remoting/quickdesk/signaling/quickdesk_network_service.h"
#include "remoting/quickdesk/signaling/quickdesk_signal_strategy.h"
#include "remoting/proto/control.pb.h"
#include "remoting/protocol/chromium_port_allocator_factory.h"
#include "remoting/protocol/chromium_socket_factory.h"
#include "remoting/protocol/client_authentication_config.h"
#include "remoting/protocol/connection_to_host.h"
#include "remoting/protocol/errors.h"
#include "remoting/protocol/host_stub.h"
#include "remoting/protocol/ice_config_fetcher_default.h"
#include "remoting/protocol/jingle_session.h"
#include "remoting/protocol/jingle_session_manager.h"
#include "remoting/protocol/negotiating_client_authenticator.h"
#include "remoting/protocol/network_settings.h"
#include "remoting/protocol/session_config.h"
#include "remoting/protocol/transport.h"
#include "remoting/protocol/transport_context.h"
#include "remoting/protocol/webrtc_connection_to_host.h"
#include "remoting/signaling/signaling_address.h"
#include "remoting/signaling/signaling_id_util.h"
#include "services/network/public/cpp/shared_url_loader_factory.h"
#include "services/network/public/mojom/network_context.mojom.h"
#include "third_party/webrtc/api/video_codecs/sdp_video_format.h"

namespace remoting {

namespace {
constexpr std::int32_t kMinBitrateBps = 10485760;
}

QuickDeskClient::QuickDeskClient(
    base::OnceClosure quit_closure,
    protocol::FrameConsumer* frame_consumer,
    scoped_refptr<network::SharedURLLoaderFactory> url_loader_factory)
    : quit_closure_(std::move(quit_closure)),
      frame_consumer_(frame_consumer),
      url_loader_factory_(url_loader_factory) {
  CHECK(frame_consumer_);
}

QuickDeskClient::~QuickDeskClient() {
  if (signal_strategy_) {
    signal_strategy_->RemoveListener(this);
  }
  observers_.Notify(&ClientStatusObserver::OnClientDestroyed);
}

void QuickDeskClient::StartSession(const std::string& device_id,
                                  const std::string& access_code,
                                  const std::string& server_url) {
  CHECK(!session_manager_);
  // QuickDesk: No strict length validation
  // access_code can be the full combined secret (device_id + host_secret)
  
  host_id_ = device_id;
  // If access_code is already the full secret (device_id + host_secret), use it directly
  // Otherwise, it's just the host_secret part, so combine it
  if (access_code.length() > device_id.length() && 
      access_code.starts_with(device_id)) {
    // access_code is already the full secret
    host_secret_ = access_code;
  } else {
    // access_code is just the secret part, combine with device_id
    host_secret_ = device_id + access_code;
  }

  CLIENT_LOG << "Starting QuickDesk session";
  CLIENT_LOG << "  Host ID: " << host_id_;
  CLIENT_LOG << "  Host Secret: " << host_secret_;
  CLIENT_LOG << "  Server: " << server_url;
  
  // Create NetworkContext for WebSocket connections (keep it alive)
  auto network_task_runner = base::SingleThreadTaskRunner::GetCurrentDefault();
  network_service_ = std::make_unique<QuickDeskNetworkService>(network_task_runner);
  
  // Generate client ID
  std::string client_id = "client_" + base::Uuid::GenerateRandomV4().AsLowercaseString();
  CLIENT_LOG << "  Client ID: " << client_id;
  
  // Build WebSocket URL: ws://server/client/{device_id}/{short_access_code}
  // Extract short access code from full secret
  std::string short_access_code;
  if (host_secret_.length() > device_id.length() && 
      host_secret_.starts_with(device_id)) {
    // Extract the short part: host_secret = device_id + short_code
    short_access_code = host_secret_.substr(device_id.length());
  } else {
    short_access_code = host_secret_;
  }
  
  std::string ws_url = server_url + "/client/" + device_id + "/" + short_access_code;
  CLIENT_LOG << "  WebSocket URL: " << ws_url;
  
  // Create QuickDesk signal strategy
  signal_strategy_ = std::make_unique<QuickDeskSignalStrategy>(
      network_task_runner,
      network_service_->network_context(),
      ws_url,
      client_id,
      host_secret_);
  
  signal_strategy_->AddListener(this);
  signal_strategy_->Connect();
}

void QuickDeskClient::StartConnection() {
  CLIENT_LOG << "Creating transport context...";
  webrtc::ThreadWrapper::EnsureForCurrentMessageLoop();
  
  // QuickDesk: Create ICE config with custom TURN server
  protocol::IceConfig ice_config;
  ice_config.expiration_time = base::Time::Now() + base::Hours(24);
  
  // Add QuickDesk TURN server
  std::string turn_url = "turn:115.190.196.189:3478";
  std::string turn_username = "qfturn";
  std::string turn_password = "iunngalgag";
  
  if (ice_config.AddServer(turn_url, turn_username, turn_password)) {
    CLIENT_LOG << "✅ TURN server configured: " << turn_url;
  } else {
    CLIENT_LOG << "⚠️ Failed to add TURN server: " << turn_url;
  }
  
  // QuickDesk: Use simple ICE config without OAuth
  scoped_refptr<protocol::TransportContext> transport_context =
      new protocol::TransportContext(
          std::make_unique<protocol::ChromiumPortAllocatorFactory>(),
          webrtc::ThreadWrapper::current()->SocketServer(),
          nullptr,  // No ICE config fetcher for QuickDesk
          protocol::TransportRole::CLIENT);
  
  // Set the ICE config with TURN server
  if (!ice_config.is_null()) {
    transport_context->set_turn_ice_config(ice_config);
    CLIENT_LOG << "✅ ICE config applied to transport context";
  }
  
  // WebrtcVideoRendererAdapter only supports I420 so we request AV1-Profile0.
  transport_context->set_preferred_video_format(
      webrtc::SdpVideoFormat::AV1Profile0());

  CLIENT_LOG << "Creating session manager...";
  auto protocol_config = protocol::CandidateSessionConfig::CreateDefault();
  protocol_config->DisableAudioChannel();
  protocol_config->set_webrtc_supported(true);
  session_manager_ =
      std::make_unique<protocol::JingleSessionManager>(signal_strategy_.get());
  session_manager_->set_protocol_config(std::move(protocol_config));

  CLIENT_LOG << "Creating session...";
  // QuickDesk: Use full host signaling address with resource
  // Format: host_id@quickdesk.local/chromoting_ftl_quickdesk_host
  std::string host_signaling_id = host_id_ + "@quickdesk.local/chromoting_ftl_quickdesk_host";
  protocol::ClientAuthenticationConfig client_auth_config = {};
  client_auth_config.host_id = host_id_;
  client_auth_config.fetch_secret_callback = base::BindRepeating(
      [](const std::string& secret, bool pairing_supported,
         const protocol::SecretFetchedCallback& secret_fetched_callback) {
        secret_fetched_callback.Run(secret);
      },
      host_secret_);
  auto session = session_manager_->Connect(
      SignalingAddress(host_signaling_id),
      std::make_unique<protocol::NegotiatingClientAuthenticator>(
          signal_strategy_->GetLocalAddress().id(), host_signaling_id,
          std::move(client_auth_config)));

  CLIENT_LOG << "Creating video renderer...";
  video_renderer_ = std::make_unique<FrameConsumerWrapper>(frame_consumer_);

  CLIENT_LOG << "Establishing connection to host...";
  connection_ = std::make_unique<protocol::WebrtcConnectionToHost>();
  connection_->set_client_stub(this);
  connection_->set_clipboard_stub(this);
  connection_->set_video_renderer(video_renderer_.get());
  connection_->Connect(std::move(session), transport_context, this);
  protocol::NetworkSettings network_settings{
      protocol::NetworkSettings::NAT_TRAVERSAL_FULL};
  connection_->ApplyNetworkSettings(network_settings);
}

void QuickDeskClient::StopSession() {
  CLIENT_LOG << "Shutting down connection to host...";
  if (connection_) {
    connection_->Disconnect(ErrorCode::OK);
    connection_.reset();
  }
  if (signal_strategy_) {
    // Delay tearing down the signaling channel to increase the likelihood that
    // the host processes the connection state change.
    base::SequencedTaskRunner::GetCurrentDefault()->PostDelayedTask(
        FROM_HERE,
        base::BindOnce(&SignalStrategy::Disconnect,
                       base::Unretained(signal_strategy_.get())),
        base::Seconds(2));
  }
  return;
}

void QuickDeskClient::AddObserver(ClientStatusObserver* observer) {
  observers_.AddObserver(observer);
}

void QuickDeskClient::RemoveObserver(ClientStatusObserver* observer) {
  observers_.RemoveObserver(observer);
}

base::WeakPtr<QuickDeskClient> QuickDeskClient::GetWeakPtr() {
  return weak_factory_.GetWeakPtr();
}

void QuickDeskClient::SetCapabilities(
    const protocol::Capabilities& capabilities) {
  NOTIMPLEMENTED();
}

void QuickDeskClient::SetPairingResponse(
    const protocol::PairingResponse& pairing_response) {
  NOTIMPLEMENTED();
}

void QuickDeskClient::DeliverHostMessage(
    const protocol::ExtensionMessage& message) {
  NOTIMPLEMENTED();
}

void QuickDeskClient::SetVideoLayout(const protocol::VideoLayout& layout) {
  NOTIMPLEMENTED();
}

void QuickDeskClient::SetTransportInfo(
    const protocol::TransportInfo& transport_info) {
  NOTIMPLEMENTED();
}

void QuickDeskClient::SetActiveDisplay(
    const protocol::ActiveDisplay& active_display) {
  NOTIMPLEMENTED();
}

void QuickDeskClient::InjectClipboardEvent(
    const protocol::ClipboardEvent& event) {
  NOTIMPLEMENTED();
}

void QuickDeskClient::SetCursorShape(
    const protocol::CursorShapeInfo& cursor_shape) {
  NOTIMPLEMENTED();
}

void QuickDeskClient::SetKeyboardLayout(const protocol::KeyboardLayout& layout) {
  NOTIMPLEMENTED();
}

void QuickDeskClient::OnConnectionState(protocol::ConnectionToHost::State state,
                                       protocol::ErrorCode error) {
  CLIENT_LOG << "OnConnectionState change: "
             << protocol::ConnectionToHost::StateToString(state);
  if (state == protocol::ConnectionToHost::State::CONNECTED &&
      connection_->host_stub()) {
    protocol::PeerConnectionParameters peer_connection_params;
    peer_connection_params.set_preferred_min_bitrate_bps(kMinBitrateBps);
    connection_->host_stub()->ControlPeerConnection(peer_connection_params);
    observers_.Notify(&ClientStatusObserver::OnConnected);
  } else if (state == protocol::ConnectionToHost::State::CLOSED) {
    StopSession();
    observers_.Notify(&ClientStatusObserver::OnDisconnected);
  } else if (state == protocol::ConnectionToHost::State::FAILED) {
    StopSession();
    observers_.Notify(&ClientStatusObserver::OnConnectionFailed);
  }
}

void QuickDeskClient::OnConnectionReady(bool ready) {
  CLIENT_LOG << "QuickDeskClient::OnConnectionReady: " << ready;
}

void QuickDeskClient::OnRouteChanged(const std::string& channel_name,
                                    const protocol::TransportRoute& route) {
  CLIENT_LOG << "Using " << protocol::TransportRoute::GetTypeString(route.type)
             << " connection for " << channel_name << " channel";
}

void QuickDeskClient::OnSignalStrategyStateChange(SignalStrategy::State state) {
  switch (state) {
    case SignalStrategy::CONNECTING:
      CLIENT_LOG << "Signaling channel is being established.";
      break;
    case SignalStrategy::CONNECTED:
      CLIENT_LOG << "Signaling channel has been established for: "
                 << signal_strategy_->GetLocalAddress().id();
      StartConnection();
      break;
    case SignalStrategy::DISCONNECTED:
      auto error = signal_strategy_->GetError();
      auto error_code = ErrorCode::OK;
      if (error != SignalStrategy::Error::OK) {
        LOG(ERROR) << "Signaling channel has been closed due to error: "
                   << error;
        // TODO: joedow - Map error to error_code.
      } else {
        CLIENT_LOG << "Signaling channel has been closed.";
      }
      if (connection_) {
        connection_->Disconnect(error_code);
      }
      RunQuitClosure();
      break;
  }
}

bool QuickDeskClient::OnSignalStrategyIncomingStanza(
    const jingle_xmpp::XmlElement* stanza) {
  return false;
}

void QuickDeskClient::RunQuitClosure() {
  if (quit_closure_) {
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, std::move(quit_closure_));
  }
}

}  // namespace remoting
