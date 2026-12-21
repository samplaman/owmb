#pragma once

#if __has_include(<JuceHeader.h>)
 #include <JuceHeader.h>
#else
 #include <juce_core/juce_core.h>
 #include <juce_events/juce_events.h>
#endif

#include <atomic>
#include <functional>
#include <map>
#include <memory>
#include <vector>

namespace openwav
{

struct LocalSendPeer
{
    juce::String alias;
    juce::String ipAddress;
    int port { 53317 };
    juce::String protocol { "https" }; // "http" or "https"
    juce::String deviceModel;
    juce::String deviceType { "mobile" };
    juce::String fingerprint;
    juce::Time lastSeen;

    bool isSamePeer(const LocalSendPeer& other) const
    {
        if (fingerprint.isNotEmpty() && other.fingerprint.isNotEmpty())
            return fingerprint == other.fingerprint;
        return ipAddress == other.ipAddress && port == other.port;
    }
};

class LocalSendListener
{
public:
    virtual ~LocalSendListener() = default;
    virtual void localSendPeersChanged() {}
    virtual void localSendFileReceived(const juce::File& file, const juce::String& senderAlias) {}
    virtual void localSendStatusMessage(const juce::String& message, bool isError) {}
};

class LocalSendManager : public juce::Thread,
                         public juce::Timer
{
public:
    static constexpr const char* kMulticastAddress = "224.0.0.167";
    static constexpr int kDefaultPort = 53317;
    static constexpr const char* kProtocolVersion = "2.0";

    LocalSendManager();
    ~LocalSendManager() override;

    void startServices();
    void stopServices();
    bool isRunning() const noexcept { return serverRunning.load(); }
    int getServerPort() const noexcept { return activePort; }
    juce::String getAlias() const { return localAlias; }
    juce::String getFingerprint() const { return localFingerprint; }
    juce::String getLocalIpAddress() const;

    void setAutoAcceptIncoming(bool shouldAutoAccept) noexcept { autoAcceptIncoming.store(shouldAutoAccept); }
    bool getAutoAcceptIncoming() const noexcept { return autoAcceptIncoming.load(); }

    // Discovery
    std::vector<LocalSendPeer> getPeers() const;
    void announceMulticast();
    void probePeer(const juce::String& ipAddress, int port = kDefaultPort,
                   std::function<void(bool success, const juce::String& message)> onFinished = nullptr);
    void clearPeers();

    // Send file to a LocalSend v2 peer (supports both HTTP and self-signed HTTPS via system curl)
    void sendFileToPeer(const LocalSendPeer& peer,
                        const juce::File& file,
                        const juce::String& pin,
                        std::function<void(float progress)> onProgress,
                        std::function<void(bool success, const juce::String& message)> onFinished);

    static juce::File getReceiveDirectory();
    static juce::String guessMimeType(const juce::File& file);

    void addListener(LocalSendListener* listener);
    void removeListener(LocalSendListener* listener);

    void run() override;
    void timerCallback() override;

private:
    struct UploadSessionFile
    {
        juce::String fileId;
        juce::String fileName;
        juce::String token;
        juce::int64 expectedSize { 0 };
        bool completed { false };
    };

    struct UploadSession
    {
        juce::String sessionId;
        juce::String senderAlias;
        std::map<juce::String, UploadSessionFile> files;
        juce::Time createdAt;
    };

    class HttpServerThread : public juce::Thread
    {
    public:
        explicit HttpServerThread(LocalSendManager& owner)
            : juce::Thread("OWMB LocalSend HTTP Server"), owner(owner) {}
        void run() override { owner.runHttpServerLoop(); }
    private:
        LocalSendManager& owner;
    };

    void runHttpServerLoop();
    void handleHttpClient(std::unique_ptr<juce::StreamingSocket> client, const juce::String& remoteIp);
    void sendHttpResponse(juce::StreamingSocket& socket, int statusCode, const juce::String& statusText,
                          const juce::String& contentType, const juce::String& body);

    juce::String buildDeviceInfoJson(bool includeAnnounce, bool announceFlag) const;
    void upsertPeer(const LocalSendPeer& peer);
    void replyRegisterToPeer(const juce::String& ipAddress, int port, const juce::String& protocol);

    static juce::String readQueryParam(const juce::String& query, const juce::String& key);
    static juce::String generateRandomId(int numHexChars = 16);
    static bool isPrivateLanIp(const juce::String& ip);
    static juce::File makeUniqueDestinationFile(const juce::File& dir, const juce::String& rawName);

    // HTTP/HTTPS client helpers for sending
    struct HttpResult
    {
        int statusCode { 0 };
        juce::String body;
        juce::String error;
    };
    static HttpResult performJsonPost(const juce::String& url, const juce::String& jsonBody, int timeoutSeconds = 15);
    static HttpResult performFileUpload(const juce::String& url, const juce::File& file,
                                        const juce::String& contentType,
                                        const std::function<void(float)>& onProgress,
                                        int timeoutSeconds = 180);
    static HttpResult performHttpGet(const juce::String& url, int timeoutSeconds = 3);

    juce::String localAlias;
    juce::String localDeviceModel;
    juce::String localFingerprint;
    int activePort { kDefaultPort };

    std::atomic<bool> shouldStop { false };
    std::atomic<bool> serverRunning { false };
    std::atomic<bool> autoAcceptIncoming { true };
    std::shared_ptr<std::atomic<bool>> aliveToken = std::make_shared<std::atomic<bool>>(true);

    std::unique_ptr<juce::DatagramSocket> udpSocket;
    std::unique_ptr<juce::StreamingSocket> tcpServerSocket;
    std::unique_ptr<HttpServerThread> httpServerThread;

    mutable juce::CriticalSection peersLock;
    std::vector<LocalSendPeer> peers;

    mutable juce::CriticalSection sessionsLock;
    std::map<juce::String, UploadSession> activeSessions;

    juce::ListenerList<LocalSendListener> listeners;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(LocalSendManager)
};

} // namespace openwav
