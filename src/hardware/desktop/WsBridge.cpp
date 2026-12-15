#include "WsBridge.h"

#include <cstdio>
#include <cstring>

#include "../../protocol/FrameCodec.h"
#include "../../protocol/Json.h"
#include "protocol_config.h"

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#pragma comment(lib, "ws2_32.lib")
using SockLen = int;
static int lastSockError() { return WSAGetLastError(); }
static bool wouldBlock(int e) { return e == WSAEWOULDBLOCK; }
static void closeSock(long long s) { closesocket(static_cast<SOCKET>(s)); }
static bool setNonBlocking(long long s) {
  u_long on = 1;
  return ioctlsocket(static_cast<SOCKET>(s), FIONBIO, &on) == 0;
}
#else
#include <arpa/inet.h>
#include <cerrno>
#include <fcntl.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <sys/socket.h>
#include <unistd.h>
using SockLen = socklen_t;
static int lastSockError() { return errno; }
static bool wouldBlock(int e) { return e == EWOULDBLOCK || e == EAGAIN; }
static void closeSock(long long s) { ::close(static_cast<int>(s)); }
static bool setNonBlocking(long long s) {
  int fl = fcntl(static_cast<int>(s), F_GETFL, 0);
  return fcntl(static_cast<int>(s), F_SETFL, fl | O_NONBLOCK) == 0;
}
#endif

