#include "HandLink.h"

#include "WebSocketUtil.h"

#include <cerrno>

namespace drift
{
static constexpr int kFirstPort = 47800, kPortTries = 24;

static const char* mimeFor (const juce::String& path)
{
    if (path.endsWithIgnoreCase (".html")) return "text/html; charset=utf-8";
    if (path.endsWithIgnoreCase (".js") || path.endsWithIgnoreCase (".mjs")) return "text/javascript; charset=utf-8";
    if (path.endsWithIgnoreCase (".css")) return "text/css; charset=utf-8";
    if (path.endsWithIgnoreCase (".wasm")) return "application/wasm";
    if (path.endsWithIgnoreCase (".json")) return "application/json";
    return "application/octet-stream";
}

class HandLink::Client : public juce::Thread
{
public:
    Client (HandLink& o, juce::StreamingSocket* s) : juce::Thread ("Drift link client"), owner (o), socket (s) {}

    ~Client() override
    {
        signalThreadShouldExit();
        socket->close();
        stopThread (2000);
    }

    void run() override
    {
        serve();
        socket->close(); // tells the browser this response or session is over
    }

private:
    HandLink& owner;
    std::unique_ptr<juce::StreamingSocket> socket;

    void serve()
    {
        juce::String method, path;
        juce::StringPairArray headers;
        if (! readRequest (method, path, headers))
            return;

        // Only pages this server served may talk to it (blocks other sites and DNS rebinding).
        const auto host = headers["host"];
        const auto self1 = "127.0.0.1:" + juce::String (owner.port), self2 = "localhost:" + juce::String (owner.port);
        if (host != self1 && host != self2)
            return respond ("403 Forbidden", "text/plain", "Forbidden");

        if (headers["upgrade"].equalsIgnoreCase ("websocket"))
        {
            const auto origin = headers["origin"];
            if (origin != "http://" + self1 && origin != "http://" + self2)
                return respond ("403 Forbidden", "text/plain", "Forbidden");
            const auto accept = webSocketAccept (headers["sec-websocket-key"].toStdString());
            const juce::String reply = "HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Accept: "
                                       + juce::String (accept) + "\r\n\r\n";
            if (! writeAll (reply.toRawUTF8(), (int) reply.getNumBytesAsUTF8()))
                return;
            owner.wsClients++;
            serveWebSocket();
            owner.wsClients--;
            return;
        }

        if (method != "GET")
            return respond ("405 Method Not Allowed", "text/plain", "Method not allowed");
        if (path == "/status")
            return respond ("200 OK", "application/json", owner.state());
        serveFile (path);
    }

    bool readExact (void* dest, int size)
    {
        auto* p = static_cast<char*> (dest);
        int idle = 0;
        while (size > 0 && ! threadShouldExit())
        {
            const int ready = socket->waitUntilReady (true, 250);
            if (ready < 0) return false;
            if (ready == 0) { if (++idle > 240) return false; continue; } // a minute of silence
            const int got = socket->read (p, size, false);
            if (got <= 0) return false;
            idle = 0;
            p += got;
            size -= got;
        }
        return size == 0;
    }

    bool writeAll (const void* data, int size)
    {
        auto* p = static_cast<const char*> (data);
        int stalls = 0;
        while (size > 0 && ! threadShouldExit())
        {
            // The socket may be non-blocking: wait until it can take more instead of giving up.
            const int ready = socket->waitUntilReady (false, 250);
            if (ready < 0) return false;
            if (ready == 0) { if (++stalls > 120) return false; continue; }
            const int sent = socket->write (p, std::min (size, 1 << 16));
            if (sent < 0 && (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR)) continue;
            if (sent <= 0) return false;
            stalls = 0;
            p += sent;
            size -= sent;
        }
        return size == 0;
    }

    bool readRequest (juce::String& method, juce::String& path, juce::StringPairArray& headers)
    {
        char buffer[8192];
        int length = 0;
        while (length < (int) sizeof (buffer) - 1)
        {
            if (! readExact (buffer + length, 1))
                return false;
            ++length;
            if (length >= 4 && std::memcmp (buffer + length - 4, "\r\n\r\n", 4) == 0)
                break;
        }
        buffer[length] = 0;
        juce::StringArray lines;
        lines.addLines (juce::String::fromUTF8 (buffer, length));
        if (lines.isEmpty())
            return false;
        const auto first = juce::StringArray::fromTokens (lines[0], " ", "");
        if (first.size() < 2)
            return false;
        method = first[0];
        path = first[1].upToFirstOccurrenceOf ("?", false, false);
        for (int i = 1; i < lines.size(); ++i)
            if (lines[i].contains (":"))
                headers.set (lines[i].upToFirstOccurrenceOf (":", false, false).trim().toLowerCase(),
                             lines[i].fromFirstOccurrenceOf (":", false, false).trim());
        return true;
    }

