// Copyright 2026 The Chromium Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef REMOTING_QUICKDESK_SIGNALING_WEBRTC_JINGLE_CONVERTER_H_
#define REMOTING_QUICKDESK_SIGNALING_WEBRTC_JINGLE_CONVERTER_H_

#include <memory>
#include <string>

#include "base/values.h"

namespace jingle_xmpp {
class XmlElement;
}  // namespace jingle_xmpp

namespace remoting {

// Converts between WebRTC JSON signaling messages and Jingle XML format.
// This allows a web client using standard WebRTC APIs to communicate with
// Chromium's Jingle-based remoting protocol.
//
// Example:
//   WebRTC JSON: {"type":"offer","sdp":"v=0..."}
//   Jingle XML:  <iq><jingle action='session-initiate'>...</jingle></iq>
class WebRtcToJingleConverter {
 public:
  WebRtcToJingleConverter();
  ~WebRtcToJingleConverter();

  WebRtcToJingleConverter(const WebRtcToJingleConverter&) = delete;
  WebRtcToJingleConverter& operator=(const WebRtcToJingleConverter&) = delete;

  // Converts a WebRTC JSON message to Jingle XML IQ stanza.
  // Returns empty string if conversion fails.
  std::string ConvertToJingle(const std::string& webrtc_json);

  // Converts a Jingle XML IQ stanza to WebRTC JSON message.
  // Returns empty string if conversion fails.
  std::string ConvertFromJingle(const std::string& jingle_xml);

 private:
  // Parse WebRTC JSON message
  std::unique_ptr<base::Value> ParseWebRtcJson(const std::string& json);

  // Convert WebRTC offer/answer to Jingle session-initiate/accept
  std::unique_ptr<jingle_xmpp::XmlElement> ConvertOfferToJingle(
      const base::Value::Dict& webrtc_message);
  
  std::unique_ptr<jingle_xmpp::XmlElement> ConvertAnswerToJingle(
      const base::Value::Dict& webrtc_message);

  // Convert WebRTC ICE candidate to Jingle transport-info
  std::unique_ptr<jingle_xmpp::XmlElement> ConvertIceCandidateToJingle(
      const base::Value::Dict& webrtc_message);

  // Convert Jingle session-initiate (offer) to WebRTC JSON
  std::string ConvertJingleOfferToWebRtc(const jingle_xmpp::XmlElement* jingle);

  // Convert Jingle session-accept to WebRTC answer
  std::string ConvertJingleAnswerToWebRtc(const jingle_xmpp::XmlElement* jingle);

  // Convert Jingle transport-info to WebRTC (can be SDP or ICE candidate)
  std::string ConvertJingleTransportInfoToWebRtc(const jingle_xmpp::XmlElement* jingle);

  // Convert Jingle transport-info to WebRTC ICE candidate
  std::string ConvertJingleIceCandidateToWebRtc(const jingle_xmpp::XmlElement* jingle);

  // Helper: Create base IQ stanza structure
  std::unique_ptr<jingle_xmpp::XmlElement> CreateBaseIqStanza();

  // Session ID for Jingle (generated on first offer)
  std::string session_id_;
  
  // Track if we're initiator or responder
  bool is_initiator_ = false;
};

}  // namespace remoting

#endif  // REMOTING_QUICKDESK_SIGNALING_WEBRTC_JINGLE_CONVERTER_H_
