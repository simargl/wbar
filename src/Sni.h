#ifndef _SNI_H_
#define _SNI_H_

#include <map>
#include <string>
#include <vector>
#include "Canvas.h"
#include "DBus.h"

/* an entry of a menu a program offers (dbusmenu) */
struct MenuNode
{
    int id;
    std::string label;
    bool enabled, separator, checkable, radio, checked, submenu;
    std::vector<MenuNode> children;

    MenuNode() : id(0), enabled(true), separator(false), checkable(false), radio(false),
            checked(false), submenu(false) {}
};

/* The StatusNotifierItem tray, the way KDE, Qt and libappindicator programs
 * show their icons. This is the "watcher" programs register with, or, if
 * another program already is one, a "host" of that one. Icons are drawn by the
 * panel; the menus come as MenuNode trees. */
class Sni
{
public:
    Sni();

    /* connect to the session bus and announce ourselves; false if there is none */
    bool start();
    bool active() const { return bus.connected(); }
    int socket() const { return bus.socket(); }

    /* read what arrived; true if what is shown changed */
    bool handle();

    /* the size of the icons, in pixels */
    void setSize(int size);

    /* the items to show, by number */
    int count() const { return (int)shown.size(); }
    const Bitmap &icon(int i) const { return items[shown[i]].bitmap; }
    const std::string &title(int i) const { return items[shown[i]].title; }

    /* clicks at screen position x, y */
    void primary(int i, int x, int y);
    void secondary(int i, int x, int y);
    void context(int i, int x, int y);
    void scroll(int i, int delta);

    /* a menu asked for by primary() or context(), once it arrived */
    bool takeMenu(std::string &key, MenuNode &root);
    void chooseMenu(const std::string &key, int id);

private:
    struct Picture
    {
        int w, h;
        std::string data; /* ARGB, network byte order */
    };

    struct Item
    {
        std::string service, bus, path, owner;
        std::string id, title, status, iconName, themePath, attentionName, menuPath;
        bool isMenu, loaded;
        std::vector<Picture> pictures, attentionPictures;
        Bitmap bitmap;

        Item() : isMenu(false), loaded(false) {}
        std::string key() const { return bus + path; }
    };

    enum Kind { NAME_HOST, NAME_WATCHER, OWNER, PROPERTIES, ACTIVATE, LAYOUT, HOST_ITEMS, IGNORE };
    struct Pending
    {
        int kind;
        std::string key;
        int x, y;
    };

    DBus bus;
    bool watcher;       /* we are the watcher, otherwise the host of another */
    bool changed;
    int size;
    std::string hostName;
    std::vector<Item> items;
    std::vector<int> shown;
    std::map<unsigned, Pending> pending;
    std::string menuKey;
    MenuNode menuRoot;
    bool menuReady;

    void track(unsigned serial, int kind, const std::string &key, int x = 0, int y = 0);
    void requestName(const std::string &name, int kind);
    void requestLayout(const Item &item);
    void becomeHost();
    void dispatch(Message &m);
    void answered(Message &m, const Pending &p);
    void methodCall(Message &m);
    void signalReceived(Message &m);
    void registerItem(const std::string &service, const std::string &sender);
    void removeItems(const std::string &name);
    int find(const std::string &key) const;
    void fetch(const Item &item);
    void parseProperties(Item &item, const Value &props);
    void render(Item &item);
    void rebuild();
    void announce(const std::string &member, const std::string &arg);
    std::vector<Value> propertyList() const;
};

#endif
