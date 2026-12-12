#ifndef _DBUS_H_
#define _DBUS_H_

#include <string>
#include <vector>

/* A small D-Bus client: enough to own a name, call methods, receive signals and
 * answer calls. No libdbus is needed. File descriptors can't be passed. */

/* a value; type is the D-Bus signature letter:
 * y b n q i u x t d s o g (plain), v (variant, one child), a (array of children),
 * ( (struct of children), { (dictionary entry: key and value) */
struct Value
{
    char type;
    long long n;                /* integers and booleans (unsigned ones as bits) */
    double d;
    std::string s;              /* strings, paths and signatures; the bytes of an array of y */
    std::string elem;           /* arrays: signature of one element */
    std::vector<Value> v;

    Value() : type(0), n(0), d(0) {}

    static Value Str(const std::string &s);
    static Value Path(const std::string &s);
    static Value U32(unsigned int n);
    static Value I32(int n);
    static Value Flag(bool b);
    static Value Byte(int b);
    static Value Variant(const Value &inner);
    static Value Array(const std::string &elemSig);
    static Value Struct();
    static Value Entry(const Value &key, const Value &value);

    std::string signature() const;

    /* lookups in a{sv} and similar; NULL when absent */
    const Value *find(const std::string &key) const;
    /* the content of a variant, or the value itself */
    const Value &inner() const { return type == 'v' && !v.empty() ? v[0] : *this; }
    bool isInt() const;
    std::string text() const { return (type == 's' || type == 'o' || type == 'g') ? s : ""; }
};

struct Message
{
    enum { METHOD_CALL = 1, METHOD_RETURN = 2, ERROR = 3, SIGNAL = 4 };
    enum { NO_REPLY = 1 };

    int type;
    unsigned flags, serial, replySerial;
    std::string path, iface, member, dest, sender, errorName;
    std::vector<Value> args;

    Message() : type(0), flags(0), serial(0), replySerial(0) {}
};

class DBus
{
public:
    DBus();
    ~DBus();

    /* the session bus; false if there is none or it refuses us */
    bool connect();
    void close();
    bool connected() const { return fd >= 0; }
    int socket() const { return fd; }
    const std::string &name() const { return unique; }

    /* read what has arrived; false when the connection is lost */
    bool pump(std::vector<Message> &incoming);

    /* the serial of the message sent, 0 on failure */
    unsigned send(Message &m);
    unsigned call(const std::string &dest, const std::string &path, const std::string &iface,
            const std::string &member, const std::vector<Value> &args = std::vector<Value>());
    unsigned signal(const std::string &path, const std::string &iface, const std::string &member,
            const std::vector<Value> &args = std::vector<Value>());
    void reply(const Message &to, const std::vector<Value> &args = std::vector<Value>());
    void error(const Message &to, const std::string &name, const std::string &text);

private:
    int fd;
    unsigned serial;
    std::string unique, in, out;

    bool authenticate();
    bool write(const std::string &data);
    bool parse(std::vector<Message> &incoming);

    DBus(const DBus &);
    DBus &operator=(const DBus &);
};

#endif
