// Copyright 2026 The Chromium Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef REMOTING_QUICKDESK_SIGNALING_QUICKDESK_SIGNAL_STRATEGY_H_
#define REMOTING_QUICKDESK_SIGNALING_QUICKDESK_SIGNAL_STRATEGY_H_

#include <memory>
#include <string>
#include <vector>

#include "base/memory/scoped_refptr.h"
#include "base/memory/weak_ptr.h"
#include "base/observer_list.h"
#include "mojo/public/cpp/bindings/receiver.h"
#include "mojo/public/cpp/bindings/remote.h"
#include "remoting/quickdesk/signaling/webrtc_jingle_converter.h"
#include "remoting/signaling/signal_strategy.h"
#include "remoting/signaling/signaling_address.h"
#include "services/network/public/mojom/network_context.mojom.h"
#include "services/network/public/mojom/websocket.mojom.h"

namespace base {
class SingleThreadTaskRunner;
}  // namespace base

namespace network {
class SharedURLLoaderFactory;
}  // namespace network

namespace remoting {

namespace ftl {
class ChromotingMessage;
class Id;
}  // namespace ftl

// SignalStrategy implementation for QuickDesk that uses WebSocket
// to connect to a custom signaling server instead of Google's FTL service.
class QuickDeskSignalStrategy : public SignalStrategy,
                                 public network::mojom::WebSocketHandshakeClient,
                                 public network::mojom::WebSocketClient {
 public:
  QuickDeskSignalStrategy(
      scoped_refptr<base::SingleThreadTaskRunner> network_task_runner,
      network::mojom::NetworkContext* network_context,
      const std::string& signaling_server_url,
      const std::string& device_id,
      const std::string& access_code);

  QuickDeskSignalStrategy(const QuickDeskSignalStrategy&) = delete;
  QuickDeskSignalStrategy& operator=(const QuickDeskSignalStrategy&) = delete;

  ~QuickDeskSignalStrategy() override;

  // SignalStrategy interface.
  void Connect() override;
  void Disconnect() override;
  State GetState() const override;
  Error GetError() const override;
  const SignalingAddress& GetLocalAddress() const override;
  void AddListener(Listener* listener) override;
  void RemoveListener(Listener* listener) override;
  bool SendStanza(std::unique_ptr<jingle_xmpp::XmlElement> stanza) override;
  bool SendMessage(const SignalingAddress& destination_address,
                   const ftl::ChromotingMessage& message) override;
  std::string GetNextId() override;

  // network::mojom::WebSocketHandshakeClient implementation.
  void OnOpeningHandshakeStarted(
      network::mojom::WebSocketHandshakeRequestPtr request) override;
  void OnFailure(const std::string& message,
                 int net_error,
                 int response_code) override;
  void OnConnectionEstablished(
      mojo::PendingRemote<network::mojom::WebSocket> websocket,
      mojo::PendingReceiver<network::mojom::WebSocketClient> client_receiver,
      network::mojom::WebSocketHandshakeResponsePtr response,
      mojo::ScopedDataPipeConsumerHandle readable,
      mojo::ScopedDataPipeProducerHandle writable) override;

  // network::mojom::WebSocketClient implementation.
  void OnDataFrame(bool fin,
                   network::mojom::WebSocketMessageType type,
                   uint64_t data_length) override;
  void OnDropChannel(bool was_clean,
                     uint16_t code,
                     const std::string& reason) override;
  void OnClosingHandshake() override;

 private:
  void OnWebSocketConnected();
  void OnWebSocketMessage(const std::string& message);
  void OnWebSocketError(const std::string& error);
  void OnWebSocketClosed();

  void SetState(State state);
  void NotifyListeners(State state);

  // Read message from data pipe
  void ReadFromDataPipe();
  
  // Process complete multi-frame message
  void ProcessCompleteMessage();

  scoped_refptr<base::SingleThreadTaskRunner> network_task_runner_;
  raw_ptr<network::mojom::NetworkContext> network_context_;
  std::string signaling_server_url_;
  std::string device_id_;
  std::string access_code_;

  State state_ = DISCONNECTED;
  Error error_ = OK;
  SignalingAddress local_address_;

  // WebSocket Mojo interfaces
  mojo::Remote<network::mojom::WebSocket> websocket_;
  mojo::Receiver<network::mojom::WebSocketHandshakeClient> handshake_receiver_{
      this};
  mojo::Receiver<network::mojom::WebSocketClient> client_receiver_{this};
  
  // Data pipes for receiving messages
  mojo::ScopedDataPipeConsumerHandle receive_stream_;
  mojo::ScopedDataPipeProducerHandle send_stream_;
  std::unique_ptr<mojo::SimpleWatcher> receive_stream_watcher_;
  
  // Buffer for incoming messages
  std::vector<char> pending_message_data_;
  uint64_t current_frame_length_ = 0;  // Expected length of current frame
  bool message_is_text_ = false;  // Whether current message is text
  bool waiting_for_continuation_ = false;  // Whether we're in a multi-frame message
  
  // WebRTC to Jingle converter
  std::unique_ptr<WebRtcToJingleConverter> converter_;
  
  base::ObserverList<Listener, true> listeners_;
  
  int next_id_counter_ = 0;

  base::WeakPtrFactory<QuickDeskSignalStrategy> weak_factory_{this};
};

}  // namespace remoting

#endif  // REMOTING_QUICKDESK_SIGNALING_QUICKDESK_SIGNAL_STRATEGY_H_
