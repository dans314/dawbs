#include "IPCClient.h"
#include "../PreviewProtocol.h"
#include <juce_events/juce_events.h>

// ─── JUCE IPC 接続クラス ─────────────────────────────────────────
// juce::InterprocessConnection: TCP
// ソケット上でフレーム付きバイナリメッセージを送受信する。
// callbacksOnMessageThread=false
// にして接続スレッドで直接コールバックを受け取る。

class DawCastClientConnection final : public juce::InterprocessConnection {
public:
  DawCastClientConnection() : juce::InterprocessConnection(false) {}

  // IMPORTANT: デストラクタで disconnect() を必ず呼ぶ（JUCE の要件）
  ~DawCastClientConnection() override { disconnect(); }

  std::function<void(const juce::String &)> onMessage;
  std::function<void(const juce::MemoryBlock &)> onPreview;
  std::function<void()> onDisconnect;

  void connectionMade() override {
    juce::Logger::writeToLog("IPCClient: connected to DawBSRecorder");
  }

  void connectionLost() override {
    juce::Logger::writeToLog("IPCClient: connection to DawBSRecorder lost");
    if (onDisconnect)
      onDisconnect();
  }

  void messageReceived(const juce::MemoryBlock &message) override {
    if (DawCastPreview::isPreview(message.getData(), message.getSize())) {
      if (onPreview)
        onPreview(message);
      return;
    }
    juce::String json(static_cast<const char *>(message.getData()),
                      message.getSize());
    if (!json.contains("\"session\"") && !json.contains("capture_bounds"))
      juce::Logger::writeToLog("IPCClient: status received: " + json);
    if (onMessage)
      onMessage(json);
  }
};

// ─── Impl ────────────────────────────────────────────────────────

struct IPCClient::Impl {
  DawCastClientConnection connection;
};

// ─── 内部ヘルパー ─────────────────────────────────────────────────

static void sendJsonMessage(juce::InterprocessConnection &conn,
                            const juce::var &obj) {
  const juce::String json = juce::JSON::toString(obj, true); // true = 1行
  juce::MemoryBlock block(json.toRawUTF8(), json.getNumBytesAsUTF8());
  conn.sendMessage(block);
}

// ─── IPCClient 実装 ──────────────────────────────────────────────

IPCClient::IPCClient() : impl(std::make_unique<Impl>()) {}
IPCClient::~IPCClient() { disconnect(); }

bool IPCClient::connect(int port, int timeoutMs) {
  return impl->connection.connectToSocket("127.0.0.1", port, timeoutMs);
}

void IPCClient::disconnect() { impl->connection.disconnect(); }
bool IPCClient::isConnected() const noexcept {
  return impl->connection.isConnected();
}

void IPCClient::setPreviewCallback(PreviewCallback callback) {
  impl->connection.onPreview = std::move(callback);
}

void IPCClient::sendPreviewStart(const juce::String &captureMode,
                                 const juce::String &applicationBundleId) {
  if (!impl->connection.isConnected())
    return;
  auto *obj = new juce::DynamicObject(); // NOSONAR - owned by juce::var
  obj->setProperty("cmd", juce::var("preview_start"));
  obj->setProperty("captureMode", juce::var(captureMode));
  if (applicationBundleId.isNotEmpty())
    obj->setProperty("applicationBundleId", juce::var(applicationBundleId));
  sendJsonMessage(impl->connection, juce::var(obj));
}

void IPCClient::sendCommand(const juce::var &command) {
  if (impl->connection.isConnected())
    sendJsonMessage(impl->connection, command);
}

void IPCClient::sendPreviewStop() {
  if (!impl->connection.isConnected())
    return;
  auto *obj = new juce::DynamicObject(); // NOSONAR - owned by juce::var
  obj->setProperty("cmd", juce::var("preview_stop"));
  sendJsonMessage(impl->connection, juce::var(obj));
}

void IPCClient::setStatusCallback(StatusCallback callback) {
  impl->connection.onMessage = std::move(callback);
}

void IPCClient::setDisconnectCallback(DisconnectCallback callback) {
  impl->connection.onDisconnect = std::move(callback);
}

void IPCClient::sendStart(const StartParams &params) {
  if (!impl->connection.isConnected())
    return;

  auto *obj = new juce::DynamicObject(); // NOSONAR - juce::var takes ownership via reference counting
  obj->setProperty("cmd", juce::var("start"));
  obj->setProperty("timestamp", juce::var(juce::Time::currentTimeMillis()));
  obj->setProperty("sampleRate", juce::var(params.sampleRate));
  obj->setProperty("captureMode", juce::var(params.captureMode));

  if (params.applicationBundleId.isNotEmpty()) // DAW mode + picking the display
    obj->setProperty("applicationBundleId",
                     juce::var(params.applicationBundleId));

  if (params.captureMode == "region" && params.regionWidth > 0) {
    obj->setProperty("regionX", juce::var(params.regionX));
    obj->setProperty("regionY", juce::var(params.regionY));
    obj->setProperty("regionWidth", juce::var(params.regionWidth));
    obj->setProperty("regionHeight", juce::var(params.regionHeight));
  }

  if (params.outputPath.isNotEmpty())
    obj->setProperty("outputPath", juce::var(params.outputPath));

  obj->setProperty("useProRes", juce::var(params.useProRes));

  if (params.outputWidth > 0 && params.outputHeight > 0) {
    obj->setProperty("outputWidth", juce::var(params.outputWidth));
    obj->setProperty("outputHeight", juce::var(params.outputHeight));
  }

  obj->setProperty("framing", juce::var(params.framing));
  if (auto *ex = params.extras.getDynamicObject())
    for (const auto &prop : ex->getProperties())
      obj->setProperty(prop.name, prop.value);
  obj->setProperty("windowId", juce::var(params.windowId));
  obj->setProperty("followMouse", juce::var(params.followMouse));
  obj->setProperty("cameraId", juce::var(params.cameraId));
  obj->setProperty("pipEnabled", juce::var(params.pipEnabled));
  obj->setProperty("pipCorner", juce::var(params.pipCorner));
  obj->setProperty("pipSize", juce::var(params.pipSize));
  obj->setProperty("pipCircle", juce::var(params.pipCircle));
  obj->setProperty("cropCentreX", juce::var(params.cropCentreX));
  obj->setProperty("cropCentreY", juce::var(params.cropCentreY));
  obj->setProperty("cropZoom", juce::var(params.cropZoom));
  if (params.overlayText.trim().isNotEmpty()) {
    obj->setProperty("overlayText", juce::var(params.overlayText));
    obj->setProperty("textStyle", params.textStyle);
  }

  sendJsonMessage(impl->connection, juce::var(obj));
}

void IPCClient::sendStop() {
  if (!impl->connection.isConnected())
    return;

  auto *obj = new juce::DynamicObject(); // NOSONAR - juce::var takes ownership via reference counting
  obj->setProperty("cmd", juce::var("stop"));
  sendJsonMessage(impl->connection, juce::var(obj));
}

void IPCClient::sendQuit() {
  if (!impl->connection.isConnected())
    return;

  auto *obj = new juce::DynamicObject(); // NOSONAR - juce::var takes ownership via reference counting
  obj->setProperty("cmd", juce::var("quit"));
  sendJsonMessage(impl->connection, juce::var(obj));
}
