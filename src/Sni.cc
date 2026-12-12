#include <algorithm>
#include <dirent.h>
#include <iostream>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include <unistd.h>
#include "Sni.h"
#include "Icons.h"

#define BUS "org.freedesktop.DBus"
#define BUS_PATH "/org/freedesktop/DBus"
#define PROPS "org.freedesktop.DBus.Properties"
#define WATCHER "org.kde.StatusNotifierWatcher"
#define WATCHER_PATH "/StatusNotifierWatcher"
#define ITEM "org.kde.StatusNotifierItem"
#define MENU "com.canonical.dbusmenu"

static bool debug()
{
    static int on = -1;
    if (on < 0) on = getenv("WBAR_TRAY_DEBUG") != NULL;
    return on != 0;
}

static std::string str(const Value *v)
{
    return v ? v->text() : std::string();
}

static bool fileExists(const std::string &path)
{
    return access(path.c_str(), R_OK) == 0;
}

/* straight-alpha pixels, shrunk or grown so the longer side is size */
static Bitmap scaled(const Bitmap &in, int size)
{
    if (in.empty() || std::max(in.w, in.h) == size) return in;

    Bitmap out;
    out.w = std::max(1, in.w >= in.h ? size : in.w * size / in.h);
    out.h = std::max(1, in.h > in.w ? size : in.h * size / in.w);
    out.px.assign((size_t)out.w * out.h, 0);

    for (int y = 0; y < out.h; y++)
    {
        int y0 = y * in.h / out.h, y1 = std::max(y0 + 1, (y + 1) * in.h / out.h);
        for (int x = 0; x < out.w; x++)
        {
            int x0 = x * in.w / out.w, x1 = std::max(x0 + 1, (x + 1) * in.w / out.w);
            unsigned long long a = 0, r = 0, g = 0, b = 0, n = 0;
            for (int j = y0; j < y1 && j < in.h; j++)
                for (int i = x0; i < x1 && i < in.w; i++)
                {
                    unsigned int p = in.px[(size_t)j * in.w + i], pa = p >> 24;
                    a += pa;
                    r += ((p >> 16) & 255) * pa;
                    g += ((p >> 8) & 255) * pa;
                    b += (p & 255) * pa;
                    n++;
                }
            if (!n || !a) continue;
            out.px[(size_t)y * out.w + x] = (unsigned int)(a / n) << 24 | (unsigned int)(r / a) << 16
                    | (unsigned int)(g / a) << 8 | (unsigned int)(b / a);
        }
    }
    return out;
}


/* a plain disc, for programs whose icon can't be found */
static Bitmap disc(int size)
{
    Bitmap b;
    b.w = b.h = size;
    b.px.assign((size_t)size * size, 0);
    double c = size / 2.0, r = size / 2.0 - 2;
    for (int y = 0; y < size; y++)
        for (int x = 0; x < size; x++)
        {
            double dx = x + 0.5 - c, dy = y + 0.5 - c, d = dx * dx + dy * dy;
            if (d <= r * r) b.px[(size_t)y * size + x] = 0xffa0a4aaU;
        }
    return b;
}

Sni::Sni() : watcher(false), changed(false), size(22), menuReady(false) {}

void Sni::track(unsigned serial, int kind, const std::string &key, int x, int y)
{
    if (!serial) return;
    if (pending.size() > 500) pending.clear();
    Pending p;
    p.kind = kind;
    p.key = key;
    p.x = x;
    p.y = y;
    pending[serial] = p;
}

void Sni::requestName(const std::string &name, int kind)
{
    std::vector<Value> a;
    a.push_back(Value::Str(name));
    a.push_back(Value::U32(4)); /* do not queue */
    track(bus.call(BUS, BUS_PATH, BUS, "RequestName", a), kind, name);
}

