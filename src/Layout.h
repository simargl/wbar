#ifndef _LAYOUT_H_
#define _LAYOUT_H_

/* measures shared by layout and drawing */
#define HIDDEN_ROWS 2        /* strip left at the edge by autohide */
#define BUTTON_ROOM 16       /* width of a button beyond its icon */
#define EDGE 8               /* beside the first and last button */
#define CARD_W 216           /* a window in the preview */
#define CARD_H 158
#define THUMB_W 200
#define THUMB_H 120
#define CARD_HEAD 22
#define CARD_GAP 6
#define CLOSE_SIZE 22         /* the x at the top right of a card */
#define TIP_DELAY_MS 500
#define TIP_SWITCH_MS 400 /* rest on another button before an open preview changes to it */
#define TIP_GRACE_MS 600  /* an open preview waits this long for the pointer to come back */
#define DESK_CELL 22         /* desktop switcher buttons */
#define DESK_GAP 4
#define DESK_MARGIN 6

#endif
