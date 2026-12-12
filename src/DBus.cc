#include <ctype.h>
#include <errno.h>
#include <stddef.h>
#include <fcntl.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>
#include "DBus.h"

#define MAX_MESSAGE (32 * 1024 * 1024)
#define MAX_DEPTH 32

/* ---- values ---- */

Value Value::Str(const std::string &s) { Value x; x.type = 's'; x.s = s; return x; }
Value Value::Path(const std::string &s) { Value x; x.type = 'o'; x.s = s; return x; }
Value Value::U32(unsigned int n) { Value x; x.type = 'u'; x.n = n; return x; }
Value Value::I32(int n) { Value x; x.type = 'i'; x.n = n; return x; }
Value Value::Flag(bool b) { Value x; x.type = 'b'; x.n = b ? 1 : 0; return x; }
Value Value::Byte(int b) { Value x; x.type = 'y'; x.n = b & 255; return x; }
Value Value::Variant(const Value &inner) { Value x; x.type = 'v'; x.v.push_back(inner); return x; }
Value Value::Array(const std::string &elemSig) { Value x; x.type = 'a'; x.elem = elemSig; return x; }
Value Value::Struct() { Value x; x.type = '('; return x; }

Value Value::Entry(const Value &key, const Value &value)
{
    Value x;
    x.type = '{';
    x.v.push_back(key);
    x.v.push_back(value);
    return x;
}

std::string Value::signature() const
{
    switch (type)
    {
    case 'a': return "a" + elem;
    case '(':
    {
        std::string sig = "(";
        for (size_t i = 0; i < v.size(); i++) sig += v[i].signature();
        return sig + ")";
    }
    case '{': return "{" + (v.size() > 1 ? v[0].signature() + v[1].signature() : std::string()) + "}";
    default: return std::string(1, type);
    }
}

const Value *Value::find(const std::string &key) const
{
    const Value &list = inner();
    if (list.type != 'a') return NULL;
    for (size_t i = 0; i < list.v.size(); i++)
        if (list.v[i].type == '{' && list.v[i].v.size() == 2 && list.v[i].v[0].s == key)
            return &list.v[i].v[1].inner();
    return NULL;
}

bool Value::isInt() const
{
    return type == 'y' || type == 'b' || type == 'n' || type == 'q' || type == 'i' || type == 'u'
            || type == 'x' || type == 't';
}

/* ---- wire format ---- */

static int alignOf(char t)
{
    switch (t)
    {
    case 'n': case 'q': return 2;
    case 'b': case 'i': case 'u': case 's': case 'o': case 'a': return 4;
    case 'x': case 't': case 'd': case '(': case '{': return 8;
    default: return 1;
    }
}

static void align(std::string &b, int n)
{
    while (b.size() % n) b.push_back('\0');
}

static void put(std::string &b, unsigned long long v, int bytes)
{
    for (int i = 0; i < bytes; i++) b.push_back((char)((v >> (8 * i)) & 255));
}

static void encode(std::string &b, const Value &x)
{
    switch (x.type)
    {
    case 'y': b.push_back((char)x.n); break;
    case 'b': align(b, 4); put(b, x.n ? 1 : 0, 4); break;
    case 'n': case 'q': align(b, 2); put(b, x.n, 2); break;
    case 'i': case 'u': align(b, 4); put(b, x.n, 4); break;
    case 'x': case 't': align(b, 8); put(b, x.n, 8); break;
    case 'd':
    {
        align(b, 8);
        unsigned long long bits;
        memcpy(&bits, &x.d, 8);
        put(b, bits, 8);
        break;
    }
    case 's': case 'o':
        align(b, 4);
        put(b, x.s.size(), 4);
        b += x.s;
        b.push_back('\0');
        break;
    case 'g':
        b.push_back((char)x.s.size());
        b += x.s;
        b.push_back('\0');
        break;
    case 'v':
    {
        if (x.v.empty()) { b.push_back('\0'); b.push_back('\0'); break; }
        std::string sig = x.v[0].signature();
        b.push_back((char)sig.size());
        b += sig;
        b.push_back('\0');
        encode(b, x.v[0]);
        break;
    }
    case 'a':
    {
        align(b, 4);
        size_t at = b.size();
        put(b, 0, 4);
        align(b, x.elem.empty() ? 1 : alignOf(x.elem[0]));
        size_t start = b.size();
        if (x.elem == "y") b += x.s;
        for (size_t i = 0; i < x.v.size(); i++) encode(b, x.v[i]);
        unsigned long long len = b.size() - start;
        for (int i = 0; i < 4; i++) b[at + i] = (char)((len >> (8 * i)) & 255);
        break;
    }
    case '(': case '{':
        align(b, 8);
        for (size_t i = 0; i < x.v.size(); i++) encode(b, x.v[i]);
        break;
    }
}