bool Sni::start()
{
    if (!bus.connect())
    {
        if (debug()) std::cout << "tray: no session bus, no StatusNotifier tray" << std::endl;
        return false;
    }

    char name[64];
    snprintf(name, sizeof(name), "org.kde.StatusNotifierHost-%d", (int)getpid());
    hostName = name;

    std::vector<Value> m1, m2;
    m1.push_back(Value::Str("type='signal',interface='" ITEM "'"));
    bus.call(BUS, BUS_PATH, BUS, "AddMatch", m1);
    m2.push_back(Value::Str("type='signal',sender='" BUS "',interface='" BUS "',member='NameOwnerChanged'"));
    bus.call(BUS, BUS_PATH, BUS, "AddMatch", m2);

    requestName(hostName, NAME_HOST);
    requestName(WATCHER, NAME_WATCHER);
    return true;
}

/* another program is the watcher: be a host of it */
void Sni::becomeHost()
{
    std::vector<Value> m;
    m.push_back(Value::Str("type='signal',interface='" WATCHER "'"));
    bus.call(BUS, BUS_PATH, BUS, "AddMatch", m);

    std::vector<Value> a;
    a.push_back(Value::Str(hostName));
    track(bus.call(WATCHER, WATCHER_PATH, WATCHER, "RegisterStatusNotifierHost", a), IGNORE, "");

    std::vector<Value> g;
    g.push_back(Value::Str(WATCHER));
    g.push_back(Value::Str("RegisteredStatusNotifierItems"));
    track(bus.call(WATCHER, WATCHER_PATH, PROPS, "Get", g), HOST_ITEMS, "");
}

void Sni::setSize(int px)
{
    if (px == size) return;
    size = px;
    for (size_t i = 0; i < items.size(); i++) render(items[i]);
    changed = true;
}

int Sni::find(const std::string &key) const
{
    for (size_t i = 0; i < items.size(); i++)
        if (items[i].key() == key) return i;
    return -1;
}

bool Sni::handle()
{
    std::vector<Message> in;
    bool ok = bus.pump(in);
    for (size_t i = 0; i < in.size(); i++)
        dispatch(in[i]);
    if (!ok)
    {
        if (debug()) std::cout << "tray: lost the session bus" << std::endl;
        items.clear();
        pending.clear();
        changed = true;
    }
    bool was = changed;
    if (changed) rebuild();
    changed = false;
    return was;
}

void Sni::rebuild()
{
    shown.clear();
    for (size_t i = 0; i < items.size(); i++)
        if (items[i].loaded && items[i].status != "Passive" && !items[i].bitmap.empty())
            shown.push_back(i);
}

void Sni::dispatch(Message &m)
{
    switch (m.type)
    {
    case Message::METHOD_RETURN:
    case Message::ERROR:
    {
        std::map<unsigned, Pending>::iterator it = pending.find(m.replySerial);
        if (it == pending.end()) return;
        Pending p = it->second;
        pending.erase(it);
        answered(m, p);
        break;
    }
    case Message::METHOD_CALL: methodCall(m); break;
    case Message::SIGNAL: signalReceived(m); break;
    }
}

void Sni::announce(const std::string &member, const std::string &arg)
{
    std::vector<Value> a;
    if (!arg.empty()) a.push_back(Value::Str(arg));
    bus.signal(WATCHER_PATH, WATCHER, member, a);
}

void Sni::registerItem(const std::string &service, const std::string &sender)
{
    std::string name, path = "/StatusNotifierItem";
    if (service.empty()) return;
    if (service[0] == '/')
    {
        if (sender.empty()) return;
        name = sender;
        path = service;
    }
    else
    {
        size_t slash = service.find('/');
        name = service.substr(0, slash);
        if (slash != std::string::npos) path = service.substr(slash);
    }

    Item item;
    item.service = service;
    item.bus = name;
    item.path = path;
    if (find(item.key()) >= 0) return;
    if (name[0] == ':') item.owner = name;
    items.push_back(item);
    if (debug()) std::cout << "tray: item registered " << name << path << std::endl;

    if (item.owner.empty())
    {
        std::vector<Value> a;
        a.push_back(Value::Str(name));
        track(bus.call(BUS, BUS_PATH, BUS, "GetNameOwner", a), OWNER, item.key());
    }
    fetch(item);
    if (watcher) announce("StatusNotifierItemRegistered", service);
}

