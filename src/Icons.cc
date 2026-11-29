#include <algorithm>
#include <iostream>
#include <map>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include "Icons.h"
#include "Apps.h"
#include "XUtil.h"

static Imlib_Image toImage(const Bitmap &b)
{
    Imlib_Image img = imlib_create_image(b.w, b.h);
    imlib_context_set_image(img);
    imlib_image_set_has_alpha(1);
    DATA32 *out = imlib_image_get_data();
    std::copy(b.px.begin(), b.px.end(), out);
    imlib_image_put_back_data(out);
    return img;
}

/* scale to the wanted size, keeping the aspect; takes ownership of img */
static Bitmap fit(Imlib_Image img, int size)
{
    Bitmap b;
    if (!img) return b;

    imlib_context_set_image(img);
    int w = imlib_image_get_width(), h = imlib_image_get_height();
    if (w > 0 && h > 0 && std::max(w, h) != size)
    {
        imlib_context_set_anti_alias(1);
        Imlib_Image scaled = imlib_create_cropped_scaled_image(0, 0, w, h,
                w >= h ? size : std::max(1, size * w / h),
                h >= w ? size : std::max(1, size * h / w));
        imlib_free_image();
        if (!scaled) return b;
        imlib_context_set_image(scaled);
    }

    b.w = imlib_image_get_width();
    b.h = imlib_image_get_height();
    DATA32 *data = imlib_image_get_data_for_reading_only();
    b.px.assign(data, data + (size_t)b.w * b.h);
    if (!imlib_image_has_alpha())
        for (size_t i = 0; i < b.px.size(); i++)
            b.px[i] |= 0xff000000U;
    imlib_free_image();
    return b;
}

Bitmap loadIcon(const std::string &path, int size)
{
    std::string best = path;

    /* a theme icon drawn for exactly this size beats scaling another one */
    size_t at = path.find("/hicolor/");
    if (at != std::string::npos)
    {
        size_t from = at + 9, to = path.find('/', from);
        if (to != std::string::npos)
        {
            char dir[32];
            snprintf(dir, sizeof(dir), "%dx%d", size, size);
            std::string exact = path.substr(0, from) + dir + path.substr(to);
            if (access(exact.c_str(), R_OK) == 0) best = exact;
        }
    }

    Bitmap b = fit(imlib_load_image_without_cache(best.c_str()), size);
    if (b.empty())
        std::cout << path << " Couldn't load icon image." << std::endl;
    return b;
}

std::string themeIcon(const std::string &name, int size)
{
    if (name.empty() || name.find('/') != std::string::npos) return "";

    /* the smallest installed one that is at least as large */
    const int sizes[] = { size, 48, 64, 72, 96, 128, 256 };
    const char *home = getenv("HOME");
    std::string dirs[2] = { std::string(home ? home : "") + "/.local/share/icons/hicolor",
                            "/usr/share/icons/hicolor" };

    for (int s = 0; s < 7; s++)
    {
        if (sizes[s] < size) continue;
        for (int d = 0; d < 2; d++)
        {
            char dir[32];
            snprintf(dir, sizeof(dir), "/%dx%d/apps/", sizes[s], sizes[s]);
            std::string path = dirs[d] + dir + name + ".png";
            if (access(path.c_str(), R_OK) == 0) return path;
        }
    }

    std::string path = "/usr/share/pixmaps/" + name + ".png";
    return access(path.c_str(), R_OK) == 0 ? path : "";
}

/* the icon file named by the application's desktop entry, or "". Searching
 * reads every entry, so the answer is remembered. */
static std::string desktopIcon(const std::vector<std::string> &names, int size)
{
    if (names.empty()) return "";

    static std::map<std::vector<std::string>, std::string> known;
    std::map<std::vector<std::string>, std::string>::iterator found = known.find(names);
    if (found != known.end()) return found->second;

    std::string path;
    Entry entry;
    if (findDesktopEntry(names, entry))
        path = !entry.icon.empty() && entry.icon[0] == '/'
                ? entry.icon : themeIcon(entry.icon, size);
    return known[names] = path;
}

Bitmap windowIcon(Display *dpy, Window w, const std::vector<std::string> &names, int size)
{
    /* as a pinned button would show it. The window's own icon comes second:
     * some programs have none, and Openbox then puts its default there. */
    std::string desktop = desktopIcon(names, size);
    if (!desktop.empty())
    {
        Bitmap b = loadIcon(desktop, size);
        if (!b.empty()) return b;
    }

    /* _NET_WM_ICON holds several sizes: width, height, pixels, repeated */
    std::vector<long> v = property(dpy, w, "_NET_WM_ICON", 1L << 22);
    size_t best = 0;
    long bw = 0, bh = 0;

    for (size_t i = 0; i + 2 <= v.size(); )
    {
        long iw = v[i], ih = v[i + 1];
        if (iw <= 0 || ih <= 0 || iw > 1024 || ih > 1024 || (size_t)(iw * ih) > v.size() - i - 2)
            break;

        /* smallest one that is big enough, else the biggest */
        bool enough = iw >= size, haveEnough = bw >= size;
        if (!bw || (enough && (!haveEnough || iw < bw)) || (!enough && !haveEnough && iw > bw))
        {
            best = i + 2;
            bw = iw;
            bh = ih;
        }
        i += 2 + iw * ih;
    }

    /* the window only offers a small icon: scaling it up would blur */
    if (bw < size)
        for (size_t i = 0; i < names.size(); i++)
        {
            std::string path = themeIcon(names[i], size);
            if (path.empty()) continue;
            Bitmap themed = loadIcon(path, size);
            if (!themed.empty()) return themed;
        }

    if (!bw)
        return loadIcon(std::string(PIXMAPDIR) + "/" + PACKAGE_NAME + "/questionmark.png", size);

    Bitmap own;
    own.w = bw;
    own.h = bh;
    own.px.assign(v.begin() + best, v.begin() + best + bw * bh);
    return fit(toImage(own), size);
}

bool saveIcon(const Bitmap &b, const std::string &path)
{
    if (b.empty()) return false;

    toImage(b);
    imlib_image_set_format("png");
    imlib_save_image(path.c_str());
    imlib_free_image();
    return access(path.c_str(), R_OK) == 0;
}
