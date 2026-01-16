// Copyright 2026 The Chromium Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "remoting/quickdesk/signaling/webrtc_jingle_converter.h"

#include "base/json/json_reader.h"
#include "base/json/json_writer.h"
#include "base/logging.h"
#include "base/strings/string_number_conversions.h"
#include "base/uuid.h"
#include "third_party/libjingle_xmpp/xmllite/qname.h"
#include "third_party/libjingle_xmpp/xmllite/xmlelement.h"

namespace remoting {

namespace {

// Jingle namespaces
const char kJingleNamespace[] = "urn:xmpp:jingle:1";
const char kEmptyNamespace[] = "";
const char kChromotingNamespace[] = "google:remoting";
const char kWebrtcTransportNamespace[] = 
    "google:remoting:webrtc";

// XMPP namespaces
const char kJabberClientNamespace[] = "jabber:client";

}  // namespace

WebRtcToJingleConverter::WebRtcToJingleConverter() = default;
WebRtcToJingleConverter::~WebRtcToJingleConverter() = default;

std::string WebRtcToJingleConverter::ConvertToJingle(
    const std::string& webrtc_json) {
  auto parsed = ParseWebRtcJson(webrtc_json);
  if (!parsed || !parsed->is_dict()) {
    LOG(ERROR) << "Failed to parse WebRTC JSON";
    return "";
  }

  const base::Value::Dict& msg_dict = parsed->GetDict();
  const std::string* type = msg_dict.FindString("type");
  
  if (!type) {
    LOG(ERROR) << "WebRTC message missing 'type' field";
    return "";
  }

  std::unique_ptr<jingle_xmpp::XmlElement> jingle_element;

  if (*type == "offer") {
    jingle_element = ConvertOfferToJingle(msg_dict);
    is_initiator_ = false;  // We receive offer, so we're responder
  } else if (*type == "answer") {
    jingle_element = ConvertAnswerToJingle(msg_dict);
  } else if (*type == "ice-candidate") {
    jingle_element = ConvertIceCandidateToJingle(msg_dict);
  } else {
    LOG(WARNING) << "Unknown WebRTC message type: " << *type;
    return "";
  }

  if (!jingle_element) {
    LOG(ERROR) << "Failed to convert WebRTC message to Jingle";
    return "";
  }

  return jingle_element->Str();
}

std::string WebRtcToJingleConverter::ConvertFromJingle(
    const std::string& jingle_xml) {
  // Parse Jingle XML
  std::unique_ptr<jingle_xmpp::XmlElement> stanza(
      jingle_xmpp::XmlElement::ForStr(jingle_xml));
  
  if (!stanza) {
    LOG(ERROR) << "Failed to parse Jingle XML";
    return "";
  }

  // Find <jingle> element
  const jingle_xmpp::XmlElement* jingle = 
      stanza->FirstNamed(jingle_xmpp::QName(kJingleNamespace, "jingle"));
  
  if (!jingle) {
    LOG(WARNING) << "No <jingle> element found, might be IQ response";
    return "";
  }

  std::string action = jingle->Attr(jingle_xmpp::QName(kEmptyNamespace, "action"));

  if (action == "session-initiate") {
    return ConvertJingleOfferToWebRtc(jingle);
  } else if (action == "session-accept") {
    return ConvertJingleAnswerToWebRtc(jingle);
  } else if (action == "transport-info") {
    // transport-info can contain either SDP or ICE candidates
    // Check if it has session-description (SDP)
    std::string result = ConvertJingleTransportInfoToWebRtc(jingle);
    if (!result.empty()) {
      return result;
    }
    // Fallback to ICE candidate parsing
    return ConvertJingleIceCandidateToWebRtc(jingle);
  }

  LOG(WARNING) << "Unhandled Jingle action: " << action;
  return "";
}

std::unique_ptr<base::Value> WebRtcToJingleConverter::ParseWebRtcJson(
    const std::string& json) {
  std::optional<base::Value> parsed = base::JSONReader::Read(json);
  if (!parsed) {
    LOG(ERROR) << "JSON parse failed for: " << json;
    return nullptr;
  }
  return std::make_unique<base::Value>(std::move(*parsed));
}

std::unique_ptr<jingle_xmpp::XmlElement> 
WebRtcToJingleConverter::ConvertOfferToJingle(
    const base::Value::Dict& webrtc_message) {
  const std::string* sdp = webrtc_message.FindString("sdp");
  if (!sdp) {
    LOG(ERROR) << "Offer missing SDP";
    return nullptr;
  }

  // Generate session ID if not exists
  if (session_id_.empty()) {
    session_id_ = base::Uuid::GenerateRandomV4().AsLowercaseString();
  }

  // Create IQ stanza
  auto iq = CreateBaseIqStanza();
  iq->SetAttr(jingle_xmpp::QName(kEmptyNamespace, "type"), "set");

  // Create Jingle element
  auto jingle = std::make_unique<jingle_xmpp::XmlElement>(
      jingle_xmpp::QName(kJingleNamespace, "jingle"));
  jingle->SetAttr(jingle_xmpp::QName(kEmptyNamespace, "action"), 
                  "session-initiate");
  jingle->SetAttr(jingle_xmpp::QName(kEmptyNamespace, "sid"), session_id_);
  jingle->SetAttr(jingle_xmpp::QName(kEmptyNamespace, "initiator"),
                  "client@quickdesk.local");

  // Create content element with Jingle namespace
  auto content = std::make_unique<jingle_xmpp::XmlElement>(
      jingle_xmpp::QName(kJingleNamespace, "content"));
  content->SetAttr(jingle_xmpp::QName(kEmptyNamespace, "name"), "chromoting");
  content->SetAttr(jingle_xmpp::QName(kEmptyNamespace, "creator"), "initiator");

  // Create description element (WebRTC protocol format)
  // For WebRTC, we don't specify channel configs - only authentication
  auto description = std::make_unique<jingle_xmpp::XmlElement>(
      jingle_xmpp::QName(kChromotingNamespace, "description"));
  
  // Add authentication element with supported methods
  // Use the correct Chromium authentication method strings:
  // - spake2_curve25519: SHARED_SECRET_SPAKE2_CURVE25519
  // - pair_spake2_curve25519: PAIRED_SPAKE2_CURVE25519
  auto authentication = std::make_unique<jingle_xmpp::XmlElement>(
      jingle_xmpp::QName(kChromotingNamespace, "authentication"));
  authentication->SetAttr(jingle_xmpp::QName(kEmptyNamespace, "supported-methods"),
                         "spake2_curve25519");
  description->AddElement(authentication.release());

  content->AddElement(description.release());

  // Create transport element with SDP
  auto transport = std::make_unique<jingle_xmpp::XmlElement>(
      jingle_xmpp::QName(kWebrtcTransportNamespace, "transport"));

  auto session_description = std::make_unique<jingle_xmpp::XmlElement>(
      jingle_xmpp::QName(kWebrtcTransportNamespace, "session-description"));
  session_description->SetAttr(jingle_xmpp::QName(kEmptyNamespace, "type"), 
                               "offer");
  session_description->SetBodyText(*sdp);

  transport->AddElement(session_description.release());
  content->AddElement(transport.release());

  jingle->AddElement(content.release());
  iq->AddElement(jingle.release());

  return iq;
}

std::unique_ptr<jingle_xmpp::XmlElement> 
WebRtcToJingleConverter::ConvertAnswerToJingle(
    const base::Value::Dict& webrtc_message) {
  // TODO: Implement answer conversion
  // For QuickDesk, the Host sends answer, so we may not need this
  LOG(WARNING) << "Answer conversion not yet implemented";
  return nullptr;
}

std::unique_ptr<jingle_xmpp::XmlElement> 
WebRtcToJingleConverter::ConvertIceCandidateToJingle(
    const base::Value::Dict& webrtc_message) {
  if (session_id_.empty()) {
    LOG(ERROR) << "Cannot send ICE candidate without session ID";
    return nullptr;
  }

  const base::Value::Dict* candidate_dict = 
      webrtc_message.FindDict("candidate");
  if (!candidate_dict) {
    LOG(ERROR) << "ICE candidate message missing 'candidate' field";
    return nullptr;
  }

  const std::string* candidate_str = candidate_dict->FindString("candidate");
  const std::string* sdp_mid = candidate_dict->FindString("sdpMid");
  
  if (!candidate_str || !sdp_mid) {
    LOG(ERROR) << "Invalid ICE candidate format";
    return nullptr;
  }

  // Create IQ stanza
  auto iq = CreateBaseIqStanza();
  iq->SetAttr(jingle_xmpp::QName(kEmptyNamespace, "type"), "set");

  // Create Jingle element
  auto jingle = std::make_unique<jingle_xmpp::XmlElement>(
      jingle_xmpp::QName(kJingleNamespace, "jingle"));
  jingle->SetAttr(jingle_xmpp::QName(kEmptyNamespace, "action"), 
                  "transport-info");
  jingle->SetAttr(jingle_xmpp::QName(kEmptyNamespace, "sid"), session_id_);

  // Create content element with Jingle namespace
  auto content = std::make_unique<jingle_xmpp::XmlElement>(
      jingle_xmpp::QName(kJingleNamespace, "content"));
  content->SetAttr(jingle_xmpp::QName(kEmptyNamespace, "name"), "chromoting");

  // Create transport element with candidate
  auto transport = std::make_unique<jingle_xmpp::XmlElement>(
      jingle_xmpp::QName(kWebrtcTransportNamespace, "transport"));

  auto candidate_element = std::make_unique<jingle_xmpp::XmlElement>(
      jingle_xmpp::QName(kWebrtcTransportNamespace, "candidate"));
  candidate_element->SetAttr(jingle_xmpp::QName(kEmptyNamespace, "candidate"),
                            *candidate_str);
  candidate_element->SetAttr(jingle_xmpp::QName(kEmptyNamespace, "sdpMid"),
                            *sdp_mid);

  transport->AddElement(candidate_element.release());
  content->AddElement(transport.release());
  jingle->AddElement(content.release());
  iq->AddElement(jingle.release());

  return iq;
}

std::unique_ptr<jingle_xmpp::XmlElement> 
WebRtcToJingleConverter::CreateBaseIqStanza() {
  auto iq = std::make_unique<jingle_xmpp::XmlElement>(
      jingle_xmpp::QName(kJabberClientNamespace, "iq"));
  
  iq->SetAttr(jingle_xmpp::QName(kEmptyNamespace, "to"),
              "host@quickdesk.local");
  iq->SetAttr(jingle_xmpp::QName(kEmptyNamespace, "from"),
              "client@quickdesk.local");
  
  // Generate unique ID for this stanza
  std::string stanza_id = base::Uuid::GenerateRandomV4().AsLowercaseString();
  iq->SetAttr(jingle_xmpp::QName(kEmptyNamespace, "id"), stanza_id);

  return iq;
}

std::string WebRtcToJingleConverter::ConvertJingleTransportInfoToWebRtc(
    const jingle_xmpp::XmlElement* jingle) {
  // transport-info can contain SDP answer in some cases
  // Check for <content><transport><session-description>
  
  const jingle_xmpp::XmlElement* content = 
      jingle->FirstNamed(jingle_xmpp::QName(kJingleNamespace, "content"));
  
  if (!content) {
    LOG(ERROR) << "No <content> in transport-info";
    return "";
  }
  
  // Try WebRTC transport namespace first
  const jingle_xmpp::XmlElement* transport = 
      content->FirstNamed(jingle_xmpp::QName(kWebrtcTransportNamespace, "transport"));
  
  if (!transport) {
    // Try google:remoting namespace
    transport = content->FirstNamed(jingle_xmpp::QName(kChromotingNamespace, "transport"));
  }
  
  if (!transport) {
    LOG(ERROR) << "No <transport> in transport-info";
    return "";
  }
  
  // Look for session-description
  const jingle_xmpp::XmlElement* session_desc = 
      transport->FirstNamed(jingle_xmpp::QName(kWebrtcTransportNamespace, "session-description"));
  
  if (!session_desc) {
    // Also try google:remoting namespace
    session_desc = transport->FirstNamed(jingle_xmpp::QName(kChromotingNamespace, "session-description"));
  }
  
  if (!session_desc) {
    // Not an error - transport-info might contain ICE candidates instead
    return "";
  }
  
  std::string sdp = session_desc->BodyText();
  std::string type = session_desc->Attr(jingle_xmpp::QName(kEmptyNamespace, "type"));
  
  if (sdp.empty()) {
    LOG(ERROR) << "Empty SDP in transport-info";
    return "";
  }
  
  // Create WebRTC JSON answer
  base::Value::Dict answer_dict;
  answer_dict.Set("type", type.empty() ? "answer" : type);
  answer_dict.Set("sdp", sdp);
  
  std::string json_str;
  base::JSONWriter::Write(answer_dict, &json_str);
  
  return json_str;
}

std::string WebRtcToJingleConverter::ConvertJingleOfferToWebRtc(
    const jingle_xmpp::XmlElement* jingle) {
  // Extract session ID
  std::string session_id = jingle->Attr(jingle_xmpp::QName(kEmptyNamespace, "sid"));
  if (session_id.empty()) {
    LOG(ERROR) << "No session ID in Jingle offer";
    return "";
  }
  
  // Store session ID for future use
  session_id_ = session_id;

  // Find <content> element
  const jingle_xmpp::XmlElement* content = 
      jingle->FirstNamed(jingle_xmpp::QName(kJingleNamespace, "content"));
  
  if (!content) {
    LOG(ERROR) << "No <content> in Jingle offer";
    return "";
  }

  // Find <transport> element
  const jingle_xmpp::XmlElement* transport = 
      content->FirstNamed(jingle_xmpp::QName(kWebrtcTransportNamespace, "transport"));
  
  if (!transport) {
    LOG(ERROR) << "No <transport> in Jingle offer";
    return "";
  }

  // Find <session-description> element
  const jingle_xmpp::XmlElement* session_desc = 
      transport->FirstNamed(jingle_xmpp::QName(kWebrtcTransportNamespace, "session-description"));
  
  if (!session_desc) {
    LOG(ERROR) << "No <session-description> in Jingle offer";
    return "";
  }

  std::string sdp_type = session_desc->Attr(jingle_xmpp::QName(kEmptyNamespace, "type"));
  std::string sdp = session_desc->BodyText();

  if (sdp.empty()) {
    LOG(ERROR) << "Empty SDP in Jingle offer";
    return "";
  }

  // Build WebRTC JSON
  base::Value::Dict webrtc_msg;
  webrtc_msg.Set("type", "offer");
  webrtc_msg.Set("sdp", sdp);
  webrtc_msg.Set("from", "client");  // Offer comes from client

  std::string json_output;
  base::JSONWriter::Write(webrtc_msg, &json_output);
  
  return json_output;
}

std::string WebRtcToJingleConverter::ConvertJingleAnswerToWebRtc(
    const jingle_xmpp::XmlElement* jingle) {
  // Find <content> element in Jingle namespace
  const jingle_xmpp::XmlElement* content = 
      jingle->FirstNamed(jingle_xmpp::QName(kJingleNamespace, "content"));
  
  if (!content) {
    LOG(ERROR) << "No <content> in Jingle answer";
    return "";
  }

  // Find <transport> element
  const jingle_xmpp::XmlElement* transport = 
      content->FirstNamed(jingle_xmpp::QName(kWebrtcTransportNamespace, "transport"));
  
  if (!transport) {
    // Try the google:remoting namespace
    transport = content->FirstNamed(jingle_xmpp::QName(kChromotingNamespace, "transport"));
    if (!transport) {
      LOG(ERROR) << "No <transport> found in Jingle answer";
      return "";
    }
  }

  // Find <session-description> element
  const jingle_xmpp::XmlElement* session_desc = 
      transport->FirstNamed(jingle_xmpp::QName(kWebrtcTransportNamespace, "session-description"));
  
  if (!session_desc) {
    LOG(ERROR) << "No <session-description> in Jingle answer";
    return "";
  }

  std::string sdp = session_desc->BodyText();
  std::string type = session_desc->Attr(jingle_xmpp::QName(kEmptyNamespace, "type"));

  if (sdp.empty()) {
    LOG(ERROR) << "Empty SDP in Jingle answer";
    return "";
  }

  // Create WebRTC JSON answer
  base::Value::Dict answer_dict;
  answer_dict.Set("type", type.empty() ? "answer" : type);
  answer_dict.Set("sdp", sdp);

  std::string json_str;
  base::JSONWriter::Write(answer_dict, &json_str);

  return json_str;
}

std::string WebRtcToJingleConverter::ConvertJingleIceCandidateToWebRtc(
    const jingle_xmpp::XmlElement* jingle) {
  // Find <content> element in Jingle namespace
  const jingle_xmpp::XmlElement* content = 
      jingle->FirstNamed(jingle_xmpp::QName(kJingleNamespace, "content"));
  
  if (!content) {
    LOG(ERROR) << "No <content> in Jingle transport-info";
    return "";
  }

  // Find <transport> element
  const jingle_xmpp::XmlElement* transport = 
      content->FirstNamed(jingle_xmpp::QName(kWebrtcTransportNamespace, "transport"));
  
  if (!transport) {
    LOG(ERROR) << "No <transport> in Jingle transport-info";
    return "";
  }

  // Find <candidate> element
  const jingle_xmpp::XmlElement* candidate_element = 
      transport->FirstNamed(jingle_xmpp::QName(kWebrtcTransportNamespace, "candidate"));
  
  if (!candidate_element) {
    LOG(ERROR) << "No <candidate> in Jingle transport-info";
    return "";
  }

  std::string candidate_str = candidate_element->Attr(
      jingle_xmpp::QName(kEmptyNamespace, "candidate"));
  std::string sdp_mid = candidate_element->Attr(
      jingle_xmpp::QName(kEmptyNamespace, "sdpMid"));

  if (candidate_str.empty() || sdp_mid.empty()) {
    LOG(ERROR) << "Missing candidate or sdpMid in Jingle transport-info";
    return "";
  }

  // Create WebRTC JSON ICE candidate
  base::Value::Dict candidate_dict;
  candidate_dict.Set("candidate", candidate_str);
  candidate_dict.Set("sdpMid", sdp_mid);
  candidate_dict.Set("sdpMLineIndex", 0);  // Default to 0

  base::Value::Dict ice_dict;
  ice_dict.Set("type", "ice-candidate");
  ice_dict.Set("candidate", std::move(candidate_dict));

  std::string json_str;
  base::JSONWriter::Write(ice_dict, &json_str);

  return json_str;
}

}  // namespace remoting