void Sni::fetch(const Item &item)
{
    std::vector<Value> a;
    a.push_back(Value::Str(ITEM));
    track(bus.call(item.bus, item.path, PROPS, "GetAll", a), PROPERTIES, item.key());
}

void Sni::removeItems(const std::string &name)
{
    for (size_t i = 0; i < items.size(); )
    {
        if (items[i].bus == name || items[i].owner == name)
        {
            if (debug()) std::cout << "tray: item gone " << items[i].bus << items[i].path << std::endl;
            if (watcher) announce("StatusNotifierItemUnregistered", items[i].service);
            items.erase(items.begin() + i);
            changed = true;
        }
        else
            i++;
    }
}

std::vector<Value> Sni::propertyList() const
{
    Value list = Value::Array("{sv}");
    Value names = Value::Array("s");
    for (size_t i = 0; i < items.size(); i++)
        names.v.push_back(Value::Str(items[i].service));
    list.v.push_back(Value::Entry(Value::Str("RegisteredStatusNotifierItems"), Value::Variant(names)));
    list.v.push_back(Value::Entry(Value::Str("IsStatusNotifierHostRegistered"), Value::Variant(Value::Flag(true))));
    list.v.push_back(Value::Entry(Value::Str("ProtocolVersion"), Value::Variant(Value::I32(0))));
    return std::vector<Value>(1, list);
}

void Sni::methodCall(Message &m)
{
    if (m.iface == "org.freedesktop.DBus.Peer")
    {
        bus.reply(m);
        return;
    }
    if (!watcher || m.path != WATCHER_PATH)
    {
        bus.error(m, "org.freedesktop.DBus.Error.UnknownMethod", "no such method");
        return;
    }

    if (m.iface == WATCHER && m.member == "RegisterStatusNotifierItem" && !m.args.empty())
    {
        registerItem(m.args[0].s, m.sender);
        bus.reply(m);
    }
    else if (m.iface == WATCHER && m.member == "RegisterStatusNotifierHost")
    {
        bus.reply(m);
        announce("StatusNotifierHostRegistered", "");
    }
    else if (m.iface == PROPS && m.member == "GetAll")
        bus.reply(m, propertyList());
    else if (m.iface == PROPS && m.member == "Get" && m.args.size() >= 2)
    {
        std::vector<Value> all = propertyList();
        const Value *v = all[0].find(m.args[1].s);
        if (v)
        {
            /* find() gives the content: wrap it again */
            std::vector<Value> r(1, Value::Variant(*v));
            bus.reply(m, r);
        }
        else
            bus.error(m, "org.freedesktop.DBus.Error.UnknownProperty", "no such property");
    }
    else
        bus.error(m, "org.freedesktop.DBus.Error.UnknownMethod", "no such method");
}

void Sni::signalReceived(Message &m)
{
    if (m.iface == BUS && m.member == "NameOwnerChanged" && m.args.size() == 3)
    {
        const std::string &name = m.args[0].s;
        if (m.args[2].s.empty())
        {
            removeItems(name);
            if (name == WATCHER && !watcher) requestName(WATCHER, NAME_WATCHER); /* take over */
        }
        else
            for (size_t i = 0; i < items.size(); i++)
                if (items[i].bus == name) items[i].owner = m.args[2].s;
        return;
    }

    if (m.iface == WATCHER && !watcher && !m.args.empty())
    {
        if (m.member == "StatusNotifierItemRegistered")
            registerItem(m.args[0].s, "");
        else if (m.member == "StatusNotifierItemUnregistered")
        {
            std::string name = m.args[0].s;
            size_t slash = name.find('/');
            std::string path = slash == std::string::npos ? "/StatusNotifierItem" : name.substr(slash);
            int at = find(name.substr(0, slash) + path);
            if (at >= 0)
            {
                items.erase(items.begin() + at);
                changed = true;
            }
        }
        return;
    }

    if (m.iface == ITEM && m.member != "NewToolTip")
    {
        for (size_t i = 0; i < items.size(); i++)
            if (items[i].path == m.path && (items[i].owner == m.sender || items[i].bus == m.sender))
            {
                if (m.member == "NewStatus" && !m.args.empty())
                {
                    items[i].status = m.args[0].s;
                    changed = true;
                }
                fetch(items[i]);
            }
    }
}