namespace re {

namespace {

// ---- SHA-1 (RFC 3174), only for the WebSocket handshake ----
struct Sha1 {
  uint32_t h[5] = {0x67452301, 0xEFCDAB89, 0x98BADCFE, 0x10325476, 0xC3D2E1F0};
  uint8_t block[64] = {};
  size_t blockLen = 0;
  uint64_t total = 0;
  static uint32_t rol(uint32_t v, int n) { return (v << n) | (v >> (32 - n)); }
  void process() {
    uint32_t w[80];
    for (int i = 0; i < 16; ++i)
      w[i] = (uint32_t(block[i * 4]) << 24) | (uint32_t(block[i * 4 + 1]) << 16) | (uint32_t(block[i * 4 + 2]) << 8) |
             block[i * 4 + 3];
    for (int i = 16; i < 80; ++i) w[i] = rol(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
    uint32_t a = h[0], b = h[1], c = h[2], d = h[3], e = h[4];
    for (int i = 0; i < 80; ++i) {
      uint32_t f, k;
      if (i < 20) {
        f = (b & c) | (~b & d);
        k = 0x5A827999;
      } else if (i < 40) {
        f = b ^ c ^ d;
        k = 0x6ED9EBA1;
      } else if (i < 60) {
        f = (b & c) | (b & d) | (c & d);
        k = 0x8F1BBCDC;
      } else {
        f = b ^ c ^ d;
        k = 0xCA62C1D6;
      }
      uint32_t t = rol(a, 5) + f + e + k + w[i];
      e = d;
      d = c;
      c = rol(b, 30);
      b = a;
      a = t;
    }
    h[0] += a;
    h[1] += b;
    h[2] += c;
    h[3] += d;
    h[4] += e;
    blockLen = 0;
  }
  void update(const uint8_t* p, size_t n) {
    for (size_t i = 0; i < n; ++i) {
      block[blockLen++] = p[i];
      if (blockLen == 64) process();
    }
    total += n;
  }
  void final(uint8_t out[20]) {
    const uint64_t bits = total * 8;
    const uint8_t pad = 0x80;
    update(&pad, 1);
    const uint8_t zero = 0;
    while (blockLen != 56) update(&zero, 1);
    uint8_t len[8];
    for (int i = 0; i < 8; ++i) len[i] = static_cast<uint8_t>(bits >> (56 - 8 * i));
    update(len, 8);
    for (int i = 0; i < 5; ++i)
      for (int j = 0; j < 4; ++j) out[i * 4 + j] = static_cast<uint8_t>(h[i] >> (24 - 8 * j));
  }
};

void base64(const uint8_t* in, size_t n, char* out) {
  static const char* t = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  size_t o = 0;
  for (size_t i = 0; i < n; i += 3) {
    uint32_t v = uint32_t(in[i]) << 16;
    if (i + 1 < n) v |= uint32_t(in[i + 1]) << 8;
    if (i + 2 < n) v |= in[i + 2];
    out[o++] = t[(v >> 18) & 63];
    out[o++] = t[(v >> 12) & 63];
    out[o++] = i + 1 < n ? t[(v >> 6) & 63] : '=';
    out[o++] = i + 2 < n ? t[v & 63] : '=';
  }
  out[o] = '\0';
}

bool ieq(const char* a, const char* b, size_t n) {
  for (size_t i = 0; i < n; ++i) {
    char x = a[i], y = b[i];
    if (x >= 'A' && x <= 'Z') x = static_cast<char>(x - 'A' + 'a');
    if (y >= 'A' && y <= 'Z') y = static_cast<char>(y - 'A' + 'a');
    if (x != y) return false;
  }
  return true;
}

}  // namespace

WsBridge::~WsBridge() {
  if (client_ >= 0) closeSock(client_);
  if (listen_ >= 0) closeSock(listen_);
}

bool WsBridge::listen(uint16_t port) {
#ifdef _WIN32
  WSADATA wsa;
  if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) return false;
#endif
  long long s = static_cast<long long>(socket(AF_INET, SOCK_STREAM, IPPROTO_TCP));
  if (s < 0) return false;
  int yes = 1;
  setsockopt(static_cast<decltype(socket(0, 0, 0))>(s), SOL_SOCKET, SO_REUSEADDR, reinterpret_cast<const char*>(&yes),
             sizeof(yes));
  sockaddr_in addr{};
  addr.sin_family = AF_INET;
  addr.sin_port = htons(port);
  addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);  // never reachable from the network
  if (bind(static_cast<decltype(socket(0, 0, 0))>(s), reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0 ||
      ::listen(static_cast<decltype(socket(0, 0, 0))>(s), 2) != 0 || !setNonBlocking(s)) {
    closeSock(s);
    return false;
  }
  listen_ = s;
  port_ = port;
  return true;
}

void WsBridge::acceptClient() {
  sockaddr_in addr{};
  SockLen len = sizeof(addr);
  long long c = static_cast<long long>(
      accept(static_cast<decltype(socket(0, 0, 0))>(listen_), reinterpret_cast<sockaddr*>(&addr), &len));
#ifdef _WIN32
  if (c == static_cast<long long>(INVALID_SOCKET)) return;
#else
  if (c < 0) return;
#endif
  if (client_ >= 0) {  // one client at a time, like one connected phone
    static const char kBusy[] = "HTTP/1.1 409 Conflict\r\nContent-Length: 0\r\nConnection: close\r\n\r\n";
    send(static_cast<decltype(socket(0, 0, 0))>(c), kBusy, sizeof(kBusy) - 1, 0);
    closeSock(c);
    return;
  }
  setNonBlocking(c);
  int one = 1;
  setsockopt(static_cast<decltype(socket(0, 0, 0))>(c), IPPROTO_TCP, TCP_NODELAY, reinterpret_cast<const char*>(&one),
             sizeof(one));
  client_ = c;
  handshakeDone_ = false;
  inLen_ = 0;
}

void WsBridge::closeClient(uint32_t nowMs) {
  if (bleConnected_) {
    bleConnected_ = false;
    robot_.onDisconnect(nowMs);
  }
  ackSubscribed_ = statusSubscribed_ = false;
  if (client_ >= 0) {
    closeSock(client_);
    std::printf("bridge: web app disconnected\n");
  }
  client_ = -1;
  handshakeDone_ = false;
  inLen_ = 0;
}

void WsBridge::dropLink(uint32_t nowMs) {
  if (!bleConnected_) return;
  bleConnected_ = false;
  ackSubscribed_ = statusSubscribed_ = false;
  robot_.onDisconnect(nowMs);
  const uint8_t m = wsop::kDisconnected;
  sendMessage(&m, 1);
  std::printf("bridge: BLE link dropped (simulated)\n");
}

bool WsBridge::readSocket() {
  if (inLen_ >= sizeof(in_)) return false;
  int n = recv(static_cast<decltype(socket(0, 0, 0))>(client_), reinterpret_cast<char*>(in_ + inLen_),
               static_cast<int>(sizeof(in_) - inLen_), 0);
  if (n > 0) {
    inLen_ += static_cast<size_t>(n);
    return true;
  }
  if (n == 0) return false;  // orderly close
  return wouldBlock(lastSockError());
}

bool WsBridge::sendRaw(const uint8_t* data, size_t len) {
  size_t sent = 0;
  int spins = 0;
  while (sent < len) {
    int n = send(static_cast<decltype(socket(0, 0, 0))>(client_), reinterpret_cast<const char*>(data + sent),
                 static_cast<int>(len - sent), 0);
    if (n > 0) {
      sent += static_cast<size_t>(n);
      continue;
    }
    if (n < 0 && wouldBlock(lastSockError()) && ++spins < 2000) continue;  // loopback: drains instantly
    return false;
  }
  return true;
}

bool WsBridge::sendMessage(const uint8_t* payload, size_t len, uint8_t wsOpcode) {
  if (!clientOpen() || len + 10 > sizeof(out_)) return false;
  size_t h = 0;
  out_[h++] = static_cast<uint8_t>(0x80 | wsOpcode);
  if (len < 126) {
    out_[h++] = static_cast<uint8_t>(len);
  } else {
    out_[h++] = 126;
    out_[h++] = static_cast<uint8_t>(len >> 8);
    out_[h++] = static_cast<uint8_t>(len);
  }
  std::memcpy(out_ + h, payload, len);
  return sendRaw(out_, h + len);
}

bool WsBridge::tryHandshake() {
  const char* text = reinterpret_cast<const char*>(in_);
  const char* end = nullptr;
  for (size_t i = 3; i < inLen_; ++i)
    if (std::memcmp(text + i - 3, "\r\n\r\n", 4) == 0) {
      end = text + i + 1;
      break;
    }
  if (!end) return true;  // need more data
  // Find Sec-WebSocket-Key.
  static const char kKey[] = "sec-websocket-key:";
  const char* key = nullptr;
  size_t keyLen = 0;
  for (const char* p = text; p + sizeof(kKey) < end; ++p) {
    if ((p == text || p[-1] == '\n') && ieq(p, kKey, sizeof(kKey) - 1)) {
      key = p + sizeof(kKey) - 1;
      while (*key == ' ') ++key;
      const char* e = key;
      while (e < end && *e != '\r') ++e;
      keyLen = static_cast<size_t>(e - key);
      break;
    }
  }
  if (!key || keyLen == 0 || keyLen > 64) {
    static const char kBad[] =
        "HTTP/1.1 426 Upgrade Required\r\nContent-Type: text/plain\r\nConnection: close\r\n\r\n"
        "Robot Eyes emulator: virtual BLE bridge. Open the web app and choose 'Simulator'.\n";
    sendRaw(reinterpret_cast<const uint8_t*>(kBad), sizeof(kBad) - 1);
    return false;
  }
  char buf[128];
  std::memcpy(buf, key, keyLen);
  std::strcpy(buf + keyLen, "258EAFA5-E914-47DA-95CA-C5AB0DC85B11");
  Sha1 sha;
  sha.update(reinterpret_cast<const uint8_t*>(buf), std::strlen(buf));
  uint8_t digest[20];
  sha.final(digest);
  char accept[40];
  base64(digest, 20, accept);
  char resp[256];
  int n = std::snprintf(resp, sizeof(resp),
                        "HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n"
                        "Sec-WebSocket-Accept: %s\r\n\r\n",
                        accept);
  if (!sendRaw(reinterpret_cast<const uint8_t*>(resp), static_cast<size_t>(n))) return false;
  const size_t used = static_cast<size_t>(end - text);
  std::memmove(in_, in_ + used, inLen_ - used);
  inLen_ -= used;
  handshakeDone_ = true;
  std::printf("bridge: web app attached (virtual BLE robot on ws://127.0.0.1:%u)\n", port_);
  sendDevice();
  return true;
}

void WsBridge::sendDevice() {
  char json[256];
  int n = std::snprintf(json + 1, sizeof(json) - 1,
                        "{\"name\":\"%s\",\"simulator\":true,\"service\":\"%s\",\"storeId\":\"%s\",\"security\":%s}",
                        proto::kDeviceName, proto::kServiceUuid, robot_.state().storeId,
                        proto::kBleRequireSecurity ? "\"passkey\"" : "\"open\"");
  json[0] = static_cast<char>(wsop::kDevice);
  sendMessage(reinterpret_cast<const uint8_t*>(json), static_cast<size_t>(n) + 1);
}

void WsBridge::poll(uint32_t nowMs) {
  if (listen_ < 0) return;
  acceptClient();
  if (client_ < 0) return;
  for (int i = 0; i < 8; ++i) {
    const size_t before = inLen_;
    if (!readSocket()) {
      closeClient(nowMs);
      return;
    }
    if (inLen_ == before) break;
  }
  if (!handshakeDone_) {
    if (!tryHandshake()) closeClient(nowMs);
    if (!handshakeDone_) return;
  }
  parseFrames(nowMs);
}

void WsBridge::parseFrames(uint32_t nowMs) {
  size_t pos = 0;
  while (client_ >= 0 && inLen_ - pos >= 2) {
    const uint8_t* f = in_ + pos;
    const uint8_t opcode = f[0] & 0x0F;
    const bool masked = (f[1] & 0x80) != 0;
    uint64_t len = f[1] & 0x7F;
    size_t h = 2;
    if (len == 126) {
      if (inLen_ - pos < 4) break;
      len = (uint64_t(f[2]) << 8) | f[3];
      h = 4;
    } else if (len == 127) {
      closeClient(nowMs);  // we never need > 64 KB messages
      return;
    }
    if (!masked) {  // RFC 6455: client frames must be masked
      closeClient(nowMs);
      return;
    }
    if (inLen_ - pos < h + 4 + len) break;
    uint8_t mask[4];
    std::memcpy(mask, f + h, 4);
    uint8_t* payload = in_ + pos + h + 4;
    for (uint64_t i = 0; i < len; ++i) payload[i] ^= mask[i & 3];
    pos += h + 4 + static_cast<size_t>(len);
    if ((f[0] & 0x80) == 0) {  // fragmented messages are not used by the web app
      closeClient(nowMs);
      return;
    }
    switch (opcode) {
      case 0x2:
        handleMessage(payload, static_cast<size_t>(len), nowMs);
        break;
      case 0x8:
        sendMessage(payload, len >= 2 ? 2 : 0, 0x8);
        closeClient(nowMs);
        return;
      case 0x9:
        sendMessage(payload, static_cast<size_t>(len), 0xA);
        break;
      default:
        break;  // text / pong: ignored
    }
  }
  if (client_ >= 0 && pos > 0) {
    std::memmove(in_, in_ + pos, inLen_ - pos);
    inLen_ -= pos;
  }
}

void WsBridge::handleMessage(const uint8_t* msg, size_t len, uint32_t nowMs) {
  if (len < 1) return;
  uint8_t reply[8];
  switch (msg[0]) {
    case wsop::kConnect: {
      uint16_t mtu = len >= 3 ? proto::getU16(msg + 1) : 23;
      if (mtu < 23) mtu = 23;
      if (mtu > 517) mtu = 517;
      if (!bleConnected_) {
        bleConnected_ = true;
        robot_.onConnect(mtu, nowMs);
        std::printf("bridge: web app connected over virtual BLE (ATT MTU %u)\n", mtu);
      }
      reply[0] = wsop::kConnected;
      proto::putU16(reply + 1, mtu);
      sendMessage(reply, 3);
      break;
    }
    case wsop::kDisconnect:
      if (bleConnected_) {
        bleConnected_ = false;
        ackSubscribed_ = statusSubscribed_ = false;
        robot_.onDisconnect(nowMs);
        std::printf("bridge: web app disconnected the virtual BLE link\n");
      }
      break;
    case wsop::kRead: {
      if (len < 2 || !bleConnected_) break;
      uint8_t buf[300];
      buf[0] = wsop::kValue;
      buf[1] = msg[1];
      size_t n = 0;
      if (msg[1] == static_cast<uint8_t>(WsChr::Info)) {
        std::memcpy(buf + 2, info_, infoLen_);
        n = infoLen_;
      } else if (msg[1] == static_cast<uint8_t>(WsChr::Status)) {
        std::memcpy(buf + 2, status_, statusLen_);
        n = statusLen_;
      }
      sendMessage(buf, n + 2);
      break;
    }
    case wsop::kWrite: {
      if (len < 4) break;
      const uint8_t chr = msg[1];
      const uint16_t reqId = proto::getU16(msg + 2);
      const uint8_t* frame = msg + 4;
      const size_t frameLen = len - 4;
      bool ok = bleConnected_ && (chr == static_cast<uint8_t>(WsChr::Command) || chr == static_cast<uint8_t>(WsChr::Data)) &&
                frameLen > 0 && frameLen <= proto::kMaxFrameSize;
      // Write-with-response is confirmed first (link layer), then delivered.
      reply[0] = wsop::kWriteResult;
      proto::putU16(reply + 1, reqId);
      reply[3] = ok ? 1 : 0;
      sendMessage(reply, 4);
      if (!ok) break;
      const LinkChannel ch = chr == static_cast<uint8_t>(WsChr::Command) ? LinkChannel::Command : LinkChannel::Data;
      if (faults_.dropFrames > 0) {
        --faults_.dropFrames;
      } else {
        uint8_t copy[proto::kMaxFrameSize];
        std::memcpy(copy, frame, frameLen);
        if (faults_.corruptNext && frameLen > 4) {
          copy[frameLen - 1] ^= 0x5A;
          faults_.corruptNext = false;
        }
        robot_.onWrite(ch, copy, frameLen, nowMs);
        if (faults_.duplicateNext) {
          faults_.duplicateNext = false;
          robot_.onWrite(ch, copy, frameLen, nowMs);
        }
      }
      if (faults_.cutAfter >= 0 && faults_.cutAfter-- == 0) dropLink(nowMs);
      break;
    }
    case wsop::kSubscribe: {
      if (len < 3 || !bleConnected_) break;
      const bool on = msg[2] != 0;
      if (msg[1] == static_cast<uint8_t>(WsChr::Ack)) {
        ackSubscribed_ = on;
        robot_.onSubscribe(on, nowMs);
      } else if (msg[1] == static_cast<uint8_t>(WsChr::Status)) {
        statusSubscribed_ = on;
      }
      reply[0] = wsop::kSubscribed;
      reply[1] = msg[1];
      reply[2] = on ? 1 : 0;
      sendMessage(reply, 3);
      break;
    }
    case wsop::kFault:
      handleFault(reinterpret_cast<const char*>(msg + 1), len - 1, nowMs);
      break;
    default:
      break;
  }
}

void WsBridge::handleFault(const char* json, size_t len, uint32_t nowMs) {
  const proto::JsonView root = proto::jsonParse(json, len);
  static char result[16 * 1024];
  if (root.type() != proto::JsonType::Object) {
    std::snprintf(result + 1, sizeof(result) - 1, "{\"ok\":false}");
  } else {
    char id[proto::kIdLength + 1] = {};
    if (root.getString("toggle", id, sizeof(id))) robot_.toggleCompleted(id, nowMs);  // a tap on the robot
    int64_t v = 0;
    bool b = false;
    if (root.getInt64("drop", v)) faults_.dropFrames = static_cast<int>(v);
    if (root.getBool("corrupt", b)) faults_.corruptNext = b;
    if (root.getBool("duplicate", b)) faults_.duplicateNext = b;
    if (root.getInt64("cutAfter", v)) faults_.cutAfter = static_cast<int>(v);
    if (root.getBool("disconnect", b) && b) dropLink(nowMs);
    if (root.getBool("restart", b) && b) {
      dropLink(nowMs);
      if (onRestart) onRestart(restartCtx, nowMs);
    }
    // Robot state as the To-Do screen shows it (tests verify against this).
    const TodoState& s = robot_.state();
    proto::JsonWriter w(result + 1, sizeof(result) - 1);
    w.beginObject()
        .kvb("ok", true)
        .kv("taskCount", static_cast<int64_t>(s.count))
        .kv("revision", static_cast<int64_t>(s.revision))
        .kv("syncId", s.hasSnapshot ? s.syncId : "")
        .kv("pending", static_cast<int64_t>(s.pendingCount))
        .kv("indicator", syncIndicatorName(robot_.indicator()))
        .kv("presence", presenceName(robot_.presence().phase()));
    if (const ArtworkStore* art = robot_.artwork()) {
      char key[9];
      artworkKeyText(art->currentKey(), key);
      const uint16_t* px = art->currentPixels();
      w.kv("coverView", artViewName(art->view(nowMs)))
          .kv("coverKey", art->currentKey() ? key : "")
          .kv("coversReceived", static_cast<int64_t>(art->received()))
          // first pixel (RGB565) so tests can check what arrived
          .kv("coverPixel0", static_cast<int64_t>(px ? px[0] : -1));
    }
    w.key("tasks")
        .beginArray();
    for (int i = 0; i < s.count; ++i) {
      const TodoTask& t = s.tasks[i];
      w.beginObject().kv("id", t.id).kv("title", t.title).kvb("completed", t.completed).kv("priority", static_cast<int64_t>(t.priority)).endObject();
    }
    w.endArray().endObject();
    if (!w.ok()) std::snprintf(result + 1, sizeof(result) - 1, "{\"ok\":true,\"taskCount\":%d,\"truncated\":true}", s.count);
  }
  result[0] = static_cast<char>(wsop::kFaultResult);
  sendMessage(reinterpret_cast<const uint8_t*>(result), std::strlen(result + 1) + 1);
}

bool WsBridge::notifyAck(const uint8_t* frame, size_t len) {
  if (!bleConnected_ || !ackSubscribed_) return true;  // nobody listening: drop
  uint8_t buf[proto::kMaxFrameSize + 2];
  buf[0] = wsop::kNotify;
  buf[1] = static_cast<uint8_t>(WsChr::Ack);
  std::memcpy(buf + 2, frame, len);
  return sendMessage(buf, len + 2);
}

void WsBridge::setStatus(const uint8_t* value, size_t len, bool notify) {
  if (len > sizeof(status_)) len = sizeof(status_);
  std::memcpy(status_, value, len);
  statusLen_ = len;
  if (notify && bleConnected_ && statusSubscribed_) {
    uint8_t buf[20];
    buf[0] = wsop::kNotify;
    buf[1] = static_cast<uint8_t>(WsChr::Status);
    std::memcpy(buf + 2, value, len);
    sendMessage(buf, len + 2);
  }
}

void WsBridge::setInfo(const char* json, size_t len) {
  if (len > sizeof(info_)) len = sizeof(info_);
  std::memcpy(info_, json, len);
  infoLen_ = len;
}

}  // namespace re