struct Reader
{
    const unsigned char *p;
    size_t size, pos;
    bool swap, bad;

    Reader(const unsigned char *data, size_t n, bool swapped, size_t at = 0)
        : p(data), size(n), pos(at), swap(swapped), bad(false) {}

    void align(int n) { pos = (pos + n - 1) / n * n; if (pos > size) bad = true; }

    unsigned long long get(int bytes)
    {
        if (bad || pos + bytes > size) { bad = true; return 0; }
        unsigned long long v = 0;
        for (int i = 0; i < bytes; i++)
            v |= (unsigned long long)p[pos + (swap ? bytes - 1 - i : i)] << (8 * i);
        pos += bytes;
        return v;
    }

    std::string text(size_t len)
    {
        if (bad || pos + len > size) { bad = true; return ""; }
        std::string s((const char *)p + pos, len);
        pos += len;
        return s;
    }
};

static size_t completeLen(const std::string &sig, size_t i)
{
    if (i >= sig.size()) return 0;
    if (sig[i] == 'a') return 1 + completeLen(sig, i + 1);
    if (sig[i] == '(' || sig[i] == '{')
    {
        int depth = 0;
        for (size_t j = i; j < sig.size(); j++)
        {
            if (sig[j] == '(' || sig[j] == '{') depth++;
            else if (sig[j] == ')' || sig[j] == '}') depth--;
            if (!depth) return j - i + 1;
        }
        return sig.size() - i;
    }
    return 1;
}

/* the complete type at sig[i]; i moves past it */
static Value decode(Reader &r, const std::string &sig, size_t &i, int depth)
{
    Value x;
    if (r.bad || i >= sig.size() || depth > MAX_DEPTH) { r.bad = true; return x; }
    char t = sig[i];
    x.type = t;

    switch (t)
    {
    case 'y': x.n = r.get(1); i++; break;
    case 'b': r.align(4); x.n = r.get(4) != 0; i++; break;
    case 'n': r.align(2); x.n = (short)r.get(2); i++; break;
    case 'q': r.align(2); x.n = r.get(2); i++; break;
    case 'i': r.align(4); x.n = (int)r.get(4); i++; break;
    case 'u': r.align(4); x.n = r.get(4); i++; break;
    case 'h': r.align(4); x.n = r.get(4); x.type = 'u'; i++; break;
    case 'x': r.align(8); x.n = (long long)r.get(8); i++; break;
    case 't': r.align(8); x.n = (long long)r.get(8); i++; break;
    case 'd':
    {
        r.align(8);
        unsigned long long bits = r.get(8);
        memcpy(&x.d, &bits, 8);
        i++;
        break;
    }
    case 's': case 'o':
    {
        r.align(4);
        size_t len = r.get(4);
        x.s = r.text(len);
        r.get(1);
        i++;
        break;
    }
    case 'g':
    {
        size_t len = r.get(1);
        x.s = r.text(len);
        r.get(1);
        i++;
        break;
    }
    case 'v':
    {
        size_t len = r.get(1);
        std::string inner = r.text(len);
        r.get(1);
        size_t j = 0;
        if (!r.bad) x.v.push_back(decode(r, inner, j, depth + 1));
        i++;
        break;
    }
    case 'a':
    {
        size_t len = completeLen(sig, i + 1);
        x.elem = sig.substr(i + 1, len);
        r.align(4);
        size_t bytes = r.get(4);
        r.align(alignOf(x.elem[0]));
        size_t end = r.pos + bytes;
        if (end > r.size) { r.bad = true; break; }
        if (x.elem == "y") /* kept as one string: pictures are large */
        {
            x.s = r.text(bytes);
            i += 1 + len;
            break;
        }
        while (!r.bad && r.pos < end)
        {
            size_t j = i + 1;
            x.v.push_back(decode(r, sig, j, depth + 1));
        }
        i += 1 + len;
        break;
    }
    case '(': case '{':
    {
        r.align(8);
        i++;
        while (!r.bad && i < sig.size() && sig[i] != ')' && sig[i] != '}')
            x.v.push_back(decode(r, sig, i, depth + 1));
        i++;
        break;
    }
    default:
        r.bad = true;
    }
    return x;
}