void Sni::parseProperties(Item &item, const Value &props)
{
    item.id = str(props.find("Id"));
    item.title = str(props.find("Title"));
    item.status = str(props.find("Status"));
    item.iconName = str(props.find("IconName"));
    item.themePath = str(props.find("IconThemePath"));
    item.attentionName = str(props.find("AttentionIconName"));
    item.menuPath = str(props.find("Menu"));
    if (item.menuPath == "/NO_DBUSMENU") item.menuPath.clear();
    const Value *menu = props.find("ItemIsMenu");
    item.isMenu = menu && menu->n;
    if (item.status.empty()) item.status = "Active";

    const char *names[2] = { "IconPixmap", "AttentionIconPixmap" };
    for (int k = 0; k < 2; k++)
    {
        std::vector<Picture> &out = k ? item.attentionPictures : item.pictures;
        out.clear();
        const Value *list = props.find(names[k]);
        if (!list || list->type != 'a') continue;
        for (size_t i = 0; i < list->v.size(); i++)
        {
            const Value &p = list->v[i];
            if (p.type != '(' || p.v.size() != 3) continue;
            Picture pic;
            pic.w = p.v[0].n;
            pic.h = p.v[1].n;
            pic.data = p.v[2].s;
            if (pic.w > 0 && pic.h > 0 && pic.w <= 1024 && pic.h <= 1024
                    && pic.data.size() >= (size_t)pic.w * pic.h * 4)
                out.push_back(pic);
        }
    }
}

/* ---- finding an icon in any theme ---- */

static std::vector<std::string> listDir(const std::string &dir)
{
    std::vector<std::string> names;
    if (DIR *d = opendir(dir.c_str()))
    {
        while (struct dirent *e = readdir(d))
            if (e->d_name[0] != '.') names.push_back(e->d_name);
        closedir(d);
    }
    std::sort(names.begin(), names.end());
    return names;
}

static std::string currentTheme()
{
    const char *home = getenv("HOME");
    std::string h = home ? home : "";
    const char *files[2] = { "/.config/gtk-3.0/settings.ini", "/.gtkrc-2.0" };
    for (int i = 0; i < 2; i++)
    {
        FILE *f = fopen((h + files[i]).c_str(), "r");
        if (!f) continue;
        char line[512];
        while (fgets(line, sizeof(line), f))
        {
            std::string l = line;
            size_t k = l.find("gtk-icon-theme-name");
            size_t eq = l.find('=');
            if (k == std::string::npos || eq == std::string::npos) continue;
            std::string v = l.substr(eq + 1);
            std::string clean;
            for (size_t j = 0; j < v.size(); j++)
                if (v[j] != '"' && v[j] != '\'' && v[j] != '\n' && v[j] != '\r') clean += v[j];
            while (!clean.empty() && clean[0] == ' ') clean.erase(0, 1);
            fclose(f);
            return clean;
        }
        fclose(f);
    }
    return "";
}

/* a size from a folder name such as 22, 22x22 or 22@2x; 0: none (scalable) */
static int folderSize(const std::string &name)
{
    return name.empty() || name[0] < '0' || name[0] > '9' ? 0 : atoi(name.c_str());
}

