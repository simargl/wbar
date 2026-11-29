#include <sys/types.h>
#include <sys/wait.h>
#include <signal.h>
#include <unistd.h>
#include <stdlib.h>
#include <iostream>
#include <string.h>
#include <libgen.h>
#include <errno.h>
#include <vector>
#include <stdexcept>

#include "XWin.h"
#include "ImgWrap.h"
#include "OptParser.h"
#include "SuperBar.h"
#include "Panel.h"
#include "Config.h"
#include "Utils.h"
#include "i18n.h"

static unsigned int taskbar;
static std::list<App *> list; /* first entry: bar settings, rest: launchers */
static App *p;

static SuperBar *barra;
static XWin barwin(50,50,50,50);

unsigned long bg_window;
void corpshandler(int);
void mapIcons();
static int refl_size;
static XErrorHandler oldXHandler = (XErrorHandler) 0 ;
static int eErrorHandler(Display *, XErrorEvent *);

int main(int argc, char **argv)
{
#ifdef ENABLE_NLS
    setlocale( LC_ALL, "" );
    bindtextdomain(GETTEXT_PACKAGE, GNOMELOCALEDIR);
    bind_textdomain_codeset(GETTEXT_PACKAGE, "UTF-8");
    textdomain(GETTEXT_PACKAGE);
#endif

    /* Variables */
    struct sigaction sigh;

    barra = NULL;

    /* untouched copy for reloading: argv is replaced and reordered below */
    std::vector<char *> startArgv(argv, argv + argc);
    startArgv.push_back(NULL);
    try
    {
        unsigned int dblclk_tm, butpress, noreload;
        unsigned long dblclk0 = 0;
        int inum, vertbar;

        /* Register handler for recovering corps */
        sigh.sa_handler = corpshandler;
        sigh.sa_flags = 0;
        sigemptyset(&sigh.sa_mask); //exclude all signals
        sigaction(SIGCHLD, &sigh, NULL);

        Config config;

        OptParser tmpoptparser(argc, argv);

        if ( tmpoptparser.isSet( OptParser::CONFIG ) )
        {
           config.setFile( tmpoptparser.getArg( OptParser::CONFIG ) );
        }

        list = config.getAppList();

        if (list.size() != 0)
        {
            p = list.front();
        }
        else
        {
            throw _("Configuration empty.");
        }

        std::string command = p->getCommand();

        if (command.empty())
        {
            command = PACKAGE_NAME " " DEFAULT_ARGV;
        }

        if (argc <= 1 || tmpoptparser.isSet( OptParser::CONFIG ))
        {
            std::list<std::string> list;
            Utils util;
            list = util.split ( command, " " );
            argc = list.size();

            if (argc > 1)
            {
                std::list<std::string>::iterator ac;
                argv = new char * [argc + 1];
                int i = 0;

                for (ac = list.begin();ac != list.end();ac++, i++)
                {
                    argv[i] = strdup((*ac).c_str());
                }

                argv[argc] = NULL;
            }

        }

        XEvent ev;

        OptParser optparser(argc, argv);

        if (optparser.isSet(OptParser::VERS))
        {
            std::cout << _("Version of ") << PACKAGE_NAME << " " << VERSION << std::endl;
            return 0;
        }
        if (optparser.isSet(OptParser::HELP))
        {

            std::cout << _("Usage: wbar [option] ... [option]") << std::endl;
            std::cout << _("Options:") << std::endl;
            std::cout << "   --help         " << _("this help") << std::endl;
            std::cout << "   --version      " << _("show version") << std::endl;
            std::cout << "   --config filepath  " << _("conf-file (eg: $HOME/.wbar)") << std::endl;
            std::cout << "   --above-desk       " << _("run above a desktop app (ie: xfdesktop)") << std::endl;
            std::cout << "   --taskbar		" << _("enable taskbar") << std::endl;
            std::cout << "   --noreload         " << _("right click does not force reload anymore") << std::endl;
            std::cout << "   --offset i         " << _("offset bar (eg: 20)") << std::endl;
            std::cout << "   --isize  i         " << _("icon size (eg: 32)") << std::endl;
            std::cout << "   --idist  d         " << _("icon dist (eg: 1)") << std::endl;
            std::cout << "   --zoomf  z         " << _("zoom factor (eg: 1.8 or 2.5)") << std::endl;
            std::cout << "   --jumpf  j         " << _("jump factor (eg: 1.0 or 0.0)") << std::endl;
            std::cout << "   --pos    p         " << _("position:") << std::endl;
            std::cout << "                        " << "top | bottom | left | right | " << std::endl;
            std::cout << "                        " << "center | <bot|top>-<right|left>" << std::endl;
            std::cout << "   --grow             " << _("inverting icons growth") << std::endl;
            std::cout << "   --dblclk ms        " << _("time in ms for double click (0: single click)") << std::endl;
            std::cout << "   --bpress           " << _("icon gets pressed") << std::endl;
            std::cout << "   --vbar             " << _("vertical bar") << std::endl;
            std::cout << "   --balfa  i         " << _("bar alfa (0-100)") << std::endl;
            std::cout << "   --rsize  i         " << _("reflection size in percents (0-100)") << std::endl;
            std::cout << "   --falfa  i         " << _("unfocused bar alfa (0-100)") << std::endl;
            std::cout << "   --filter i         " << _("color filter (0: none 1: hovered 2: others, 3: all)") << std::endl;
            std::cout << "   --fc  0xAARRGGBB   " << _("filter color (default green 0xff00c800)") << std::endl;
            std::cout << "   --nanim  i         " << _("number of animated icons: 1, 3, 5, 7, 9, ...") << std::endl;
            std::cout << "   --panel            " << _("full width panel; these only apply to it:") << std::endl;
            std::cout << "     --clock          " << _("show a clock at the right end") << std::endl;
            std::cout << "     --tray           " << _("system tray left of the clock") << std::endl;
            std::cout << "     --desktops       " << _("desktop switcher") << std::endl;
            std::cout << "     --autohide       " << _("hide the panel until the pointer touches the edge") << std::endl;
            std::cout << "     --pad i          " << _("room above and below the icons") << std::endl;
            std::cout << "     --width i        " << _("panel width in percent of the screen") << std::endl;
            std::cout << "     --bg 0xAARRGGBB  " << _("panel color and opacity") << std::endl;
            std::cout << "   --nofont           " << _("if set disables font rendering") << std::endl;

            std::cout << _("View man(1).") << std::endl;
            return 0;
        }

        /* the panel has its own window and drawing code */
        if (optparser.isSet(OptParser::PANEL))
        {
            PanelOptions po;
            if (optparser.isSet(OptParser::ISIZE))
                po.iconSize = atoi(optparser.getArg(OptParser::ISIZE).c_str());
            if (optparser.isSet(OptParser::PAD))
                po.pad = atoi(optparser.getArg(OptParser::PAD).c_str());
            if (optparser.isSet(OptParser::IDIST))
                po.spacing = atoi(optparser.getArg(OptParser::IDIST).c_str());
            if (optparser.isSet(OptParser::ZOOMF))
                po.zoom = atof(optparser.getArg(OptParser::ZOOMF).c_str());
            if (optparser.isSet(OptParser::WIDTH))
                po.widthPercent = atoi(optparser.getArg(OptParser::WIDTH).c_str());
            if (optparser.isSet(OptParser::BG))
                po.background = strtoul(optparser.getArg(OptParser::BG).c_str(), NULL, 16);
            po.top = optparser.getArg(OptParser::POS) == "top";
            po.taskbar = optparser.isSet(OptParser::TASKBAR);
            po.clock = optparser.isSet(OptParser::CLOCK);
            po.autohide = optparser.isSet(OptParser::AUTOHIDE);
            po.tray = optparser.isSet(OptParser::TRAY);
            po.desktops = optparser.isSet(OptParser::DESKTOPS);
            po.reload = !optparser.isSet(OptParser::NORELOAD);
            po.font = p->getTitle();
            po.configFile = config.getFile();

            Panel thePanel(po, &startArgv[0]);
            thePanel.run();
            return 0;
        }

        /* window configuration */
        if (optparser.isSet(OptParser::ABOVE_DESK))
        {
            barwin.setDockWindow();
            barwin.skipTaskNPager();
            barwin.noDecorations();
            barwin.setSticky();
            barwin.bottomLayer();
        }
        else
        {
            barwin.setOverrideRedirection();
            barwin.lowerWindow();
        }

	barwin.setName(basename(argv[0]));
	
        taskbar = optparser.isSet(OptParser::TASKBAR)?1:0;

        /* tell X what events we're intrested in */
            barwin.selectInput(PointerMotionMask | ExposureMask | 
            ButtonPressMask |ButtonReleaseMask | LeaveWindowMask | 
            EnterWindowMask,taskbar);

        /* Image library set up */
        INIT_IMLIB(barwin.getDisplay(), barwin.getVisual(), barwin.getColormap(),
                barwin.getDrawable(), 2048*2048);

        /* check if double clicking, ms time */
        dblclk_tm = optparser.isSet(OptParser::DBLCLK)?atoi(optparser.getArg(OptParser::DBLCLK).c_str()):0;

        butpress = optparser.isSet(OptParser::BPRESS)?1:0;

        /* check if reload is admited */
        noreload = optparser.isSet(OptParser::NORELOAD)?1:0;

        vertbar = optparser.isSet(OptParser::VBAR)?1:0;
        refl_size = optparser.isSet(OptParser::RSIZE)?atoi(optparser.getArg(OptParser::RSIZE).c_str()):0;

        bool grow = optparser.isSet(OptParser::GROW)?true:false;

        barra = new SuperBar(&barwin, p->getIconName(), p->getTitle(),
                optparser.isSet(OptParser::ISIZE)?atoi(optparser.getArg(OptParser::ISIZE).c_str()):32,
                optparser.isSet(OptParser::IDIST)?atoi(optparser.getArg(OptParser::IDIST).c_str()):1,
                optparser.isSet(OptParser::ZOOMF)?atof(optparser.getArg(OptParser::ZOOMF).c_str()):1.8,
                optparser.isSet(OptParser::JUMPF)?atof(optparser.getArg(OptParser::JUMPF).c_str()):1,
                vertbar,
                4,
                optparser.isSet(OptParser::NANIM)?atoi(optparser.getArg(OptParser::NANIM).c_str()):5,
                optparser.isSet(OptParser::BALFA)?atoi(optparser.getArg(OptParser::BALFA).c_str()):-1,
                optparser.isSet(OptParser::FALFA)?atoi(optparser.getArg(OptParser::FALFA).c_str()):-1,
                optparser.isSet(OptParser::FILTER)?atoi(optparser.getArg(OptParser::FILTER).c_str()):0,
                strtoul((optparser.isSet(OptParser::FC)?optparser.getArg(OptParser::OptParser::FC).c_str():"0xff00c800"), NULL, 16),
                optparser.isSet(OptParser::NOFONT)?0:1,
                optparser.isSet(OptParser::OFFSET)?atoi(optparser.getArg(OptParser::OFFSET).c_str()):0,
                grow);

        mapIcons();

        /* Show the Bar */
        if (optparser.isSet(OptParser::ABOVE_DESK))
        {
            barwin.mapWindow();
            barra->setPosition(optparser.getArg(OptParser::POS));
        }
        else
        {
            barra->setPosition(optparser.getArg(OptParser::POS));
            barwin.mapWindow();
        }
        barwin.lowerWindow();
        barra->refresh();

        /* Event Loop */
        while (true)
        {
            barwin.nextEvent(&ev);
            switch (ev.type)
            {

            case Expose:
                barra->refresh();
                break;

                /* Button Press */
            case ButtonPress:
            //KDE won't honor stacking order and dock property. Lower explicitly
            barwin.lowerWindow();
                switch (ev.xbutton.button)
                {
                case 1:
                    if (butpress!=0)
                    {
                        if (!vertbar)
                        {
                            if ((inum = barra->iconIndex(ev.xbutton.x))!=-1)
                                barra->iconDown(inum);
                        }
                        else
                        {
                            if ((inum = barra->iconIndex(ev.xbutton.y))!=-1)
                                barra->iconDown(inum);
                        }
                    }
                    break;
                case 4: //wheel up
                    //barra->setZoom(barra->getZoom()+0.1);
                    //barra->scaleIcons(ev.xbutton.x);
                    break;
                case 5:
                    //barra->setZoom(barra->getZoom()-0.1);
                    //barra->scaleIcons(ev.xbutton.x);
                    break;
                }
                break;

                /* Button Release */
            case ButtonRelease:
            // some programs like skype miss their exit notification so the icon
            // still remains in the taskbar. Just reload the bar if such icon clicked
                oldXHandler = XSetErrorHandler(eErrorHandler);
                switch (ev.xbutton.button)
                {
                case 3:/* Redraw Bar*/
                    if (!noreload)
                    {
                        /* same command line as at start, so the config is read again */
                        execvp(startArgv[0], &startArgv[0]);
                        std::cout << _("Error run program: ") << startArgv[0] << std::endl;
                    }
                    break;
                case 1:/* Execute Program */
                    if (!vertbar)
                        inum = barra->iconIndex(ev.xbutton.x);
                    else
                        inum = barra->iconIndex(ev.xbutton.y);

                    if (butpress!=0)
                        barra->iconUp(inum);
                    /* Double click time 200 ms */
                    if (barra->iconWinId(inum)) {
                	// raise event may go to a window already gone
                        oldXHandler = XSetErrorHandler(eErrorHandler);
                	barwin.windowAction(barra->iconWinId(inum));
            		(void) XSetErrorHandler(oldXHandler);
            	    } else {
                	if ((ev.xbutton.time - dblclk0 <dblclk_tm || dblclk_tm==0) && inum != -1)
                	{
                    	    if (fork()==0)
                    	    {
                        	execlp("sh", "sh", "-c", barra->iconCommand(inum).c_str(), (char *) NULL);
                        	/* only reached on failure: the child must not go on as a second bar */
                        	std::cout << _("Error run program: ") << barra->iconCommand(inum) << std::endl;
                        	_exit(127);
                    	    }

                	}
                	else dblclk0 = ev.xbutton.time;
            	    }
                    break;
                case 2:/* Iconify window */
	            if (!vertbar)
                        inum = barra->iconIndex(ev.xbutton.x);
                    else
                        inum = barra->iconIndex(ev.xbutton.y);
		    if (barra->iconWinId(inum))
			barwin.windowIconify(barra->iconWinId(inum));
		    break;
                }
                (void) XSetErrorHandler(oldXHandler);
                break;

                /* Motion Notify */
            case MotionNotify:
                if (!vertbar)
                    barra->refresh(ev.xmotion.x);
                else
                    barra->refresh(ev.xmotion.y);
                break;

                /* Leave & Enter Notify */
            case LeaveNotify:
                /* NotifyGrab && Ungrab r notified on B1 click*/
                if (ev.xcrossing.mode!=NotifyGrab && !(ev.xcrossing.state&Button1Mask))
                    barra->refresh();
                //hack for kde multiple notifications in grab mode
                barwin.flushAll();
                break;

            case EnterNotify:
                if (ev.xcrossing.mode!=NotifyUngrab && !(ev.xcrossing.state&Button1Mask))
                {
                    if (!vertbar)
                        barra->refresh(ev.xcrossing.x);
                    else
                        barra->refresh(ev.xcrossing.y);
                }
                break;
            case PropertyNotify:
            {
                char *name = barwin.atomName(ev.xproperty.atom);
                std::string atom = name ? name : "";
                if (name) XFree(name);

                if (taskbar && (atom == "_NET_WM_ICON" || atom == "_NET_CLIENT_LIST"))
                {
                    mapIcons();
                    /* the buffer is new, so the whole bar must be redrawn; a
                     * property event carries no pointer position */
                    barra->refreshUnfocused();
                }
                break;
            }
        	default:
        		break;

            }
        }

    }
    catch (const char *m)
    {
        std::cout << m << std::endl;
    }
    catch (const std::exception &e)
    {
        std::cout << e.what() << std::endl;
    }

    if (barra) delete barra;
    return 0;
}