/* ---- connection ---- */

DBus::DBus() : fd(-1), serial(0) {}

DBus::~DBus()
{
    close();
}

void DBus::close()
{
    if (fd >= 0) ::close(fd);
    fd = -1;
    in.clear();
    out.clear();
    unique.clear();
}

static std::string unescape(const std::string &s)
{
    std::string r;
    for (size_t i = 0; i < s.size(); i++)
    {
        if (s[i] == '%' && i + 2 < s.size() + 0 && isxdigit((unsigned char)s[i + 1])
                && isxdigit((unsigned char)s[i + 2]))
        {
            r += (char)strtol(s.substr(i + 1, 2).c_str(), NULL, 16);
            i += 2;
        }
        else
            r += s[i];
    }
    return r;
}

static int openSocket(const std::string &address)
{
    /* unix:path=/run/user/1000/bus,guid=...;unix:abstract=... */
    size_t from = 0;
    while (from <= address.size())
    {
        size_t to = address.find(';', from);
        if (to == std::string::npos) to = address.size();
        std::string one = address.substr(from, to - from);
        from = to + 1;
        if (one.compare(0, 5, "unix:") != 0) continue;

        std::string path;
        bool abstract = false;
        for (size_t p = 5; p <= one.size(); )
        {
            size_t e = one.find(',', p);
            if (e == std::string::npos) e = one.size();
            std::string kv = one.substr(p, e - p);
            p = e + 1;
            if (kv.compare(0, 5, "path=") == 0) path = unescape(kv.substr(5));
            else if (kv.compare(0, 9, "abstract=") == 0) { path = unescape(kv.substr(9)); abstract = true; }
        }
        if (path.empty() || path.size() > 100) continue;

        struct sockaddr_un sa;
        memset(&sa, 0, sizeof(sa));
        sa.sun_family = AF_UNIX;
        size_t len;
        if (abstract)
        {
            memcpy(sa.sun_path + 1, path.data(), path.size());
            len = offsetof(struct sockaddr_un, sun_path) + 1 + path.size();
        }
        else
        {
            memcpy(sa.sun_path, path.data(), path.size());
            len = sizeof(sa);
        }
        int s = socket(AF_UNIX, SOCK_STREAM, 0);
        if (s < 0) continue;
        if (::connect(s, (struct sockaddr *)&sa, len) == 0) return s;
        ::close(s);
    }
    return -1;
}

static bool waitFor(int fd, short events, int ms)
{
    struct pollfd p = { fd, events, 0 };
    int r;
    do r = poll(&p, 1, ms); while (r < 0 && errno == EINTR);
    return r > 0;
}

bool DBus::write(const std::string &data)
{
    size_t done = 0;
    while (done < data.size())
    {
        ssize_t n = ::send(fd, data.data() + done, data.size() - done, MSG_NOSIGNAL);
        if (n > 0) { done += n; continue; }
        if (n < 0 && errno == EINTR) continue;
        if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK) && waitFor(fd, POLLOUT, 1000))
            continue;
        return false;
    }
    return true;
}

bool DBus::authenticate()
{
    char uid[32];
    snprintf(uid, sizeof(uid), "%u", (unsigned)getuid());
    std::string hex;
    for (const char *c = uid; *c; c++)
    {
        char two[4];
        snprintf(two, sizeof(two), "%02x", (unsigned char)*c);
        hex += two;
    }
    std::string hello("\0", 1);
    hello += "AUTH EXTERNAL " + hex + "\r\n";
    if (!write(hello)) return false;

    std::string line;
    while (line.find("\r\n") == std::string::npos)
    {
        if (!waitFor(fd, POLLIN, 3000)) return false;
        char buf[256];
        ssize_t n = ::read(fd, buf, sizeof(buf));
        if (n <= 0 || line.size() > 1024) return false;
        line.append(buf, n);
    }
    if (line.compare(0, 2, "OK") != 0) return false;
    return write("BEGIN\r\n");
}