    void respond (const char* status, const char* type, const juce::String& body)
    {
        const juce::String head = "HTTP/1.1 " + juce::String (status) + "\r\nContent-Type: " + type + "\r\nContent-Length: "
                                  + juce::String ((int) body.getNumBytesAsUTF8()) + "\r\nConnection: close\r\n\r\n";
        writeAll (head.toRawUTF8(), (int) head.getNumBytesAsUTF8());
        writeAll (body.toRawUTF8(), (int) body.getNumBytesAsUTF8());
    }

    void serveFile (juce::String path)
    {
        if (path == "/")
            path = "/index.html";
        const auto file = owner.root.getChildFile (juce::URL::removeEscapeChars (path.substring (1)));
        if (path.contains ("..") || ! file.isAChildOf (owner.root) || ! file.existsAsFile())
            return respond ("404 Not Found", "text/plain", "Not found");
        juce::MemoryBlock data;
        if (! file.loadFileAsData (data))
            return respond ("500 Internal Server Error", "text/plain", "Could not read file");
        const juce::String head = "HTTP/1.1 200 OK\r\nContent-Type: " + juce::String (mimeFor (path)) + "\r\nContent-Length: "
                                  + juce::String ((juce::int64) data.getSize()) + "\r\nCache-Control: no-cache\r\nConnection: close\r\n\r\n";
        if (writeAll (head.toRawUTF8(), (int) head.getNumBytesAsUTF8()))
            writeAll (data.getData(), (int) data.getSize());
    }

    bool sendText (const juce::String& text)
    {
        const int size = (int) text.getNumBytesAsUTF8();
        uint8_t head[4] = { 0x81, 0, 0, 0 };
        int headSize = 2;
        if (size < 126)
            head[1] = (uint8_t) size;
        else
        {
            head[1] = 126;
            head[2] = (uint8_t) (size >> 8);
            head[3] = (uint8_t) size;
            headSize = 4;
        }
        return size < 65536 && writeAll (head, headSize) && writeAll (text.toRawUTF8(), size);
    }

    void serveWebSocket()
    {
        while (! threadShouldExit())
        {
            uint8_t head[2];
            if (! readExact (head, 2))
                return;
            const int opcode = head[0] & 0x0f;
            const bool masked = (head[1] & 0x80) != 0;
            int size = head[1] & 0x7f;
            if (size == 126)
            {
                uint8_t ext[2];
                if (! readExact (ext, 2)) return;
                size = (ext[0] << 8) | ext[1];
            }
            char payload[2049];
            uint8_t mask[4] = {};
            if (size > 2048 || ! masked || ! readExact (mask, 4) || ! readExact (payload, size))
                return; // browsers always mask; anything else is not our tracker page
            for (int i = 0; i < size; ++i)
                payload[i] = (char) ((uint8_t) payload[i] ^ mask[i & 3]);
            payload[size] = 0;

            if (opcode == 8)
                return;
            if (opcode == 9)
            {
                const uint8_t pong[2] = { 0x8a, 0 };
                if (! writeAll (pong, 2)) return;
            }
            else if (opcode == 1)
            {
                Point pts[kMaxHands];
                const int n = parseHands (payload, pts, 2);
                if (n >= 0)
                    owner.hub.push (HandHub::browser, pts, n, juce::Time::getMillisecondCounterHiRes());
                else if (payload[0] == '?' && ! sendText (owner.state()))
                    return;
            }
        }
    }
};

HandLink::HandLink (HandHub& h, juce::File r, std::function<juce::String()> s)
    : juce::Thread ("Drift link"), hub (h), root (std::move (r)), state (std::move (s))
{
    for (int i = 0; i < kPortTries && port == 0; ++i)
        if (listener.createListener (kFirstPort + i, "127.0.0.1"))
            port = kFirstPort + i;
    if (port != 0)
        startThread();
}

HandLink::~HandLink()
{
    signalThreadShouldExit();
    listener.close();
    stopThread (2000);
    clients.clear();
}

void HandLink::run()
{
    while (! threadShouldExit())
    {
        if (auto* connection = listener.waitForNextConnection())
        {
            if (threadShouldExit())
            {
                delete connection;
                break;
            }
            for (int i = clients.size(); --i >= 0;)
                if (! clients.getUnchecked (i)->isThreadRunning())
                    clients.remove (i);
            if (clients.size() >= 16)
            {
                delete connection;
                continue;
            }
            clients.add (new Client (*this, connection))->startThread();
        }
        else if (! threadShouldExit())
        {
            wait (50);
        }
    }
}
} // namespace drift