/* the best png of that name in one theme folder: the smallest one big enough, else the largest */
static std::string inTheme(const std::string &theme, const std::string &name, int want)
{
    static const char *contexts[] = { "status", "apps", "panel", "devices", "actions", "places" };
    std::string best;
    int bestSize = 0;
    std::vector<std::string> top = listDir(theme);
    for (size_t a = 0; a < top.size(); a++)
    {
        std::vector<std::string> sub = listDir(theme + "/" + top[a]);
        for (size_t b = 0; b < sub.size(); b++)
        {
            int size = folderSize(top[a]), ctx = -1;
            std::string context = sub[b];
            if (!size) { size = folderSize(sub[b]); context = top[a]; }
            for (size_t c = 0; c < sizeof(contexts) / sizeof(contexts[0]); c++)
                if (context == contexts[c]) ctx = c;
            if (!size || ctx < 0) continue;

            std::string path = theme + "/" + top[a] + "/" + sub[b] + "/" + name + ".png";
            if (access(path.c_str(), R_OK) != 0) continue;
            bool better = best.empty()
                    || (size >= want && (bestSize < want || size < bestSize))
                    || (size < want && bestSize < want && size > bestSize);
            if (better) { best = path; bestSize = size; }
        }
    }
    return best;
}

/* the current theme comes first, then hicolor, then the rest */
static std::string searchThemes(const std::string &name, int size)
{
    static std::map<std::string, std::string> cache;
    char tag[16];
    snprintf(tag, sizeof(tag), "/%d", size);
    std::string key = name + tag;
    std::map<std::string, std::string>::iterator hit = cache.find(key);
    if (hit != cache.end()) return hit->second;

    const char *home = getenv("HOME");
    std::string h = home ? home : "";
    std::string roots[4] = { h + "/.local/share/icons", h + "/.icons", "/usr/share/icons",
                             "/usr/local/share/icons" };
    std::vector<std::string> order;
    std::string current = currentTheme();
    if (!current.empty()) order.push_back(current);
    order.push_back("hicolor");
    for (int r = 0; r < 4; r++)
    {
        std::vector<std::string> all = listDir(roots[r]);
        for (size_t i = 0; i < all.size(); i++)
            if (std::find(order.begin(), order.end(), all[i]) == order.end()) order.push_back(all[i]);
    }

    std::string found;
    for (size_t t = 0; t < order.size() && found.empty(); t++)
        for (int r = 0; r < 4 && found.empty(); r++)
            found = inTheme(roots[r] + "/" + order[t], name, size);
    cache[key] = found;
    return found;
}

/* an icon by name: a file in the program's own theme folder, else the theme */
static Bitmap iconByName(const std::string &name, const std::string &themePath, int size)
{
    if (name.empty()) return Bitmap();
    if (name[0] == '/')
        return fileExists(name) ? loadIcon(name, size) : Bitmap();

    if (!themePath.empty())
    {
        std::vector<std::string> tries;
        tries.push_back(themePath + "/" + name + ".png");
        tries.push_back(themePath + "/" + name);
        static const int sizes[] = { 0, 22, 24, 32, 48, 16, 64, 128, 256 };
        for (size_t i = 0; i < sizeof(sizes) / sizeof(sizes[0]); i++)
        {
            char dir[32];
            snprintf(dir, sizeof(dir), "%dx%d", sizes[i] ? sizes[i] : size, sizes[i] ? sizes[i] : size);
            tries.push_back(themePath + "/hicolor/" + dir + "/apps/" + name + ".png");
            tries.push_back(themePath + "/" + dir + "/apps/" + name + ".png");
        }
        for (size_t i = 0; i < tries.size(); i++)
            if (fileExists(tries[i])) return loadIcon(tries[i], size);
    }

    std::string path = themeIcon(name, size);
    if (path.empty()) path = searchThemes(name, size);
    return path.empty() ? Bitmap() : loadIcon(path, size);
}