bool DBus::connect()
{
    close();

    std::string address;
    if (const char *env = getenv("DBUS_SESSION_BUS_ADDRESS")) address = env;
    if (address.empty())
    {
        char path[64];
        snprintf(path, sizeof(path), "unix:path=/run/user/%u/bus", (unsigned)getuid());
        address = path;
    }
    fd = openSocket(address);
    if (fd < 0) return false;
    fcntl(fd, F_SETFD, FD_CLOEXEC);

    if (!authenticate()) { close(); return false; }

    Message hello;
    hello.type = Message::METHOD_CALL;
    hello.dest = "org.freedesktop.DBus";
    hello.path = "/org/freedesktop/DBus";
    hello.iface = "org.freedesktop.DBus";
    hello.member = "Hello";
    unsigned want = send(hello);
    if (!want) { close(); return false; }

    /* the answer, waited for; anything else that comes first is kept for later */
    for (int tries = 0; tries < 50 && unique.empty(); tries++)
    {
        if (!waitFor(fd, POLLIN, 3000)) break;
        char buf[4096];
        ssize_t n = ::read(fd, buf, sizeof(buf));
        if (n <= 0) break;
        in.append(buf, n);
        std::vector<Message> got;
        if (!parse(got)) break;
        for (size_t i = 0; i < got.size(); i++)
            if (got[i].type == Message::METHOD_RETURN && got[i].replySerial == want
                    && !got[i].args.empty())
                unique = got[i].args[0].s;
    }
    if (unique.empty()) { close(); return false; }

    fcntl(fd, F_SETFL, fcntl(fd, F_GETFL) | O_NONBLOCK);
    return true;
}

bool DBus::pump(std::vector<Message> &incoming)
{
    if (fd < 0) return false;
    for (;;)
    {
        char buf[16384];
        ssize_t n = ::read(fd, buf, sizeof(buf));
        if (n > 0)
        {
            in.append(buf, n);
            if (in.size() > 2 * MAX_MESSAGE) { close(); return false; }
            continue;
        }
        if (n < 0 && errno == EINTR) continue;
        if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) break;
        close();
        return false;
    }
    if (!parse(incoming)) { close(); return false; }
    return true;
}

static unsigned long long fixed(const std::string &b, size_t at, bool big)
{
    unsigned long long v = 0;
    for (int i = 0; i < 4; i++)
        v |= (unsigned long long)(unsigned char)b[at + (big ? 3 - i : i)] << (8 * i);
    return v;
}

/* complete messages out of the bytes read so far; false if they make no sense */
bool DBus::parse(std::vector<Message> &incoming)
{
    for (;;)
    {
        if (in.size() < 16) return true;
        char e = in[0];
        if ((e != 'l' && e != 'B') || in[3] != 1) return false;
        bool big = e == 'B';

        size_t bodyLen = fixed(in, 4, big), fieldsLen = fixed(in, 12, big);
        size_t headerEnd = (16 + fieldsLen + 7) / 8 * 8;
        if (bodyLen > MAX_MESSAGE || fieldsLen > MAX_MESSAGE) return false;
        if (in.size() < headerEnd + bodyLen) return true;

        Message m;
        m.type = (unsigned char)in[1];
        m.flags = (unsigned char)in[2];
        m.serial = fixed(in, 8, big);

        const unsigned char *data = (const unsigned char *)in.data();
        Reader h(data, 16 + fieldsLen, big, 16);
        std::string bodySig;
        while (!h.bad && h.pos < 16 + fieldsLen)
        {
            h.align(8);
            if (h.pos >= 16 + fieldsLen) break;
            int code = h.get(1);
            size_t sl = h.get(1);
            std::string sig = h.text(sl);
            h.get(1);
            size_t j = 0;
            Value val = decode(h, sig, j, 0);
            if (h.bad) break;
            switch (code)
            {
            case 1: m.path = val.s; break;
            case 2: m.iface = val.s; break;
            case 3: m.member = val.s; break;
            case 4: m.errorName = val.s; break;
            case 5: m.replySerial = val.n; break;
            case 6: m.dest = val.s; break;
            case 7: m.sender = val.s; break;
            case 8: bodySig = val.s; break;
            }
        }

        bool ok = !h.bad;
        if (ok && !bodySig.empty())
        {
            Reader r(data + headerEnd, bodyLen, big);
            for (size_t i = 0; i < bodySig.size() && !r.bad; )
                m.args.push_back(decode(r, bodySig, i, 0));
            ok = !r.bad;
        }
        in.erase(0, headerEnd + bodyLen);
        if (ok) incoming.push_back(m); /* what can't be read is skipped */
    }
}