void corpshandler(int sig)
{
    int saved = errno;
    while (waitpid(-1, NULL, WNOHANG) > 0)
    {
    }
    errno = saved;
}

/* add the launchers once, then keep the running windows after them in sync */
void mapIcons()
{
    static bool firstrun = true;
    static int launchers = 0;
    bool desktopSearch = firstrun;

    if (firstrun)
    {
        std::list<App *>::iterator it = list.begin();
        for (++it; it != list.end(); ++it)
        {
            try
            {
                barra->addIcon((*it)->getIconName(), (*it)->getCommand(),
                        (*it)->getTitle(), 0, NULL, 0, 0, refl_size);
            }
            catch (const std::exception &e)
            {
                std::cout << e.what() << std::endl;
            }
        }

        /* nothing else is read from the config after this */
        for (it = list.begin(); it != list.end(); ++it)
            delete *it;
        list.clear();
        p = NULL;

        launchers = barra->iconsShown();
        firstrun = false;
    }
    else
    {
        while (barra->iconsShown() > launchers)
            barra->removeIcon();
    }

    unsigned long len = 0;
    unsigned char *clients = taskbar ?
        barwin.windowProp(NULL, "_NET_CLIENT_LIST", &len) : NULL;

    if (clients)
    {
        long *array = (long*) clients;
        // in e16 WM, context menus block XQueue to stay on top and focused
        // until closed, and so wbar gets and old _NET_CLIENT_LIST with
        // nonexistent windows there, crashing wbar on quering them.
        // Since no windows to display can appear or disappear during that,
        // we work around the problem by just ignoring BadWindow errors
        oldXHandler = XSetErrorHandler(eErrorHandler);
        for (unsigned long k = 0; k < len; k++)
        {
            Window w = (Window) array[k];

            if (desktopSearch && barwin.issetHint(w, "_NET_WM_WINDOW_TYPE",
                        "_NET_WM_WINDOW_TYPE_DESKTOP"))
                bg_window = w;

            if (barwin.issetHint(w, "_NET_WM_STATE", "_NET_WM_STATE_SKIP_TASKBAR"))
                continue;
            if (!barwin.issetHint(w, "_NET_WM_WINDOW_TYPE", "_NET_WM_WINDOW_TYPE_NORMAL")
                    && barwin.haveAtom(w, "_NET_WM_WINDOW_TYPE"))
                continue;

            std::string title = barwin.windowTitle(w);
            if (title.empty())
                continue;

            int iw = 0, ih = 0;
            unsigned char *icondata = barwin.windowIcon(w, &iw, &ih);
            std::string icon;
            if (!icondata)
                icon = std::string(PIXMAPDIR) + "/" + PACKAGE_NAME + "/questionmark.png";

            barwin.selectWindowInput(w);
            try
            {
                barra->addIcon(icon, "", title, w, icondata, iw, ih, refl_size);
            }
            catch (const std::exception &e)
            {
                std::cout << e.what() << std::endl;
            }
            free(icondata);
        }
        XSync(barwin.getDisplay(), False);
        (void) XSetErrorHandler(oldXHandler);
        XFree(clients);
    }

    barra->scale();
}

static int eErrorHandler(Display *display, XErrorEvent *theEvent)
{	
	std::cout << "error code:" << (int) theEvent->error_code 
		<< " request code:" << (int) theEvent->request_code << std::endl;
	return 0;
}