void Sni::render(Item &item)
{
    bool attention = item.status == "NeedsAttention";
    const std::string &name = attention && !item.attentionName.empty() ? item.attentionName : item.iconName;
    const std::vector<Picture> &pics =
            attention && !item.attentionPictures.empty() ? item.attentionPictures : item.pictures;

    Bitmap b = iconByName(name, item.themePath, size);
    if (b.empty() && !pics.empty())
    {
        /* the smallest picture that is big enough, else the largest */
        const Picture *best = NULL;
        for (size_t i = 0; i < pics.size(); i++)
        {
            int side = std::max(pics[i].w, pics[i].h);
            if (!best) { best = &pics[i]; continue; }
            int have = std::max(best->w, best->h);
            if ((side >= size && (have < size || side < have)) || (side < size && have < size && side > have))
                best = &pics[i];
        }
        Bitmap raw;
        raw.w = best->w;
        raw.h = best->h;
        raw.px.resize((size_t)raw.w * raw.h);
        const unsigned char *d = (const unsigned char *)best->data.data();
        for (size_t i = 0; i < raw.px.size(); i++)
            raw.px[i] = (unsigned int)d[4 * i] << 24 | (unsigned int)d[4 * i + 1] << 16
                    | (unsigned int)d[4 * i + 2] << 8 | d[4 * i + 3];
        b = scaled(raw, size);
    }
    if (b.empty() && !item.iconName.empty() && name != item.iconName)
        b = iconByName(item.iconName, item.themePath, size);
    if (b.empty()) b = disc(size);
    item.bitmap = b;
}

void Sni::answered(Message &m, const Pending &p)
{
    bool failed = m.type == Message::ERROR;
    int at = p.key.empty() ? -1 : find(p.key);

    switch (p.kind)
    {
    case NAME_WATCHER:
    {
        long long r = failed || m.args.empty() ? 0 : m.args[0].n;
        watcher = r == 1 || r == 4;
        if (debug()) std::cout << "tray: StatusNotifier " << (watcher ? "watcher" : "host") << std::endl;
        if (watcher)
            announce("StatusNotifierHostRegistered", "");
        else
            becomeHost();
        break;
    }
    case OWNER:
        if (at < 0) break;
        if (failed || m.args.empty())
        {
            items.erase(items.begin() + at);
            changed = true;
        }
        else
            items[at].owner = m.args[0].s;
        break;

    case PROPERTIES:
        if (at < 0) break;
        if (failed || m.args.empty())
        {
            if (debug()) std::cout << "tray: no properties from " << p.key << std::endl;
            items.erase(items.begin() + at);
            changed = true;
            break;
        }
        parseProperties(items[at], m.args[0]);
        items[at].loaded = true;
        render(items[at]);
        changed = true;
        if (debug())
            std::cout << "tray: item " << items[at].id << " status " << items[at].status << " icon '"
                    << items[at].iconName << "' pictures " << items[at].pictures.size() << " menu "
                    << items[at].menuPath << std::endl;
        break;

    case ACTIVATE:
        /* not offered: try the menu */
        if (failed && at >= 0)
        {
            if (!items[at].menuPath.empty())
                requestLayout(items[at]);
            else
                track(bus.call(items[at].bus, items[at].path, ITEM, "ContextMenu",
                        std::vector<Value>(2, Value::I32(0))), IGNORE, "");
        }
        break;

    case LAYOUT:
    {
        if (failed || m.args.size() < 2 || at < 0) break;
        /* the layout is (id, properties, children), the children being variants of the same */
        struct Walk
        {
            static void node(const Value &st, MenuNode &out)
            {
                if (st.type != '(' || st.v.size() < 3) return;
                out.id = st.v[0].n;
                const Value *label = st.v[1].find("label");
                std::string l = label ? label->text() : "", clean;
                for (size_t i = 0; i < l.size(); i++)
                {
                    if (l[i] == '_' && i + 1 < l.size() && l[i + 1] == '_') { clean += '_'; i++; }
                    else if (l[i] != '_') clean += l[i];
                }
                out.label = clean;
                const Value *type = st.v[1].find("type");
                out.separator = type && type->text() == "separator";
                const Value *en = st.v[1].find("enabled");
                out.enabled = !en || en->n;
                const Value *tt = st.v[1].find("toggle-type");
                std::string toggle = tt ? tt->text() : "";
                out.checkable = toggle == "checkmark" || toggle == "radio";
                out.radio = toggle == "radio";
                const Value *ts = st.v[1].find("toggle-state");
                out.checked = ts && ts->n == 1;
                const Value *cd = st.v[1].find("children-display");
                out.submenu = cd && cd->text() == "submenu";
                for (size_t i = 0; i < st.v[2].v.size(); i++)
                {
                    const Value &c = st.v[2].v[i].inner();
                    const Value *vis = c.type == '(' && c.v.size() > 1 ? c.v[1].find("visible") : NULL;
                    if (vis && !vis->n) continue;
                    MenuNode child;
                    node(c, child);
                    out.children.push_back(child);
                }
                if (!out.children.empty()) out.submenu = true;
            }
        };
        menuRoot = MenuNode();
        Walk::node(m.args[1], menuRoot);
        menuKey = p.key;
        menuReady = true;
        break;
    }
    case HOST_ITEMS:
        if (!failed && !m.args.empty())
        {
            const Value &list = m.args[0].inner();
            for (size_t i = 0; i < list.v.size(); i++)
                registerItem(list.v[i].s, "");
        }
        break;
    default:
        break;
    }
}