unsigned DBus::send(Message &m)
{
    if (fd < 0) return 0;
    m.serial = ++serial;

    Value fields = Value::Array("(yv)");
    struct { int code; const std::string *text; char type; } strs[] = {
        { 1, &m.path, 'o' }, { 2, &m.iface, 's' }, { 3, &m.member, 's' },
        { 4, &m.errorName, 's' }, { 6, &m.dest, 's' }
    };
    for (size_t i = 0; i < sizeof(strs) / sizeof(strs[0]); i++)
    {
        if (strs[i].text->empty()) continue;
        Value item = Value::Struct();
        item.v.push_back(Value::Byte(strs[i].code));
        Value s = strs[i].type == 'o' ? Value::Path(*strs[i].text) : Value::Str(*strs[i].text);
        item.v.push_back(Value::Variant(s));
        fields.v.push_back(item);
    }
    if (m.replySerial)
    {
        Value item = Value::Struct();
        item.v.push_back(Value::Byte(5));
        item.v.push_back(Value::Variant(Value::U32(m.replySerial)));
        fields.v.push_back(item);
    }

    std::string body, sig;
    for (size_t i = 0; i < m.args.size(); i++)
    {
        encode(body, m.args[i]);
        sig += m.args[i].signature();
    }
    if (!sig.empty())
    {
        Value item = Value::Struct();
        item.v.push_back(Value::Byte(8));
        Value g;
        g.type = 'g';
        g.s = sig;
        item.v.push_back(Value::Variant(g));
        fields.v.push_back(item);
    }

    std::string msg;
    msg.push_back('l');
    msg.push_back((char)m.type);
    msg.push_back((char)m.flags);
    msg.push_back('\1');
    put(msg, body.size(), 4);
    put(msg, m.serial, 4);
    encode(msg, fields);
    align(msg, 8);
    msg += body;

    if (!write(msg)) { close(); return 0; }
    return m.serial;
}

unsigned DBus::call(const std::string &dest, const std::string &path, const std::string &iface,
        const std::string &member, const std::vector<Value> &args)
{
    Message m;
    m.type = Message::METHOD_CALL;
    m.dest = dest;
    m.path = path;
    m.iface = iface;
    m.member = member;
    m.args = args;
    return send(m);
}

unsigned DBus::signal(const std::string &path, const std::string &iface, const std::string &member,
        const std::vector<Value> &args)
{
    Message m;
    m.type = Message::SIGNAL;
    m.path = path;
    m.iface = iface;
    m.member = member;
    m.args = args;
    return send(m);
}

void DBus::reply(const Message &to, const std::vector<Value> &args)
{
    if (to.flags & Message::NO_REPLY) return;
    Message m;
    m.type = Message::METHOD_RETURN;
    m.flags = Message::NO_REPLY;
    m.replySerial = to.serial;
    m.dest = to.sender;
    m.args = args;
    send(m);
}

void DBus::error(const Message &to, const std::string &name, const std::string &text)
{
    if (to.flags & Message::NO_REPLY) return;
    Message m;
    m.type = Message::ERROR;
    m.flags = Message::NO_REPLY;
    m.replySerial = to.serial;
    m.dest = to.sender;
    m.errorName = name;
    m.args.push_back(Value::Str(text));
    send(m);
}
