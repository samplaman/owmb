#include "LocalSendManager.h"
#include <algorithm>
#include <cstring>

#if JUCE_WINDOWS
 #ifndef WIN32_LEAN_AND_MEAN
  #define WIN32_LEAN_AND_MEAN
 #endif
 #include <winsock2.h>
 #include <ws2tcpip.h>
#else
 #include <arpa/inet.h>
 #include <netinet/in.h>
 #include <sys/socket.h>
#endif

namespace openwav
{

namespace
{
    juce::String getOsModelName()
    {
       #if JUCE_MAC
        return "macOS";
       #elif JUCE_WINDOWS
        return "Windows";
       #elif JUCE_LINUX
        return "Linux";
       #else
        return "Desktop";
       #endif
    }

    juce::String stripQuotes(const juce::String& s)
    {
        return s.trim().unquoted();
    }

    bool parseUrlComponents(const juce::String& url, juce::String& scheme,
                            juce::String& host, int& port, juce::String& pathAndQuery)
    {
        auto schemeEnd = url.indexOf("://");
        if (schemeEnd < 0)
            return false;

        scheme = url.substring(0, schemeEnd).toLowerCase();
        auto rest = url.substring(schemeEnd + 3);

        auto slashPos = rest.indexOfChar('/');
        juce::String authority = (slashPos >= 0) ? rest.substring(0, slashPos) : rest;
        pathAndQuery = (slashPos >= 0) ? rest.substring(slashPos) : "/";

        if (authority.startsWith("["))
        {
            auto closeBracket = authority.indexOfChar(']');
            if (closeBracket < 0) return false;
            host = authority.substring(1, closeBracket);
            auto after = authority.substring(closeBracket + 1);
            port = after.startsWith(":") ? after.substring(1).getIntValue() : (scheme == "https" ? 443 : 80);
        }
        else if (authority.containsChar(':'))
        {
            host = authority.upToFirstOccurrenceOf(":", false, false);
            port = authority.fromFirstOccurrenceOf(":", false, false).getIntValue();
        }
        else
        {
            host = authority;
            port = (scheme == "https" ? 443 : 80);
        }
        return host.isNotEmpty() && port > 0;
    }

    juce::String findCurlExecutable()
    {
       #if JUCE_WINDOWS
        juce::File sysCurl("C:\\Windows\\System32\\curl.exe");
        if (sysCurl.existsAsFile())
            return sysCurl.getFullPathName();
        return "curl.exe";
       #else
        juce::File usrCurl("/usr/bin/curl");
        if (usrCurl.existsAsFile())
            return usrCurl.getFullPathName();
        return "curl";
       #endif
    }

    bool runCurlCommand(const juce::StringArray& args, int timeoutMs,
                        int& outStatusCode, juce::String& outBody, juce::String& outError)
    {
        juce::ChildProcess proc;
        if (!proc.start(args, juce::ChildProcess::wantStdOut | juce::ChildProcess::wantStdErr))
        {
            outError = "Failed to launch system curl for HTTPS transfer.";
            return false;
        }

        const auto deadline = juce::Time::getMillisecondCounter() + static_cast<juce::uint32>(timeoutMs);
        juce::String rawOutput;
        char buf[4096];

        while (proc.isRunning() && juce::Time::getMillisecondCounter() < deadline)
        {
            int n = proc.readProcessOutput(buf, sizeof(buf) - 1);
            if (n > 0)
            {
                buf[n] = '\0';
                rawOutput += juce::String::fromUTF8(buf, n);
            }
            else
            {
                juce::Thread::sleep(20);
            }
        }

        if (proc.isRunning())
        {
            proc.kill();
            outError = "Request timed out.";
            return false;
        }

        int n = 0;
        while ((n = proc.readProcessOutput(buf, sizeof(buf) - 1)) > 0)
        {
            buf[n] = '\0';
            rawOutput += juce::String::fromUTF8(buf, n);
        }

        const int exitCode = proc.getExitCode();
        // We append "\n__STATUS__:%{http_code}" via -w so we can split body and status cleanly
        const juce::String marker = "\n__STATUS__:";
        auto idx = rawOutput.lastIndexOf(marker);
        if (idx >= 0)
        {
            outBody = rawOutput.substring(0, idx);
            outStatusCode = rawOutput.substring(idx + marker.length()).trim().getIntValue();
        }
        else
        {
            outBody = rawOutput;
            outStatusCode = 0;
        }

        if (exitCode != 0 && outStatusCode == 0)
        {
            outError = rawOutput.trim().isNotEmpty()
                ? rawOutput.trim().upToFirstOccurrenceOf("\n", false, false)
                : ("curl failed with exit code " + juce::String(exitCode));
            return false;
        }

        return true;
    }

    bool readHttpResponseFromSocket(juce::StreamingSocket& socket, int timeoutMs,
                                    int& outStatusCode, juce::String& outBody)
    {
        juce::MemoryBlock respBlock;
        char buf[4096];
        int headerEnd = -1;
        juce::int64 contentLength = -1;
        const auto deadline = juce::Time::getMillisecondCounter() + static_cast<juce::uint32>(timeoutMs);

        while (juce::Time::getMillisecondCounter() < deadline)
        {
            if (socket.waitUntilReady(true, 100) <= 0)
                continue;

            int bytesRead = socket.read(buf, sizeof(buf), false);
            if (bytesRead <= 0)
                break;

            respBlock.append(buf, static_cast<size_t>(bytesRead));

            if (headerEnd < 0)
            {
                const char* data = static_cast<const char*>(respBlock.getData());
                const int sz = static_cast<int>(respBlock.getSize());
                for (int i = 0; i <= sz - 4; ++i)
                {
                    if (data[i] == '\r' && data[i + 1] == '\n' && data[i + 2] == '\r' && data[i + 3] == '\n')
                    {
                        headerEnd = i + 4;
                        juce::String hdr(data, static_cast<size_t>(headerEnd));
                        auto lines = juce::StringArray::fromLines(hdr);
                        if (lines.size() > 0)
                        {
                            auto toks = juce::StringArray::fromTokens(lines[0], " ", "");
                            if (toks.size() >= 2)
                                outStatusCode = toks[1].getIntValue();
                        }
                        for (const auto& line : lines)
                        {
                            if (line.startsWithIgnoreCase("Content-Length:"))
                                contentLength = line.fromFirstOccurrenceOf(":", false, false).trim().getLargeIntValue();
                        }
                        break;
                    }
                }
            }

            if (headerEnd >= 0 && contentLength >= 0)
            {
                const juce::int64 bodyGot = static_cast<juce::int64>(respBlock.getSize()) - headerEnd;
                if (bodyGot >= contentLength)
                    break;
            }
        }

        if (headerEnd < 0)
            return false;

        const juce::int64 bodyLen = static_cast<juce::int64>(respBlock.getSize()) - headerEnd;
        if (bodyLen > 0)
        {
            outBody = juce::String::fromUTF8(
                static_cast<const char*>(respBlock.getData()) + headerEnd,
                static_cast<int>(bodyLen));
        }
        return true;
    }

