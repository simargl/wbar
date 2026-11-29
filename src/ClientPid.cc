/* Speaks the protocol itself, so that libXRes is not needed. Xlibint.h
 * defines macros such as min and max, so this stays in its own file. */
#include <stdlib.h>
#include <X11/Xlibint.h>
#include "ClientPid.h"

#define QUERY_CLIENT_IDS 4
#define LOCAL_PID_MASK 2

struct QueryClientIdsReq
{
    CARD8 reqType, minor;
    CARD16 length;
    CARD32 numSpecs;
    CARD32 client, mask; /* the one thing asked about */
};

struct QueryClientIdsReply
{
    BYTE type, pad1;
    CARD16 sequenceNumber;
    CARD32 length, numIds;
    CARD32 pad[5];
};

long clientPid(Display *dpy, Window w)
{
    int opcode, event, error;
    if (!XQueryExtension(dpy, "X-Resource", &opcode, &event, &error))
        return 0;

    long pid = 0;
    LockDisplay(dpy);

    QueryClientIdsReq *req = (QueryClientIdsReq *)_XGetRequest(dpy, opcode,
            sizeof(QueryClientIdsReq));
    req->minor = QUERY_CLIENT_IDS;
    req->numSpecs = 1;
    req->client = w; /* any resource of a client stands for it */
    req->mask = LOCAL_PID_MASK;

    QueryClientIdsReply reply;
    if (_XReply(dpy, (xReply *)&reply, 0, xFalse) && reply.length)
    {
        /* each answer: client, mask, length in bytes, then the value */
        unsigned long words = reply.length;
        CARD32 *data = words < 1024 ? (CARD32 *)malloc(words * 4) : NULL;
        if (data)
        {
            _XRead(dpy, (char *)data, words * 4);
            if (words >= 4 && reply.numIds && data[2] >= 4)
                pid = data[3];
            free(data);
        }
        else
            _XEatDataWords(dpy, words);
    }

    UnlockDisplay(dpy);
    SyncHandle();
    return pid;
}
