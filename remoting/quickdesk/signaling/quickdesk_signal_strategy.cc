// Copyright 2026 The Chromium Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "remoting/quickdesk/signaling/quickdesk_signal_strategy.h"

#include "base/functional/bind.h"
#include "base/json/json_reader.h"
#include "base/json/json_writer.h"
#include "base/logging.h"
#include "base/strings/string_number_conversions.h"
#include "base/task/single_thread_task_runner.h"
#include "base/values.h"
#include "mojo/public/cpp/system/data_pipe.h"
#include "mojo/public/cpp/system/simple_watcher.h"
#include "net/base/isolation_info.h"
#include "net/base/url_util.h"
#include "net/cookies/site_for_cookies.h"
#include "net/traffic_annotation/network_traffic_annotation.h"
#include "remoting/proto/ftl/v1/chromoting_message.pb.h"
#include "remoting/proto/ftl/v1/ftl_messages.pb.h"
#include "remoting/signaling/signaling_address.h"
#include "services/network/public/mojom/network_context.mojom.h"
#include "third_party/libjingle_xmpp/xmllite/xmlelement.h"
#include "url/gurl.h"
#include "url/origin.h"

namespace remoting {

namespace {

}  // namespace

QuickDeskSignalStrategy::QuickDeskSignalStrategy(
    scoped_refptr<base::SingleThreadTaskRunner> network_task_runner,
    network::mojom::NetworkContext* network_context,
    const std::string& signaling_server_url,
    const std::string& device_id,
    const std::string& access_code)
    : network_task_runner_(network_task_runner),
      network_context_(network_context),
      signaling_server_url_(signaling_server_url),
      device_id_(device_id),
      access_code_(access_code),
      converter_(std::make_unique<WebRtcToJingleConverter>()) {
  LOG(INFO) << "QuickDeskSignalStrategy created for device: " << device_id;
  
  // Create email-like address for Chromium Remoting compatibility
  // Format: device_id@quickdesk.local
  std::string email_address = device_id + "@quickdesk.local";
  local_address_ = SignalingAddress::CreateFtlSignalingAddress(
      email_address, /*registration_id=*/"quickdesk_host");
}

QuickDeskSignalStrategy::~QuickDeskSignalStrategy() {
  DCHECK(network_task_runner_->BelongsToCurrentThread());
  Disconnect();
}

void QuickDeskSignalStrategy::Connect() {
  DCHECK(network_task_runner_->BelongsToCurrentThread());
  LOG(INFO) << "QuickDeskSignalStrategy::Connect() called";
  LOG(INFO) << "Signaling server: " << signaling_server_url_;
  LOG(INFO) << "Device ID: " << device_id_;
  
  // Debug: Check network_context_ pointer
  LOG(INFO) << "network_context_ pointer: " << (void*)network_context_;

  if (state_ != DISCONNECTED) {
    LOG(WARNING) << "Already connecting or connected, state: " << state_;
    return;
  }

  // Check network context
  if (!network_context_) {
    LOG(ERROR) << "NetworkContext is null!";
    SetState(DISCONNECTED);
    error_ = NETWORK_ERROR;
    return;
  }

  LOG(INFO) << "Setting state to CONNECTING";
  SetState(CONNECTING);

  // Create WebSocket URL with access_code parameter
  GURL ws_url(signaling_server_url_ + "/signal/" + device_id_ + 
              "?access_code=" + access_code_);
  LOG(INFO) << "Connecting to WebSocket: " << ws_url.spec();

  // Prepare traffic annotation
  net::NetworkTrafficAnnotationTag traffic_annotation =
      net::DefineNetworkTrafficAnnotation("quickdesk_signaling", R"(
        semantics {
          sender: "QuickDesk"
          description:
            "WebSocket connection to QuickDesk signaling server for screen "
            "sharing session establishment"
          trigger: "User initiates screen sharing session"
          data: "WebRTC signaling data including SDP and ICE candidates"
          destination: OTHER
          destination_other: "QuickDesk signaling server"
        }
        policy {
          cookies_allowed: NO
          setting: "This feature cannot be disabled in settings"
        }
      )");

  // Create WebSocket connection through NetworkContext
  network_context_->CreateWebSocket(
      ws_url,
      /*requested_protocols=*/std::vector<std::string>(),
      net::SiteForCookies(),
      net::StorageAccessApiStatus::kNone,
      net::IsolationInfo(),
      /*additional_headers=*/std::vector<network::mojom::HttpHeaderPtr>(),
      network::mojom::kBrowserProcessId,
      url::Origin::Create(GURL(signaling_server_url_)),
      network::mojom::kWebSocketOptionNone,
      net::MutableNetworkTrafficAnnotationTag(traffic_annotation),
      handshake_receiver_.BindNewPipeAndPassRemote(),
      /*url_loader_network_observer=*/mojo::NullRemote(),
      /*auth_handler=*/mojo::NullRemote(),
      /*header_client=*/mojo::NullRemote(),
      /*throttling_profile_id=*/std::nullopt);

  LOG(INFO) << "WebSocket creation initiated";
}

void QuickDeskSignalStrategy::Disconnect() {
  DCHECK(network_task_runner_->BelongsToCurrentThread());
  
  if (state_ == DISCONNECTED) {
    return;
  }

  LOG(INFO) << "Disconnecting from signaling server";

  // TODO(quickdesk): Close WebSocket when implemented
  websocket_.reset();
  handshake_receiver_.reset();
  client_receiver_.reset();
  receive_stream_.reset();
  send_stream_.reset();
  receive_stream_watcher_.reset();

  SetState(DISCONNECTED);
}

SignalStrategy::State QuickDeskSignalStrategy::GetState() const {
  DCHECK(network_task_runner_->BelongsToCurrentThread());
  return state_;
}

SignalStrategy::Error QuickDeskSignalStrategy::GetError() const {
  DCHECK(network_task_runner_->BelongsToCurrentThread());
  return error_;
}

const SignalingAddress& QuickDeskSignalStrategy::GetLocalAddress() const {
  DCHECK(network_task_runner_->BelongsToCurrentThread());
  return local_address_;
}

void QuickDeskSignalStrategy::AddListener(Listener* listener) {
  DCHECK(network_task_runner_->BelongsToCurrentThread());
  listeners_.AddObserver(listener);
}

void QuickDeskSignalStrategy::RemoveListener(Listener* listener) {
  DCHECK(network_task_runner_->BelongsToCurrentThread());
  listeners_.RemoveObserver(listener);
}

bool QuickDeskSignalStrategy::SendStanza(
    std::unique_ptr<jingle_xmpp::XmlElement> stanza) {
  DCHECK(network_task_runner_->BelongsToCurrentThread());
  
  if (state_ != CONNECTED) {
    LOG(ERROR) << "Cannot send stanza: not connected";
    return false;
  }

  if (!websocket_ || !send_stream_) {
    LOG(ERROR) << "WebSocket or send stream not initialized";
    return false;
  }

  // Convert stanza to string
  std::string jingle_xml = stanza->Str();
  LOG(INFO) << "Host sending Jingle stanza: " << jingle_xml.substr(0, 200) << "...";

  // Convert Jingle XML to WebRTC JSON
  std::string webrtc_json = converter_->ConvertFromJingle(jingle_xml);
  
  if (webrtc_json.empty()) {
    LOG(ERROR) << "Failed to convert Jingle to WebRTC JSON";
    return false;
  }

  LOG(INFO) << "Converted to WebRTC JSON: " << webrtc_json.substr(0, 200) << "...";

  // Write to data pipe
  base::span<const uint8_t> data_span(
      reinterpret_cast<const uint8_t*>(webrtc_json.data()), 
      webrtc_json.size());
  size_t actually_written_bytes = 0;
  MojoResult result = send_stream_->WriteData(
      data_span,
      MOJO_WRITE_DATA_FLAG_NONE,
      actually_written_bytes);

  if (result != MOJO_RESULT_OK || actually_written_bytes != webrtc_json.size()) {
    LOG(ERROR) << "Failed to write to send stream: " << result;
    return false;
  }

  websocket_->SendMessage(network::mojom::WebSocketMessageType::TEXT,
                          webrtc_json.size());
  LOG(INFO) << "WebRTC JSON sent via SendStanza successfully";
  return true;
}

bool QuickDeskSignalStrategy::SendMessage(
    const SignalingAddress& destination_address,
    const ftl::ChromotingMessage& message) {
  DCHECK(network_task_runner_->BelongsToCurrentThread());

  if (state_ != CONNECTED) {
    LOG(ERROR) << "Cannot send message: not connected";
    return false;
  }

  if (!websocket_ || !send_stream_) {
    LOG(ERROR) << "WebSocket or send stream not initialized";
    return false;
  }

  // QuickDesk: Convert Jingle XML to WebRTC JSON before sending
  if (message.has_xmpp()) {
    std::string jingle_xml = message.xmpp().stanza();
    LOG(INFO) << "Host sending Jingle XML: " << jingle_xml.substr(0, 200) << "...";

    // Convert Jingle XML to WebRTC JSON
    std::string webrtc_json = converter_->ConvertFromJingle(jingle_xml);
    
    if (webrtc_json.empty()) {
      LOG(ERROR) << "Failed to convert Jingle to WebRTC JSON";
      return false;
    }

    LOG(INFO) << "Converted to WebRTC JSON: " << webrtc_json.substr(0, 200) << "...";

    // Write to data pipe using new Mojo API
    base::span<const uint8_t> data_span(
        reinterpret_cast<const uint8_t*>(webrtc_json.data()), 
        webrtc_json.size());
    size_t actually_written_bytes = 0;
    MojoResult result = send_stream_->WriteData(
        data_span,
        MOJO_WRITE_DATA_FLAG_NONE,
        actually_written_bytes);

    if (result != MOJO_RESULT_OK || actually_written_bytes != webrtc_json.size()) {
      LOG(ERROR) << "Failed to write to send stream: " << result;
      return false;
    }

    // Send via WebSocket
    websocket_->SendMessage(network::mojom::WebSocketMessageType::TEXT,
                            webrtc_json.size());

    LOG(INFO) << "WebRTC JSON sent successfully";
    return true;
  }

  LOG(WARNING) << "ChromotingMessage has no XMPP stanza to send";
  return false;
}

std::string QuickDeskSignalStrategy::GetNextId() {
  DCHECK(network_task_runner_->BelongsToCurrentThread());
  return base::NumberToString(++next_id_counter_);
}

// WebSocketHandshakeClient implementation

void QuickDeskSignalStrategy::OnOpeningHandshakeStarted(
    network::mojom::WebSocketHandshakeRequestPtr request) {
  LOG(INFO) << "WebSocket handshake started";
}

void QuickDeskSignalStrategy::OnFailure(const std::string& message,
                                        int net_error,
                                        int response_code) {
  LOG(ERROR) << "WebSocket handshake failed: " << message
             << ", net_error=" << net_error << ", response_code=" << response_code;
  OnWebSocketError(message);
}

void QuickDeskSignalStrategy::OnConnectionEstablished(
    mojo::PendingRemote<network::mojom::WebSocket> websocket,
    mojo::PendingReceiver<network::mojom::WebSocketClient> client_receiver,
    network::mojom::WebSocketHandshakeResponsePtr response,
    mojo::ScopedDataPipeConsumerHandle readable,
    mojo::ScopedDataPipeProducerHandle writable) {
  LOG(INFO) << "WebSocket connection established";
  
  websocket_.Bind(std::move(websocket));
  client_receiver_.Bind(std::move(client_receiver));
  receive_stream_ = std::move(readable);
  send_stream_ = std::move(writable);

  // Setup watcher for incoming data with correct callback signature
  receive_stream_watcher_ = std::make_unique<mojo::SimpleWatcher>(
      FROM_HERE, mojo::SimpleWatcher::ArmingPolicy::AUTOMATIC,
      network_task_runner_);
  receive_stream_watcher_->Watch(
      receive_stream_.get(),
      MOJO_HANDLE_SIGNAL_READABLE,
      base::BindRepeating(
          [](base::WeakPtr<QuickDeskSignalStrategy> self, MojoResult result) {
            if (self && result == MOJO_RESULT_OK) {
              self->ReadFromDataPipe();
            } else if (self && result != MOJO_RESULT_OK) {
              LOG(ERROR) << "Data pipe error: " << result;
            }
          },
          weak_factory_.GetWeakPtr()));

  OnWebSocketConnected();
}

// WebSocketClient implementation

void QuickDeskSignalStrategy::OnDataFrame(
    bool fin,
    network::mojom::WebSocketMessageType type,
    uint64_t data_length) {
  DCHECK(network_task_runner_->BelongsToCurrentThread());
  LOG(INFO) << "OnDataFrame called: fin=" << fin << ", type=" << static_cast<int>(type) 
            << ", length=" << data_length;
  
  // Handle first frame or continuation frames
  if (!waiting_for_continuation_) {
    // This is the first frame of a new message
    if (type == network::mojom::WebSocketMessageType::TEXT) {
      message_is_text_ = true;
    } else {
      LOG(WARNING) << "Received non-text WebSocket message";
      message_is_text_ = false;
    }
  } else {
    // Continuation frame (type should be CONTINUATION, but check for consistency)
    if (type != network::mojom::WebSocketMessageType::CONTINUATION) {
      LOG(WARNING) << "Expected continuation frame, got type=" << static_cast<int>(type);
    }
  }

  // Store expected frame length
  current_frame_length_ = data_length;
  
  // Read the frame data
  ReadFromDataPipe();
  
  // Check if this is the final frame
  if (fin) {
    // Message is complete, process it
    if (message_is_text_) {
      ProcessCompleteMessage();
    } else {
      LOG(WARNING) << "Discarding non-text message";
      pending_message_data_.clear();
    }
    waiting_for_continuation_ = false;
    message_is_text_ = false;
  } else {
    // More frames to come
    waiting_for_continuation_ = true;
  }
}

void QuickDeskSignalStrategy::OnDropChannel(bool was_clean,
                                             uint16_t code,
                                             const std::string& reason) {
  LOG(INFO) << "WebSocket dropped: was_clean=" << was_clean
            << ", code=" << code << ", reason=" << reason;
  OnWebSocketClosed();
}

void QuickDeskSignalStrategy::OnClosingHandshake() {
  LOG(INFO) << "WebSocket closing handshake";
}

// Private methods

void QuickDeskSignalStrategy::OnWebSocketConnected() {
  DCHECK(network_task_runner_->BelongsToCurrentThread());
  LOG(INFO) << "WebSocket connected successfully";
  
  // Start receiving messages
  if (websocket_) {
    LOG(INFO) << "Calling StartReceiving() to begin receiving messages";
    websocket_->StartReceiving();
  } else {
    LOG(ERROR) << "websocket_ is null, cannot start receiving!";
  }
  
  SetState(CONNECTED);
}

void QuickDeskSignalStrategy::OnWebSocketMessage(const std::string& message) {
  DCHECK(network_task_runner_->BelongsToCurrentThread());
  LOG(INFO) << "Received WebRTC message: " << message.substr(0, 100) << "...";

  // Convert WebRTC JSON to Jingle XML
  std::string jingle_xml = converter_->ConvertToJingle(message);
  
  if (jingle_xml.empty()) {
    LOG(ERROR) << "Failed to convert WebRTC message to Jingle";
    return;
  }

  LOG(INFO) << "Converted to Jingle XML: " << jingle_xml.substr(0, 200) << "...";

  // Parse XML element
  std::unique_ptr<jingle_xmpp::XmlElement> stanza(
      jingle_xmpp::XmlElement::ForStr(jingle_xml));
  
  if (!stanza) {
    LOG(ERROR) << "Failed to parse Jingle XML";
    return;
  }

  // Try XMPP-style listeners first (JingleSessionManager expects this)
  bool handled = false;
  for (auto& listener : listeners_) {
    if (listener.OnSignalStrategyIncomingStanza(stanza.get())) {
      LOG(INFO) << "Message handled by OnSignalStrategyIncomingStanza";
      handled = true;
      break;
    }
  }

  // If no one handled it via XMPP, try FTL style
  if (!handled) {
    ftl::ChromotingMessage chromoting_message;
    auto* xmpp_msg = chromoting_message.mutable_xmpp();
    xmpp_msg->set_stanza(jingle_xml);

    ftl::Id sender_id;
    sender_id.set_id("client@quickdesk.local");
    
    for (auto& listener : listeners_) {
      if (listener.OnSignalStrategyIncomingMessage(
              sender_id, "client_registration", chromoting_message)) {
        LOG(INFO) << "Message handled by OnSignalStrategyIncomingMessage";
        handled = true;
        break;
      }
    }
  }

  if (!handled) {
    LOG(WARNING) << "No listener handled the incoming message";
  }
}

void QuickDeskSignalStrategy::OnWebSocketError(const std::string& error) {
  DCHECK(network_task_runner_->BelongsToCurrentThread());
  LOG(ERROR) << "WebSocket error: " << error;
  error_ = NETWORK_ERROR;
  SetState(DISCONNECTED);
}

void QuickDeskSignalStrategy::OnWebSocketClosed() {
  DCHECK(network_task_runner_->BelongsToCurrentThread());
  LOG(INFO) << "WebSocket closed";
  SetState(DISCONNECTED);
}

void QuickDeskSignalStrategy::SetState(State state) {
  DCHECK(network_task_runner_->BelongsToCurrentThread());
  
  if (state_ == state) {
    return;
  }

  state_ = state;
  NotifyListeners(state);
}

void QuickDeskSignalStrategy::NotifyListeners(State state) {
  DCHECK(network_task_runner_->BelongsToCurrentThread());
  
  for (auto& listener : listeners_) {
    listener.OnSignalStrategyStateChange(state);
  }
}

void QuickDeskSignalStrategy::ReadFromDataPipe() {
  DCHECK(network_task_runner_->BelongsToCurrentThread());
  LOG(INFO) << "ReadFromDataPipe called, expecting " << current_frame_length_ << " bytes";
  
  if (!receive_stream_) {
    LOG(WARNING) << "receive_stream_ is null";
    return;
  }

  if (current_frame_length_ == 0) {
    LOG(WARNING) << "current_frame_length_ is 0, nothing to read";
    return;
  }

  size_t frame_start = pending_message_data_.size();
  
  // Read until we have the complete frame
  while (pending_message_data_.size() < frame_start + current_frame_length_) {
    base::span<const uint8_t> buffer;
    MojoResult result = receive_stream_->BeginReadData(MOJO_READ_DATA_FLAG_NONE, buffer);
    
    if (result == MOJO_RESULT_SHOULD_WAIT) {
      size_t current_size = pending_message_data_.size() - frame_start;
      LOG(INFO) << "Should wait for more data (have " << current_size
                << "/" << current_frame_length_ << " bytes for this frame)";
      return;
    }

    if (result != MOJO_RESULT_OK) {
      LOG(ERROR) << "Failed to read from data pipe: " << result;
      return;
    }

    if (buffer.empty()) {
      LOG(INFO) << "Buffer is empty";
      receive_stream_->EndReadData(0);
      return;
    }

    // Calculate how many bytes we still need for this frame
    size_t bytes_needed = current_frame_length_ - (pending_message_data_.size() - frame_start);
    size_t bytes_to_read = std::min(buffer.size(), bytes_needed);

    // Append to pending message buffer (only the bytes we need for this frame)
    pending_message_data_.insert(pending_message_data_.end(), 
                                 buffer.begin(),
                                 buffer.begin() + bytes_to_read);
    receive_stream_->EndReadData(bytes_to_read);
    
    size_t current_size = pending_message_data_.size() - frame_start;
    LOG(INFO) << "Read " << bytes_to_read << " bytes, frame progress: " 
              << current_size << "/" << current_frame_length_;
  }

  LOG(INFO) << "Frame complete, total message size: " << pending_message_data_.size();
  current_frame_length_ = 0;
}

void QuickDeskSignalStrategy::ProcessCompleteMessage() {
  DCHECK(network_task_runner_->BelongsToCurrentThread());
  
  std::string message(pending_message_data_.begin(),
                     pending_message_data_.end());
  pending_message_data_.clear();
  
  LOG(INFO) << "Complete message (" << message.size() << " bytes): " 
            << message.substr(0, std::min(size_t(200), message.size())) << "...";

  OnWebSocketMessage(message);
}

}  // namespace remoting