void Sni::requestLayout(const Item &item)
{
    std::vector<Value> about(1, Value::I32(0));
    track(bus.call(item.bus, item.menuPath, MENU, "AboutToShow", about), IGNORE, "");

    std::vector<Value> a;
    a.push_back(Value::I32(0));
    a.push_back(Value::I32(-1));
    a.push_back(Value::Array("s"));
    track(bus.call(item.bus, item.menuPath, MENU, "GetLayout", a), LAYOUT, item.key());
}

static std::vector<Value> point(int x, int y)
{
    std::vector<Value> a;
    a.push_back(Value::I32(x));
    a.push_back(Value::I32(y));
    return a;
}

void Sni::primary(int i, int x, int y)
{
    if (i < 0 || i >= count()) return;
    Item &item = items[shown[i]];
    if (item.isMenu && !item.menuPath.empty())
    {
        requestLayout(item);
        return;
    }
    track(bus.call(item.bus, item.path, ITEM, "Activate", point(x, y)), ACTIVATE, item.key(), x, y);
}

void Sni::secondary(int i, int x, int y)
{
    if (i < 0 || i >= count()) return;
    Item &item = items[shown[i]];
    track(bus.call(item.bus, item.path, ITEM, "SecondaryActivate", point(x, y)), IGNORE, "");
}

void Sni::context(int i, int x, int y)
{
    if (i < 0 || i >= count()) return;
    Item &item = items[shown[i]];
    if (!item.menuPath.empty())
        requestLayout(item);
    else
        track(bus.call(item.bus, item.path, ITEM, "ContextMenu", point(x, y)), IGNORE, "");
}

void Sni::scroll(int i, int delta)
{
    if (i < 0 || i >= count()) return;
    Item &item = items[shown[i]];
    std::vector<Value> a;
    a.push_back(Value::I32(delta));
    a.push_back(Value::Str("vertical"));
    track(bus.call(item.bus, item.path, ITEM, "Scroll", a), IGNORE, "");
}

bool Sni::takeMenu(std::string &key, MenuNode &root)
{
    if (!menuReady) return false;
    menuReady = false;
    key = menuKey;
    root = menuRoot;
    return true;
}

void Sni::chooseMenu(const std::string &key, int id)
{
    int at = find(key);
    if (at < 0) return;
    std::vector<Value> a;
    a.push_back(Value::I32(id));
    a.push_back(Value::Str("clicked"));
    a.push_back(Value::Variant(Value::I32(0)));
    a.push_back(Value::U32((unsigned)time(NULL)));
    track(bus.call(items[at].bus, items[at].menuPath, MENU, "Event", a), IGNORE, "");
}