    void joinMulticastGroup(juce::DatagramSocket& sock, const char* groupIp)
    {
        int rawFd = sock.getRawSocketHandle();
        if (rawFd < 0) return;

        struct ip_mreq mreq;
        std::memset(&mreq, 0, sizeof(mreq));
       #if JUCE_WINDOWS
        mreq.imr_multiaddr.s_addr = inet_addr(groupIp);
        mreq.imr_interface.s_addr = htonl(INADDR_ANY);
        setsockopt(static_cast<SOCKET>(rawFd), IPPROTO_IP, IP_ADD_MEMBERSHIP,
                   reinterpret_cast<const char*>(&mreq), sizeof(mreq));
        int loop = 0;
        setsockopt(static_cast<SOCKET>(rawFd), IPPROTO_IP, IP_MULTICAST_LOOP,
                   reinterpret_cast<const char*>(&loop), sizeof(loop));
        int ttl = 2;
        setsockopt(static_cast<SOCKET>(rawFd), IPPROTO_IP, IP_MULTICAST_TTL,
                   reinterpret_cast<const char*>(&ttl), sizeof(ttl));
       #else
        inet_pton(AF_INET, groupIp, &mreq.imr_multiaddr);
        mreq.imr_interface.s_addr = htonl(INADDR_ANY);
        setsockopt(rawFd, IPPROTO_IP, IP_ADD_MEMBERSHIP, &mreq, sizeof(mreq));
        int loop = 0;
        setsockopt(rawFd, IPPROTO_IP, IP_MULTICAST_LOOP, &loop, sizeof(loop));
        int ttl = 2;
        setsockopt(rawFd, IPPROTO_IP, IP_MULTICAST_TTL, &ttl, sizeof(ttl));
       #endif
    }

} // anonymous namespace

LocalSendManager::LocalSendManager()
    : juce::Thread("OWMB LocalSend UDP Discovery")
{
    juce::String hostName = juce::SystemStats::getComputerName().trim();
    if (hostName.isEmpty()) hostName = "Studio";
    if (hostName.length() > 20) hostName = hostName.substring(0, 20);
    localAlias = "OWMB " + hostName;
    localDeviceModel = getOsModelName();
    localFingerprint = "owmb-" + juce::String::toHexString(
        (localAlias + "-" + juce::SystemStats::getDeviceDescription()).hashCode64()).toLowerCase()
        + "-" + generateRandomId(8);
}

LocalSendManager::~LocalSendManager()
{
    aliveToken->store(false, std::memory_order_release);
    stopServices();
}

void LocalSendManager::startServices()
{
    stopServices();
    shouldStop.store(false);

    // 1. UDP Multicast Discovery Socket on 53317
    udpSocket = std::make_unique<juce::DatagramSocket>(true);
    if (udpSocket->bindToPort(kDefaultPort))
    {
        joinMulticastGroup(*udpSocket, kMulticastAddress);
        startThread(juce::Thread::Priority::normal);
    }
    else
    {
        // Still allow sending multicast even if port 53317 is already bound by standalone LocalSend app
        udpSocket->bindToPort(0);
        joinMulticastGroup(*udpSocket, kMulticastAddress);
        startThread(juce::Thread::Priority::normal);
    }

    // 2. Embedded LocalSend v2 HTTP Server on TCP 53317 (with fallback port if LocalSend app is already open)
    tcpServerSocket = std::make_unique<juce::StreamingSocket>();
    bool bound = tcpServerSocket->createListener(kDefaultPort, "");
    if (bound)
    {
        activePort = kDefaultPort;
    }
    else
    {
        activePort = kDefaultPort + 1;
        bound = tcpServerSocket->createListener(activePort, "");
    }

    if (bound)
    {
        serverRunning.store(true);
        httpServerThread = std::make_unique<HttpServerThread>(*this);
        httpServerThread->startThread(juce::Thread::Priority::normal);
    }

    // 3. Announce immediately and periodically every 3 seconds
    announceMulticast();
    startTimer(3000);
}

void LocalSendManager::stopServices()
{
    stopTimer();
    shouldStop.store(true);

    if (udpSocket != nullptr)
        udpSocket->shutdown();
    stopThread(1000);
    udpSocket.reset();

    serverRunning.store(false);
    if (tcpServerSocket != nullptr)
        tcpServerSocket->close();
    if (httpServerThread != nullptr)
    {
        httpServerThread->stopThread(1000);
        httpServerThread.reset();
    }
    tcpServerSocket.reset();
}

juce::String LocalSendManager::getLocalIpAddress() const
{
    auto allAddresses = juce::IPAddress::getAllAddresses();
    for (const auto& addr : allAddresses)
    {
        auto s = addr.toString();
        if (s.startsWith("192.168.")) return s;
    }
    for (const auto& addr : allAddresses)
    {
        auto s = addr.toString();
        if (s.startsWith("10.")) return s;
    }
    for (const auto& addr : allAddresses)
    {
        auto s = addr.toString();
        if (isPrivateLanIp(s) && s != "127.0.0.1" && s.contains(".")) return s;
    }
    return "127.0.0.1";
}

bool LocalSendManager::isPrivateLanIp(const juce::String& ip)
{
    if (ip.isEmpty() || ip == "127.0.0.1" || ip == "localhost" || ip.startsWith("::1") || ip.startsWith("fe80:"))
        return true;
    if (ip.endsWithIgnoreCase(".local") || !ip.contains("."))
        return true;
    if (ip.startsWith("192.168.") || ip.startsWith("10."))
        return true;
    if (ip.startsWith("172."))
    {
        auto parts = juce::StringArray::fromTokens(ip, ".", "");
        if (parts.size() >= 2)
        {
            int second = parts[1].getIntValue();
            return second >= 16 && second <= 31;
        }
    }
    return false;
}

juce::File LocalSendManager::getReceiveDirectory()
{
    auto docs = juce::File::getSpecialLocation(juce::File::userDocumentsDirectory);
    auto dir = docs.getChildFile("OWMB_Recordings");
    if (!dir.exists())
        dir.createDirectory();
    return dir;
}

juce::File LocalSendManager::makeUniqueDestinationFile(const juce::File& dir, const juce::String& rawName)
{
    juce::String safeName = juce::File::createLegalFileName(rawName.trim());
    if (safeName.isEmpty())
        safeName = "LocalSend_" + juce::Time::getCurrentTime().formatted("%Y%m%d_%H%M%S") + ".wav";

    auto candidate = dir.getChildFile(safeName);
    if (!candidate.existsAsFile())
        return candidate;

    const juce::String base = candidate.getFileNameWithoutExtension();
    const juce::String ext = candidate.getFileExtension();
    for (int i = 1; i < 1000; ++i)
    {
        auto next = dir.getChildFile(base + "_" + juce::String(i) + ext);
        if (!next.existsAsFile())
            return next;
    }
    return dir.getChildFile(base + "_" + generateRandomId(6) + ext);
}

juce::String LocalSendManager::guessMimeType(const juce::File& file)
{
    const auto ext = file.getFileExtension().toLowerCase();
    if (ext == ".wav")  return "audio/wav";
    if (ext == ".aif" || ext == ".aiff") return "audio/aiff";
    if (ext == ".mp3")  return "audio/mpeg";
    if (ext == ".flac") return "audio/flac";
    if (ext == ".ogg")  return "audio/ogg";
    if (ext == ".m4a")  return "audio/mp4";
    if (ext == ".png")  return "image/png";
    if (ext == ".jpg" || ext == ".jpeg") return "image/jpeg";
    if (ext == ".zip")  return "application/zip";
    if (ext == ".txt" || ext == ".sfz")  return "text/plain";
    return "application/octet-stream";
}

juce::String LocalSendManager::generateRandomId(int numHexChars)
{
    auto& rng = juce::Random::getSystemRandom();
    juce::String out;
    static constexpr const char* hex = "0123456789abcdef";
    for (int i = 0; i < numHexChars; ++i)
        out += hex[rng.nextInt(16)];
    return out;
}

juce::String LocalSendManager::readQueryParam(const juce::String& query, const juce::String& key)
{
    auto pairs = juce::StringArray::fromTokens(query, "&", "");
    for (const auto& pair : pairs)
    {
        auto k = pair.upToFirstOccurrenceOf("=", false, false);
        if (k == key)
            return juce::URL::removeEscapeChars(pair.fromFirstOccurrenceOf("=", false, false));
    }
    return {};
}

juce::String LocalSendManager::buildDeviceInfoJson(bool includeAnnounce, bool announceFlag) const
{
    auto obj = std::make_unique<juce::DynamicObject>();
    obj->setProperty("alias", localAlias);
    obj->setProperty("version", kProtocolVersion);
    obj->setProperty("deviceModel", localDeviceModel);
    obj->setProperty("deviceType", "desktop");
    obj->setProperty("fingerprint", localFingerprint);
    obj->setProperty("port", activePort);
    obj->setProperty("protocol", "http");
    obj->setProperty("download", false);
    if (includeAnnounce)
    {
        obj->setProperty("announce", announceFlag);
        obj->setProperty("announcement", announceFlag); // legacy v1 alias compatibility
    }
    return juce::JSON::toString(juce::var(obj.release()), true);
}

void LocalSendManager::announceMulticast()
{
    if (udpSocket == nullptr)
        return;

    const juce::String payload = buildDeviceInfoJson(true, true);
    udpSocket->write(kMulticastAddress, kDefaultPort,
                     payload.toRawUTF8(), static_cast<int>(payload.getNumBytesAsUTF8()));
}

void LocalSendManager::timerCallback()
{
    announceMulticast();

    // Prune stale peers not seen for > 45 seconds
    const auto now = juce::Time::getCurrentTime();
    bool removed = false;
    {
        const juce::ScopedLock sl(peersLock);
        for (auto it = peers.begin(); it != peers.end();)
        {
            if ((now - it->lastSeen).inSeconds() > 45.0)
            {
                it = peers.erase(it);
                removed = true;
            }
            else
            {
                ++it;
            }
        }
    }

    if (removed)
        listeners.call(&LocalSendListener::localSendPeersChanged);
}

std::vector<LocalSendPeer> LocalSendManager::getPeers() const
{
    const juce::ScopedLock sl(peersLock);
    return peers;
}

void LocalSendManager::clearPeers()
{
    {
        const juce::ScopedLock sl(peersLock);
        peers.clear();
    }
    listeners.call(&LocalSendListener::localSendPeersChanged);
}

void LocalSendManager::upsertPeer(const LocalSendPeer& peer)
{
    if (peer.fingerprint.isNotEmpty() && peer.fingerprint == localFingerprint)
        return;
    if (peer.ipAddress.isEmpty())
        return;

    bool changed = false;
    {
        const juce::ScopedLock sl(peersLock);
        bool found = false;
        for (auto& existing : peers)
        {
            if (existing.isSamePeer(peer))
            {
                if (existing.alias != peer.alias || existing.port != peer.port
                    || existing.protocol != peer.protocol || existing.ipAddress != peer.ipAddress)
                {
                    changed = true;
                }
                existing = peer;
                existing.lastSeen = juce::Time::getCurrentTime();
                found = true;
                break;
            }
        }
        if (!found)
        {
            LocalSendPeer copy = peer;
            copy.lastSeen = juce::Time::getCurrentTime();
            peers.push_back(copy);
            changed = true;
        }
    }

    if (changed)
    {
        auto token = aliveToken;
        juce::MessageManager::callAsync([this, token]() {
            if (!token->load(std::memory_order_acquire)) return;
            listeners.call(&LocalSendListener::localSendPeersChanged);
        });
    }
}

void LocalSendManager::replyRegisterToPeer(const juce::String& ipAddress, int port, const juce::String& protocol)
{
    const juce::String scheme = protocol.equalsIgnoreCase("http") ? "http" : "https";
    const juce::String url = scheme + "://" + ipAddress + ":" + juce::String(port) + "/api/localsend/v2/register";
    const juce::String body = buildDeviceInfoJson(false, false);

    auto token = aliveToken;
    juce::Thread::launch([this, token, url, body, ipAddress, port, protocol]() {
        auto res = performJsonPost(url, body, 3);
        if (!token->load(std::memory_order_acquire)) return;
        if (res.statusCode == 200 && res.body.isNotEmpty())
        {
            auto parsed = juce::JSON::parse(res.body);
            if (auto* obj = parsed.getDynamicObject())
            {
                LocalSendPeer p;
                p.alias = obj->getProperty("alias").toString();
                p.ipAddress = ipAddress;
                p.port = obj->hasProperty("port") ? static_cast<int>(obj->getProperty("port")) : port;
                p.protocol = obj->hasProperty("protocol") ? obj->getProperty("protocol").toString() : protocol;
                p.deviceModel = obj->getProperty("deviceModel").toString();
                p.deviceType = obj->getProperty("deviceType").toString();
                p.fingerprint = obj->getProperty("fingerprint").toString();
                if (p.alias.isNotEmpty())
                    upsertPeer(p);
            }
        }
    });
}

void LocalSendManager::run()
{
    char buffer[4096];

    while (!threadShouldExit() && !shouldStop.load())
    {
        if (udpSocket == nullptr)
            break;

        juce::String senderIp;
        int senderPort = 0;
        int bytesRead = udpSocket->read(buffer, sizeof(buffer) - 1, false, senderIp, senderPort);

        if (bytesRead > 0)
        {
            buffer[bytesRead] = '\0';
            juce::String packet = juce::String::fromUTF8(buffer, bytesRead);
            auto parsed = juce::JSON::parse(packet);
            if (auto* obj = parsed.getDynamicObject())
            {
                const juce::String fp = obj->getProperty("fingerprint").toString();
                if (fp == localFingerprint)
                    continue;

                LocalSendPeer peer;
                peer.alias = obj->getProperty("alias").toString();
                peer.ipAddress = senderIp;
                peer.port = obj->hasProperty("port") ? static_cast<int>(obj->getProperty("port")) : kDefaultPort;
                peer.protocol = obj->hasProperty("protocol") ? obj->getProperty("protocol").toString().toLowerCase() : "https";
                peer.deviceModel = obj->getProperty("deviceModel").toString();
                peer.deviceType = obj->getProperty("deviceType").toString();
                peer.fingerprint = fp;

                if (peer.alias.isNotEmpty())
                {
                    upsertPeer(peer);

                    const bool isAnnounce = static_cast<bool>(obj->getProperty("announce"))
                                         || static_cast<bool>(obj->getProperty("announcement"));
                    if (isAnnounce)
                    {
                        replyRegisterToPeer(peer.ipAddress, peer.port, peer.protocol);

                        // Also send a non-announce UDP reply directly to the sender
                        const juce::String replyJson = buildDeviceInfoJson(true, false);
                        udpSocket->write(senderIp, kDefaultPort,
                                         replyJson.toRawUTF8(), static_cast<int>(replyJson.getNumBytesAsUTF8()));
                    }
                }
            }
        }
        else
        {
            juce::Thread::sleep(40);
        }
    }
}

void LocalSendManager::probePeer(const juce::String& ipAddress, int port,
                                 std::function<void(bool success, const juce::String& message)> onFinished)
{
    const juce::String cleanIp = ipAddress.trim();
    if (cleanIp.isEmpty())
    {
        if (onFinished) onFinished(false, "Please enter a valid IP address.");
        return;
    }

    auto token = aliveToken;
    const juce::String registerBody = buildDeviceInfoJson(false, false);

    juce::Thread::launch([this, token, cleanIp, port, registerBody, onFinished]() {
        // Try HTTPS first (official LocalSend default), then HTTP
        const juce::String schemes[] = { "https", "http" };
        for (const auto& scheme : schemes)
        {
            const juce::String regUrl = scheme + "://" + cleanIp + ":" + juce::String(port) + "/api/localsend/v2/register";
            auto res = performJsonPost(regUrl, registerBody, 3);

            if (res.statusCode == 200 && res.body.isNotEmpty())
            {
                auto parsed = juce::JSON::parse(res.body);
                if (auto* obj = parsed.getDynamicObject())
                {
                    LocalSendPeer p;
                    p.alias = obj->getProperty("alias").toString();
                    p.ipAddress = cleanIp;
                    p.port = obj->hasProperty("port") ? static_cast<int>(obj->getProperty("port")) : port;
                    p.protocol = scheme;
                    p.deviceModel = obj->getProperty("deviceModel").toString();
                    p.deviceType = obj->getProperty("deviceType").toString();
                    p.fingerprint = obj->getProperty("fingerprint").toString();
                    if (p.alias.isEmpty()) p.alias = "LocalSend (" + cleanIp + ")";

                    if (!token->load(std::memory_order_acquire)) return;
                    upsertPeer(p);
                    juce::MessageManager::callAsync([token, onFinished, p]() {
                        if (!token->load(std::memory_order_acquire)) return;
                        if (onFinished) onFinished(true, "Connected to " + p.alias);
                    });
                    return;
                }
            }

            // Fallback: GET /info
            const juce::String infoUrl = scheme + "://" + cleanIp + ":" + juce::String(port) + "/api/localsend/v2/info";
            auto infoRes = performHttpGet(infoUrl, 3);
            if (infoRes.statusCode == 200 && infoRes.body.isNotEmpty())
            {
                auto parsed = juce::JSON::parse(infoRes.body);
                if (auto* obj = parsed.getDynamicObject())
                {
                    LocalSendPeer p;
                    p.alias = obj->getProperty("alias").toString();
                    p.ipAddress = cleanIp;
                    p.port = port;
                    p.protocol = scheme;
                    p.deviceModel = obj->getProperty("deviceModel").toString();
                    p.deviceType = obj->getProperty("deviceType").toString();
                    p.fingerprint = obj->getProperty("fingerprint").toString();
                    if (p.alias.isEmpty()) p.alias = "LocalSend (" + cleanIp + ")";

                    if (!token->load(std::memory_order_acquire)) return;
                    upsertPeer(p);
                    juce::MessageManager::callAsync([token, onFinished, p]() {
                        if (!token->load(std::memory_order_acquire)) return;
                        if (onFinished) onFinished(true, "Found " + p.alias);
                    });
                    return;
                }
            }
        }

        if (!token->load(std::memory_order_acquire)) return;
        juce::MessageManager::callAsync([token, onFinished, cleanIp, port]() {
            if (!token->load(std::memory_order_acquire)) return;
            if (onFinished)
                onFinished(false, "No LocalSend device responded at " + cleanIp + ":" + juce::String(port));
        });
    });
}

void LocalSendManager::runHttpServerLoop()
{
    while (!shouldStop.load() && serverRunning.load())
    {
        if (tcpServerSocket == nullptr)
            break;

        auto* client = tcpServerSocket->waitForNextConnection();
        if (client != nullptr)
        {
            const juce::String remoteIp = client->getHostName().trim();
            auto sharedClient = std::shared_ptr<juce::StreamingSocket>(client);
            auto token = aliveToken;
            juce::Thread::launch([this, token, sharedClient, remoteIp]() {
                if (!token->load(std::memory_order_acquire)) return;
                std::unique_ptr<juce::StreamingSocket> localOwned = std::make_unique<juce::StreamingSocket>();
                // Handle directly via raw pointer wrapper
                juce::ignoreUnused(localOwned);
                // Inline handling on sharedClient
                if (remoteIp.isNotEmpty() && !isPrivateLanIp(remoteIp))
                {
                    sendHttpResponse(*sharedClient, 403, "Forbidden", "application/json", "{\"error\":\"LAN only\"}");
                    return;
                }

                // Read HTTP headers
                juce::MemoryBlock headerBlock;
                char buf[4096];
                int headerEndPos = -1;
                const auto deadline = juce::Time::getMillisecondCounter() + 10000u;

                while (headerEndPos < 0 && juce::Time::getMillisecondCounter() < deadline)
                {
                    if (sharedClient->waitUntilReady(true, 100) <= 0)
                        continue;
                    int bytesRead = sharedClient->read(buf, sizeof(buf), false);
                    if (bytesRead <= 0) break;
                    headerBlock.append(buf, static_cast<size_t>(bytesRead));

                    const char* data = static_cast<const char*>(headerBlock.getData());
                    int sz = static_cast<int>(headerBlock.getSize());
                    for (int i = 0; i <= sz - 4; ++i)
                    {
                        if (data[i] == '\r' && data[i + 1] == '\n' && data[i + 2] == '\r' && data[i + 3] == '\n')
                        {
                            headerEndPos = i + 4;
                            break;
                        }
                    }
                    if (headerBlock.getSize() > 65536) break;
                }
                if (headerEndPos < 0) return;

                juce::String headerStr(static_cast<const char*>(headerBlock.getData()), static_cast<size_t>(headerEndPos));
                auto lines = juce::StringArray::fromLines(headerStr);
                if (lines.isEmpty()) return;

                auto reqTokens = juce::StringArray::fromTokens(lines[0], " ", "");
                if (reqTokens.size() < 2) return;

                const juce::String method = reqTokens[0].toUpperCase();
                const juce::String pathAndQuery = reqTokens[1];
                const juce::String path = pathAndQuery.upToFirstOccurrenceOf("?", false, false);
                const juce::String query = pathAndQuery.containsChar('?')
                    ? pathAndQuery.fromFirstOccurrenceOf("?", false, false) : juce::String();

                juce::int64 contentLength = -1;
                for (const auto& line : lines)
                {
                    if (line.startsWithIgnoreCase("Content-Length:"))
                        contentLength = line.fromFirstOccurrenceOf(":", false, false).trim().getLargeIntValue();
                }

                // Helper to read small JSON request body
                auto readSmallBody = [&]() -> juce::String {
                    juce::MemoryBlock bodyBlock;
                    int extra = static_cast<int>(headerBlock.getSize()) - headerEndPos;
                    if (extra > 0)
                        bodyBlock.append(static_cast<const char*>(headerBlock.getData()) + headerEndPos, static_cast<size_t>(extra));

                    const auto bodyDeadline = juce::Time::getMillisecondCounter() + 10000u;
                    while (contentLength >= 0 && static_cast<juce::int64>(bodyBlock.getSize()) < contentLength
                           && juce::Time::getMillisecondCounter() < bodyDeadline)
                    {
                        if (sharedClient->waitUntilReady(true, 100) <= 0) continue;
                        int toRead = static_cast<int>(std::min<juce::int64>(sizeof(buf), contentLength - static_cast<juce::int64>(bodyBlock.getSize())));
                        int n = sharedClient->read(buf, toRead, false);
                        if (n <= 0) break;
                        bodyBlock.append(buf, static_cast<size_t>(n));
                    }
                    return juce::String::fromUTF8(static_cast<const char*>(bodyBlock.getData()),
                                                  static_cast<int>(bodyBlock.getSize()));
                };

                // ── GET /api/localsend/v2/info ──
                if (method == "GET" && (path == "/api/localsend/v2/info" || path == "/api/localsend/v1/info"))
                {
                    sendHttpResponse(*sharedClient, 200, "OK", "application/json", buildDeviceInfoJson(false, false));
                    return;
                }

                // ── POST /api/localsend/v2/register ──
                if (method == "POST" && (path == "/api/localsend/v2/register" || path == "/api/localsend/v1/register"))
                {
                    const auto body = readSmallBody();
                    if (auto* obj = juce::JSON::parse(body).getDynamicObject())
                    {
                        LocalSendPeer p;
                        p.alias = obj->getProperty("alias").toString();
                        p.ipAddress = remoteIp;
                        p.port = obj->hasProperty("port") ? static_cast<int>(obj->getProperty("port")) : kDefaultPort;
                        p.protocol = obj->hasProperty("protocol") ? obj->getProperty("protocol").toString().toLowerCase() : "https";
                        p.deviceModel = obj->getProperty("deviceModel").toString();
                        p.deviceType = obj->getProperty("deviceType").toString();
                        p.fingerprint = obj->getProperty("fingerprint").toString();
                        if (p.alias.isNotEmpty())
                            upsertPeer(p);
                    }
                    sendHttpResponse(*sharedClient, 200, "OK", "application/json", buildDeviceInfoJson(false, false));
                    return;
                }

                // ── POST /api/localsend/v2/prepare-upload ──
                if (method == "POST" && (path == "/api/localsend/v2/prepare-upload" || path == "/api/localsend/v1/send-request"))
                {
                    if (!autoAcceptIncoming.load())
                    {
                        sendHttpResponse(*sharedClient, 403, "Forbidden", "application/json", "{\"message\":\"Rejected by receiver\"}");
                        return;
                    }

                    const auto body = readSmallBody();
                    auto parsed = juce::JSON::parse(body);
                    auto* root = parsed.getDynamicObject();
                    if (root == nullptr)
                    {
                        sendHttpResponse(*sharedClient, 400, "Bad Request", "application/json", "{\"message\":\"Invalid JSON\"}");
                        return;
                    }

                    UploadSession session;
                    session.sessionId = generateRandomId(24);
                    session.createdAt = juce::Time::getCurrentTime();
                    if (auto* infoObj = root->getProperty("info").getDynamicObject())
                    {
                        session.senderAlias = infoObj->getProperty("alias").toString();
                        // Also add sender to discovered peers list
                        LocalSendPeer p;
                        p.alias = session.senderAlias;
                        p.ipAddress = remoteIp;
                        p.port = infoObj->hasProperty("port") ? static_cast<int>(infoObj->getProperty("port")) : kDefaultPort;
                        p.protocol = infoObj->hasProperty("protocol") ? infoObj->getProperty("protocol").toString().toLowerCase() : "https";
                        p.deviceModel = infoObj->getProperty("deviceModel").toString();
                        p.deviceType = infoObj->getProperty("deviceType").toString();
                        p.fingerprint = infoObj->getProperty("fingerprint").toString();
                        if (p.alias.isNotEmpty())
                            upsertPeer(p);
                    }

                    auto filesRespObj = std::make_unique<juce::DynamicObject>();
                    if (auto* filesObj = root->getProperty("files").getDynamicObject())
                    {
                        for (const auto& prop : filesObj->getProperties())
                        {
                            const juce::String fileId = prop.name.toString();
                            if (auto* meta = prop.value.getDynamicObject())
                            {
                                UploadSessionFile f;
                                f.fileId = fileId;
                                f.fileName = meta->getProperty("fileName").toString();
                                f.expectedSize = static_cast<juce::int64>(meta->getProperty("size"));
                                f.token = generateRandomId(24);
                                session.files[fileId] = f;
                                filesRespObj->setProperty(fileId, f.token);
                            }
                        }
                    }

                    {
                        const juce::ScopedLock sl(sessionsLock);
                        activeSessions[session.sessionId] = session;
                    }

                    auto respObj = std::make_unique<juce::DynamicObject>();
                    respObj->setProperty("sessionId", session.sessionId);
                    respObj->setProperty("files", juce::var(filesRespObj.release()));
                    sendHttpResponse(*sharedClient, 200, "OK", "application/json",
                                     juce::JSON::toString(juce::var(respObj.release()), true));
                    return;
                }

                // ── POST /api/localsend/v2/upload ──
                if (method == "POST" && (path == "/api/localsend/v2/upload" || path == "/api/localsend/v1/send"))
                {
                    const juce::String sessionId = readQueryParam(query, "sessionId");
                    const juce::String fileId = readQueryParam(query, "fileId");
                    const juce::String reqToken = readQueryParam(query, "token");

                    juce::String fileName;
                    juce::String senderAlias = "LocalSend Peer";
                    bool valid = false;
                    {
                        const juce::ScopedLock sl(sessionsLock);
                        auto sit = activeSessions.find(sessionId);
                        if (sit != activeSessions.end())
                        {
                            auto fit = sit->second.files.find(fileId);
                            if (fit != sit->second.files.end() && fit->second.token == reqToken)
                            {
                                valid = true;
                                fileName = fit->second.fileName;
                                senderAlias = sit->second.senderAlias;
                            }
                        }
                    }

                    if (!valid)
                    {
                        sendHttpResponse(*sharedClient, 403, "Forbidden", "application/json", "{\"message\":\"Invalid session or token\"}");
                        return;
                    }

                    auto destDir = getReceiveDirectory();
                    auto destFile = makeUniqueDestinationFile(destDir, fileName);
                    std::unique_ptr<juce::FileOutputStream> fos(destFile.createOutputStream());
                    if (fos == nullptr || !fos->openedOk())
                    {
                        sendHttpResponse(*sharedClient, 500, "Internal Server Error", "application/json", "{\"message\":\"Failed to open output file\"}");
                        return;
                    }

                    int extraBytes = static_cast<int>(headerBlock.getSize()) - headerEndPos;
                    if (extraBytes > 0)
                        fos->write(static_cast<const char*>(headerBlock.getData()) + headerEndPos, static_cast<size_t>(extraBytes));

                    juce::int64 totalReceived = extraBytes;
                    char fileBuf[32768];
                    const auto uploadDeadline = juce::Time::getMillisecondCounter() + 180000u;

                    while ((contentLength < 0 || totalReceived < contentLength)
                           && juce::Time::getMillisecondCounter() < uploadDeadline)
                    {
                        int toRead = sizeof(fileBuf);
                        if (contentLength > 0)
                            toRead = static_cast<int>(std::min<juce::int64>(toRead, contentLength - totalReceived));
                        int n = sharedClient->read(fileBuf, toRead, false);
                        if (n <= 0) break;
                        fos->write(fileBuf, static_cast<size_t>(n));
                        totalReceived += n;
                    }

                    fos->flush();
                    fos.reset();

                    {
                        const juce::ScopedLock sl(sessionsLock);
                        auto sit = activeSessions.find(sessionId);
                        if (sit != activeSessions.end())
                        {
                            auto fit = sit->second.files.find(fileId);
                            if (fit != sit->second.files.end())
                                fit->second.completed = true;
                        }
                    }

                    sendHttpResponse(*sharedClient, 200, "OK", "application/json", "{\"status\":\"ok\"}");

                    juce::MessageManager::callAsync([this, token, destFile, senderAlias]() {
                        if (!token->load(std::memory_order_acquire)) return;
                        listeners.call(&LocalSendListener::localSendFileReceived, destFile, senderAlias);
                    });
                    return;
                }

                // ── POST /api/localsend/v2/cancel ──
                if (method == "POST" && path == "/api/localsend/v2/cancel")
                {
                    const juce::String sessionId = readQueryParam(query, "sessionId");
                    {
                        const juce::ScopedLock sl(sessionsLock);
                        activeSessions.erase(sessionId);
                    }
                    sendHttpResponse(*sharedClient, 200, "OK", "application/json", "{}");
                    return;
                }

                sendHttpResponse(*sharedClient, 404, "Not Found", "application/json", "{\"message\":\"Not found\"}");
            });
        }
        else
        {
            juce::Thread::sleep(30);
        }
    }
}

void LocalSendManager::handleHttpClient(std::unique_ptr<juce::StreamingSocket>, const juce::String&)
{
    // Handled inline on detached worker thread in runHttpServerLoop
}

void LocalSendManager::sendHttpResponse(juce::StreamingSocket& socket, int statusCode, const juce::String& statusText,
                                        const juce::String& contentType, const juce::String& body)
{
    juce::String resp = "HTTP/1.1 " + juce::String(statusCode) + " " + statusText + "\r\n"
                      + "Content-Type: " + contentType + "\r\n"
                      + "Content-Length: " + juce::String(body.getNumBytesAsUTF8()) + "\r\n"
                      + "Connection: close\r\n\r\n"
                      + body;
    socket.write(resp.toRawUTF8(), static_cast<int>(resp.getNumBytesAsUTF8()));
}

LocalSendManager::HttpResult LocalSendManager::performHttpGet(const juce::String& url, int timeoutSeconds)
{
    HttpResult result;
    juce::String scheme, host, pathAndQuery;
    int port = 0;
    if (!parseUrlComponents(url, scheme, host, port, pathAndQuery))
    {
        result.error = "Invalid URL";
        return result;
    }

    if (scheme == "http")
    {
        juce::StreamingSocket sock;
        if (!sock.connect(host, port, timeoutSeconds * 1000))
        {
            result.error = "Connection failed";
            return result;
        }
        juce::String req = "GET " + pathAndQuery + " HTTP/1.1\r\n"
                         + "Host: " + host + ":" + juce::String(port) + "\r\n"
                         + "Connection: close\r\n\r\n";
        sock.write(req.toRawUTF8(), static_cast<int>(req.getNumBytesAsUTF8()));
        readHttpResponseFromSocket(sock, timeoutSeconds * 1000, result.statusCode, result.body);
        return result;
    }

    // HTTPS (self-signed cert) via system curl -k
    juce::StringArray args;
    args.add(findCurlExecutable());
    args.add("-sS");
    args.add("-k");
    args.add("--max-time");
    args.add(juce::String(timeoutSeconds));
    args.add("-w");
    args.add("\n__STATUS__:%{http_code}");
    args.add(url);
    runCurlCommand(args, (timeoutSeconds + 2) * 1000, result.statusCode, result.body, result.error);
    return result;
}

LocalSendManager::HttpResult LocalSendManager::performJsonPost(const juce::String& url, const juce::String& jsonBody, int timeoutSeconds)
{
    HttpResult result;
    juce::String scheme, host, pathAndQuery;
    int port = 0;
    if (!parseUrlComponents(url, scheme, host, port, pathAndQuery))
    {
        result.error = "Invalid URL";
        return result;
    }

    if (scheme == "http")
    {
        juce::StreamingSocket sock;
        if (!sock.connect(host, port, timeoutSeconds * 1000))
        {
            result.error = "Connection failed";
            return result;
        }
        juce::String req = "POST " + pathAndQuery + " HTTP/1.1\r\n"
                         + "Host: " + host + ":" + juce::String(port) + "\r\n"
                         + "Content-Type: application/json\r\n"
                         + "Content-Length: " + juce::String(jsonBody.getNumBytesAsUTF8()) + "\r\n"
                         + "Connection: close\r\n\r\n"
                         + jsonBody;
        sock.write(req.toRawUTF8(), static_cast<int>(req.getNumBytesAsUTF8()));
        readHttpResponseFromSocket(sock, timeoutSeconds * 1000, result.statusCode, result.body);
        return result;
    }

    // Write JSON body to temp file so quoting/escaping across OSes is always safe
    auto tempJson = juce::File::createTempFile("owmb_ls_req_");
    tempJson.replaceWithText(jsonBody, false, false, nullptr);

    juce::StringArray args;
    args.add(findCurlExecutable());
    args.add("-sS");
    args.add("-k");
    args.add("-X");
    args.add("POST");
    args.add("-H");
    args.add("Content-Type: application/json");
    args.add("--data-binary");
    args.add("@" + tempJson.getFullPathName());
    args.add("--max-time");
    args.add(juce::String(timeoutSeconds));
    args.add("-w");
    args.add("\n__STATUS__:%{http_code}");
    args.add(url);

    runCurlCommand(args, (timeoutSeconds + 2) * 1000, result.statusCode, result.body, result.error);
    tempJson.deleteFile();
    return result;
}

LocalSendManager::HttpResult LocalSendManager::performFileUpload(const juce::String& url, const juce::File& file,
                                                                 const juce::String& contentType,
                                                                 const std::function<void(float)>& onProgress,
                                                                 int timeoutSeconds)
{
    HttpResult result;
    juce::String scheme, host, pathAndQuery;
    int port = 0;
    if (!parseUrlComponents(url, scheme, host, port, pathAndQuery))
    {
        result.error = "Invalid URL";
        return result;
    }

    if (scheme == "http")
    {
        juce::StreamingSocket sock;
        if (!sock.connect(host, port, 10000))
        {
            result.error = "Connection failed";
            return result;
        }

        const juce::int64 fileSize = file.getSize();
        juce::String header = "POST " + pathAndQuery + " HTTP/1.1\r\n"
                            + "Host: " + host + ":" + juce::String(port) + "\r\n"
                            + "Content-Type: " + contentType + "\r\n"
                            + "Content-Length: " + juce::String(fileSize) + "\r\n"
                            + "Connection: close\r\n\r\n";
        sock.write(header.toRawUTF8(), static_cast<int>(header.getNumBytesAsUTF8()));

        std::unique_ptr<juce::FileInputStream> fis(file.createInputStream());
        if (fis == nullptr || !fis->openedOk())
        {
            result.error = "Could not open file for reading.";
            return result;
        }

        char buf[32768];
        juce::int64 sent = 0;
        while (!fis->isExhausted())
        {
            int n = fis->read(buf, sizeof(buf));
            if (n <= 0) break;
            int written = 0;
            while (written < n)
            {
                int w = sock.write(buf + written, n - written);
                if (w <= 0)
                {
                    result.error = "Connection lost while uploading.";
                    return result;
                }
                written += w;
            }
            sent += n;
            if (onProgress && fileSize > 0)
                onProgress(juce::jlimit(0.0f, 1.0f, static_cast<float>(sent) / static_cast<float>(fileSize)));
        }

        readHttpResponseFromSocket(sock, 15000, result.statusCode, result.body);
        return result;
    }

    // HTTPS upload via system curl -k
    if (onProgress) onProgress(0.25f);
    juce::StringArray args;
    args.add(findCurlExecutable());
    args.add("-sS");
    args.add("-k");
    args.add("-X");
    args.add("POST");
    args.add("-H");
    args.add("Content-Type: " + contentType);
    args.add("--data-binary");
    args.add("@" + file.getFullPathName());
    args.add("--max-time");
    args.add(juce::String(timeoutSeconds));
    args.add("-w");
    args.add("\n__STATUS__:%{http_code}");
    args.add(url);

    runCurlCommand(args, (timeoutSeconds + 5) * 1000, result.statusCode, result.body, result.error);
    if (onProgress && result.statusCode == 200)
        onProgress(1.0f);
    return result;
}

void LocalSendManager::sendFileToPeer(const LocalSendPeer& peer,
                                      const juce::File& file,
                                      const juce::String& pin,
                                      std::function<void(float progress)> onProgress,
                                      std::function<void(bool success, const juce::String& message)> onFinished)
{
    if (!file.existsAsFile())
    {
        if (onFinished) onFinished(false, "Selected file does not exist.");
        return;
    }

    auto token = aliveToken;
    const juce::String scheme = peer.protocol.equalsIgnoreCase("http") ? "http" : "https";
    const juce::String baseUrl = scheme + "://" + peer.ipAddress + ":" + juce::String(peer.port);
    const juce::String infoJson = buildDeviceInfoJson(false, false);

    juce::Thread::launch([token, peer, file, pin, baseUrl, infoJson, onProgress, onFinished]() {
        // Build prepare-upload JSON
        const juce::String fileId = generateRandomId(16);
        auto root = std::make_unique<juce::DynamicObject>();
        root->setProperty("info", juce::JSON::parse(infoJson));

        auto filesObj = std::make_unique<juce::DynamicObject>();
        auto meta = std::make_unique<juce::DynamicObject>();
        meta->setProperty("id", fileId);
        meta->setProperty("fileName", file.getFileName());
        meta->setProperty("size", static_cast<juce::int64>(file.getSize()));
        meta->setProperty("fileType", guessMimeType(file));
        filesObj->setProperty(fileId, juce::var(meta.release()));
        root->setProperty("files", juce::var(filesObj.release()));

        juce::String prepareUrl = baseUrl + "/api/localsend/v2/prepare-upload";
        if (pin.trim().isNotEmpty())
            prepareUrl += "?pin=" + juce::URL::addEscapeChars(pin.trim(), true);

        juce::MessageManager::callAsync([token, onProgress]() {
            if (!token->load(std::memory_order_acquire)) return;
            if (onProgress) onProgress(0.08f);
        });

        // Wait up to 60s for the user on the phone to tap Accept
        auto prepRes = performJsonPost(prepareUrl, juce::JSON::toString(juce::var(root.release()), true), 60);
        if (!token->load(std::memory_order_acquire)) return;

        if (prepRes.statusCode == 401)
        {
            juce::MessageManager::callAsync([token, onFinished]() {
                if (!token->load(std::memory_order_acquire)) return;
                if (onFinished) onFinished(false, "PIN required or incorrect PIN.");
            });
            return;
        }
        if (prepRes.statusCode == 403)
        {
            juce::MessageManager::callAsync([token, onFinished]() {
                if (!token->load(std::memory_order_acquire)) return;
                if (onFinished) onFinished(false, "Transfer rejected on recipient device.");
            });
            return;
        }
        if (prepRes.statusCode == 429)
        {
            juce::MessageManager::callAsync([token, onFinished]() {
                if (!token->load(std::memory_order_acquire)) return;
                if (onFinished) onFinished(false, "Recipient is busy with another transfer.");
            });
            return;
        }
        if (prepRes.statusCode != 200)
        {
            juce::String errMsg = prepRes.error.isNotEmpty()
                ? prepRes.error
                : ("Prepare failed (HTTP " + juce::String(prepRes.statusCode) + ")");
            juce::MessageManager::callAsync([token, onFinished, errMsg]() {
                if (!token->load(std::memory_order_acquire)) return;
                if (onFinished) onFinished(false, errMsg);
            });
            return;
        }

        auto parsed = juce::JSON::parse(prepRes.body);
        auto* respObj = parsed.getDynamicObject();
        if (respObj == nullptr)
        {
            juce::MessageManager::callAsync([token, onFinished]() {
                if (!token->load(std::memory_order_acquire)) return;
                if (onFinished) onFinished(false, "Invalid response from recipient.");
            });
            return;
        }

        const juce::String sessionId = respObj->getProperty("sessionId").toString();
        juce::String uploadToken;
        if (auto* fMap = respObj->getProperty("files").getDynamicObject())
            uploadToken = fMap->getProperty(fileId).toString();

        if (sessionId.isEmpty() || uploadToken.isEmpty())
        {
            juce::MessageManager::callAsync([token, onFinished]() {
                if (!token->load(std::memory_order_acquire)) return;
                if (onFinished) onFinished(false, "Recipient did not accept this file.");
            });
            return;
        }

        juce::String uploadUrl = baseUrl + "/api/localsend/v2/upload"
            + "?sessionId=" + juce::URL::addEscapeChars(sessionId, true)
            + "&fileId=" + juce::URL::addEscapeChars(fileId, true)
            + "&token=" + juce::URL::addEscapeChars(uploadToken, true);
        if (pin.trim().isNotEmpty())
            uploadUrl += "&pin=" + juce::URL::addEscapeChars(pin.trim(), true);

        auto upRes = performFileUpload(uploadUrl, file, guessMimeType(file),
            [token, onProgress](float p) {
                juce::MessageManager::callAsync([token, onProgress, p]() {
                    if (!token->load(std::memory_order_acquire)) return;
                    if (onProgress) onProgress(0.10f + 0.90f * p);
                });
            }, 180);

        if (!token->load(std::memory_order_acquire)) return;

        if (upRes.statusCode == 200)
        {
            juce::MessageManager::callAsync([token, onFinished, peer, file]() {
                if (!token->load(std::memory_order_acquire)) return;
                if (onFinished) onFinished(true, "Sent " + file.getFileName() + " to " + peer.alias);
            });
        }
        else
        {
            juce::String errMsg = upRes.error.isNotEmpty()
                ? upRes.error
                : ("Upload failed (HTTP " + juce::String(upRes.statusCode) + ")");
            juce::MessageManager::callAsync([token, onFinished, errMsg]() {
                if (!token->load(std::memory_order_acquire)) return;
                if (onFinished) onFinished(false, errMsg);
            });
        }
    });
}

void LocalSendManager::addListener(LocalSendListener* listener)
{
    listeners.add(listener);
}

void LocalSendManager::removeListener(LocalSendListener* listener)
{
    listeners.remove(listener);
}

} // namespace openwav
