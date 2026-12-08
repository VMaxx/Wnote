/*
 * WNote - a Windows Notepad work-alike for AmigaOS 3.1+ (Kickstart V39)
 *
 * Features (mirroring Windows Notepad):
 *   File   : New, Open..., Save, Save As..., Print..., Exit
 *   Edit   : Undo (single level, undo-of-undo = redo), Cut, Copy, Paste,
 *            Delete, Find..., Find Next (F3), Find Previous (Shift+F3),
 *            Replace..., Go To..., Select All, Time/Date (F5)
 *   Format : Word Wrap, Font...
 *   View   : Status Bar (Ln/Col and line-ending type)
 *   Help   : About
 *   - "*Untitled - Notepad" style title, save-changes prompt on New/Open/Exit
 *   - Resizable window with border scrollbars, mouse selection,
 *     double-click word select, shift-click, drag auto-scroll, mouse wheel
 *   - Shared clipboard (IFF FTXT on clipboard.device unit 0)
 *   - Windows (CRLF), Amiga (LF) and old Mac (CR) line endings are detected
 *     and kept on save; Format menu converts between them
 *   - Safe save: writes a temp file, then replaces the original, so a full
 *     disk or write error never destroys the existing file
 *   - Open files from the Shell, by icon (default tool / shift-click),
 *     or by dropping icons on the window (AppWindow)
 *   - Settings (font, wrap, status bar, window box) kept in ENV(ARC):WNote.prefs
 *
 * Keys (Windows style, Ctrl based; Right-Amiga menu shortcuts also work):
 *   Ctrl+N/O/S/P        New / Open / Save (Ctrl+Shift+S = Save As) / Print
 *   Ctrl+Z/X/C/V/A      Undo / Cut / Copy / Paste / Select All
 *   Ctrl+F/H/G          Find / Replace / Go To
 *   F3, Shift+F3, F5    Find Next / Find Previous / Time-Date
 *   Shift+Del, Ctrl+Ins, Shift+Ins   Cut / Copy / Paste
 *   Arrows (+Shift to select), Ctrl+Left/Right word, Ctrl+Bksp/Del word delete
 *   Home/End/PgUp/PgDn (PC keyboard) - or Alt+Left/Right (line start/end),
 *   Alt+Up/Down (page), Ctrl+Up/Down or Ctrl+Home/End (document start/end)
 *
 * Build (examples):
 *   vbcc     : vc +aos68k -c99 -O2 -o WNote wnote.c -lamiga
 *   gcc      : m68k-amigaos-gcc -O2 -noixemul -o WNote wnote.c
 *   SAS/C    : sc wnote.c LINK PROGRAMNAME=WNote
 *              (without LINK, sc only compiles to wnote.o)
 */

#include <exec/types.h>
#include <exec/tasks.h>
#include <exec/memory.h>
#include <dos/dos.h>
#include <dos/dosextens.h>
#include <intuition/intuition.h>
#include <intuition/intuitionbase.h>
#include <intuition/classes.h>
#include <intuition/classusr.h>
#include <intuition/gadgetclass.h>
#include <intuition/imageclass.h>
#include <intuition/icclass.h>
#include <graphics/gfx.h>
#include <graphics/gfxbase.h>
#include <graphics/rastport.h>
#include <graphics/text.h>
#include <graphics/regions.h>
#include <libraries/gadtools.h>
#include <libraries/asl.h>
#include <libraries/iffparse.h>
#include <libraries/diskfont.h>
#include <devices/inputevent.h>
#include <workbench/workbench.h>
#include <workbench/startup.h>
#include <utility/tagitem.h>

#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/intuition.h>
#include <proto/graphics.h>
#include <proto/layers.h>
#include <proto/gadtools.h>
#include <proto/asl.h>
#include <proto/iffparse.h>
#include <proto/diskfont.h>
#include <proto/keymap.h>
#include <proto/wb.h>

#include <string.h>
#include <stdio.h>

/* single place for the version: used by $VER and the About box */
#define WNOTE_VERSION "1.1"
#define WNOTE_DATE    "07.12.2026"

const char verstag[] = "$VER: WNote " WNOTE_VERSION " (" WNOTE_DATE ")";

/* ------------------------------------------------------------------ */
/*  Constants                                                          */
/* ------------------------------------------------------------------ */

#define APPNAME      "Notepad"
#define TABSTOP      8
#define PATHLEN      512
#define FINDLEN      256
#define BIGROW       0x7FFFFFFFL

/* border gadget IDs */
#define GID_VPROP    1
#define GID_HPROP    2
#define GID_UP       3
#define GID_DOWN     4
#define GID_LEFT     5
#define GID_RIGHT    6

/* dialog gadget IDs */
#define DG_FINDSTR   1
#define DG_REPLSTR   2
#define DG_FINDNEXT  3
#define DG_REPLACE   4
#define DG_REPLALL   5
#define DG_CANCEL    6
#define DG_CASE      7
#define DG_WRAP      8
#define DG_DIR       9
#define DG_LINE      10
#define DG_OK        11

/* commands (menu user data) */
enum {
    CMD_NONE = 0,
    CMD_NEW, CMD_OPEN, CMD_SAVE, CMD_SAVEAS, CMD_PRINT, CMD_EXIT,
    CMD_UNDO, CMD_CUT, CMD_COPY, CMD_PASTE, CMD_DELETE,
    CMD_FIND, CMD_FINDNEXT, CMD_FINDPREV, CMD_REPLACE, CMD_GOTO,
    CMD_SELALL, CMD_TIMEDATE,
    CMD_WRAP, CMD_FONT, CMD_EOL_CRLF, CMD_EOL_LF, CMD_EOL_CR,
    CMD_STATUS,
    CMD_ABOUT,
    CMD_COUNT
};

/* undo kinds */
enum { UK_OTHER = 0, UK_TYPE, UK_BACK, UK_DEL };

/* line ending of the file on disk (the buffer always uses '\n') */
enum { EOL_LF = 0, EOL_CRLF, EOL_CR };

/* raw key codes */
#define RAW_TAB      0x42
#define RAW_RETURN   0x44
#define RAW_ENTER    0x43
#define RAW_BACKSP   0x41
#define RAW_DEL      0x46
#define RAW_ESC      0x45
#define RAW_UP       0x4C
#define RAW_DOWN     0x4D
#define RAW_RIGHT    0x4E
#define RAW_LEFT     0x4F
#define RAW_F1       0x50
#define RAW_F3       0x52
#define RAW_F5       0x54
#define RAW_HELP     0x5F
#define RAW_INSERT   0x47
#define RAW_PGUP     0x48
#define RAW_PGDN     0x49
#define RAW_HOME     0x70
#define RAW_END      0x71
#define RAW_WHEELUP  0x7A
#define RAW_WHEELDN  0x7B

#define QUAL_SHIFT   (IEQUALIFIER_LSHIFT | IEQUALIFIER_RSHIFT)
#define QUAL_ALT     (IEQUALIFIER_LALT | IEQUALIFIER_RALT)
#define QUAL_CTRL    (IEQUALIFIER_CONTROL)
#define QUAL_AMIGA   (IEQUALIFIER_LCOMMAND | IEQUALIFIER_RCOMMAND)

#define ID_FTXT      MAKE_ID('F','T','X','T')
#define ID_CHRS      MAKE_ID('C','H','R','S')

/* ------------------------------------------------------------------ */
/*  Library bases                                                      */
/* ------------------------------------------------------------------ */

struct IntuitionBase *IntuitionBase = NULL;
struct GfxBase       *GfxBase       = NULL;
struct Library       *LayersBase    = NULL;
struct Library       *GadToolsBase  = NULL;
struct Library       *AslBase       = NULL;
struct Library       *KeymapBase    = NULL;
struct Library       *IFFParseBase  = NULL;   /* optional: clipboard */
struct Library       *DiskfontBase  = NULL;   /* optional: disk fonts */
struct Library       *WorkbenchBase = NULL;   /* optional: AppWindow */

/* ------------------------------------------------------------------ */
/*  Document state                                                     */
/* ------------------------------------------------------------------ */

static UBYTE *buf     = NULL;     /* text, '\n' line separators        */
static LONG   len     = 0;
static LONG   cap     = 0;

static LONG  *rowStart = NULL;    /* display rows (wrapped lines)      */
static LONG  *rowLine  = NULL;    /* logical line number of each row   */
static LONG   nrows    = 0;
static LONG   rowCap   = 0;

static LONG  *tmpStart = NULL;    /* scratch for incremental relayout  */
static LONG  *tmpLine  = NULL;
static LONG   tmpCap   = 0;

static LONG   cursor = 0, anchor = 0;
static LONG   desiredX = -1;      /* sticky column for Up/Down         */
static LONG   topRow = 0, scrollX = 0;
static LONG   maxLineW = 0;       /* widest line in pixels (no wrap)   */

static BOOL   wordWrap  = FALSE;
static BOOL   statusBar = TRUE;
static BOOL   modified  = FALSE;
static int    eolMode   = EOL_LF; /* line ending used when saving      */
static char   fileName[PATHLEN];
static char   lastDrawer[PATHLEN];

/* undo (single level, like Notepad) */
static struct {
    LONG   pos;
    LONG   insLen;     /* length of text currently in buffer at pos   */
    UBYTE *del;        /* text that was there before                  */
    LONG   delLen;
    LONG   delCap;
    int    kind;
    BOOL   valid;
} undo;
static BOOL undoOpen = FALSE;     /* may coalesce with next edit       */

/* find / replace */
static char findStr[FINDLEN];
static char replStr[FINDLEN];
static BOOL matchCase  = FALSE;
static BOOL wrapAround = FALSE;
static BOOL searchUp   = FALSE;

/* ------------------------------------------------------------------ */
/*  GUI state                                                          */
/* ------------------------------------------------------------------ */

static struct Screen   *scr      = NULL;
static struct DrawInfo *dri      = NULL;
static APTR             vi       = NULL;
static struct Window   *win      = NULL;
static struct Window   *reqWin   = NULL;  /* parent for EasyRequests */
static struct RastPort *rp       = NULL;
static struct Menu     *menuStrip = NULL;
static struct TextFont *scrFont  = NULL;

static struct TextFont *edFont   = NULL;
static char             edFontName[64];
static UWORD            edFontSize = 0;
static WORD   lineH = 8, baseLine = 6, charW = 8, tabW = 64;
static BOOL   fixedFont = TRUE;

static WORD   textL, textT, textR, textB, viewW, viewH, statusH;
static LONG   visRows = 1, drawRows = 1;
static LONG   wrapW = 100;
static struct Region *clipRgn = NULL;

static UWORD  penBG, penFG, penSelBG, penSelFG;

static APTR   sizeImg = NULL, upImg = NULL, downImg = NULL,
              leftImg = NULL, rightImg = NULL;
static struct Gadget *vProp = NULL, *hProp = NULL, *upBtn = NULL,
                     *downBtn = NULL, *leftBtn = NULL, *rightBtn = NULL;
static UWORD  vShift = 0, hShift = 0;
static LONG   vCache[3] = { -1, -1, -1 }, hCache[3] = { -1, -1, -1 };

static struct MsgPort   *appPort = NULL;
static struct AppWindow *appWin  = NULL;

static struct Requester blockReq;
static int    blockCount = 0;
static BOOL   blockOK = FALSE;

/* view bookkeeping */
static BOOL   dirtyAll = TRUE;
static LONG   dirtyA = BIGROW, dirtyB = -1;
static BOOL   needEnsure = FALSE;
static LONG   shownTop = -1, shownScrollX = -1;
static LONG   shownCursor = -1, shownCursorRow = -1;
static LONG   shownSelA = 0, shownSelB = 0;
static LONG   caretRow = 0;
static LONG   lastLn = -1, lastCol = -1;
static BOOL   titleDirty = TRUE, shownModified = FALSE;
static char   titleBuf[PATHLEN + 32];
static BYTE   menuState[CMD_COUNT];

static void SyncEolMenu(void);
static void SetEol(int mode);

/* mouse */
static BOOL   dragging = FALSE;

/* diagnostics: SetEnv WNote.debug 1 */
static BOOL   debugMode = FALSE;
static char   dbgText[96];
static ULONG  lastSecs = 0, lastMicros = 0;
static LONG   lastClickPos = -1;

/* window box from prefs */
static WORD   prefL = -1, prefT = -1, prefW = -1, prefH = -1;

static struct TextAttr topaz8 = { (STRPTR)"topaz.font", 8, 0, 0 };

/* ------------------------------------------------------------------ */
/*  Small helpers                                                      */
/* ------------------------------------------------------------------ */

static UBYTE Lower(UBYTE c)
{
    if ((c >= 'A' && c <= 'Z') || (c >= 0xC0 && c <= 0xDE && c != 0xD7))
        return (UBYTE)(c + 32);
    return c;
}

static BOOL IsWordChar(UBYTE c)
{
    return (BOOL)((c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') ||
                  (c >= 'a' && c <= 'z') || c == '_' ||
                  (c >= 0xC0 && c != 0xD7 && c != 0xF7));
}

static BOOL IsSpace(UBYTE c) { return (BOOL)(c == ' ' || c == '\t'); }

/* own GetTagData() so we don't need utility.library */
static BOOL FindTag(struct TagItem *t, ULONG tag, ULONG *val)
{
    while (t) {
        switch (t->ti_Tag) {
            case TAG_DONE:   return FALSE;
            case TAG_IGNORE: break;
            case TAG_MORE:   t = (struct TagItem *)t->ti_Data; continue;
            case TAG_SKIP:   t += t->ti_Data; break;
            default:
                if (t->ti_Tag == tag) { *val = t->ti_Data; return TRUE; }
        }
        t++;
    }
    return FALSE;
}

static LONG ParseNum(char **pp)
{
    char *p = *pp; LONG v = 0; BOOL neg = FALSE;
    while (*p == ' ' || *p == ',' || *p == '/') p++;
    if (*p == '-') { neg = TRUE; p++; }
    while (*p >= '0' && *p <= '9') v = v * 10 + (*p++ - '0');
    *pp = p;
    return neg ? -v : v;
}

static void SelRange(LONG *a, LONG *b)
{
    if (anchor < cursor) { *a = anchor; *b = cursor; }
    else                 { *a = cursor; *b = anchor; }
}

static BOOL HasSel(void) { return (BOOL)(anchor != cursor); }

static char *DisplayName(void)
{
    return fileName[0] ? (char *)FilePart((STRPTR)fileName) : "Untitled";
}

/* ------------------------------------------------------------------ */
/*  Blocking & requesters                                              */
/* ------------------------------------------------------------------ */

static void Block(void)
{
    if (blockCount++ == 0 && win) {
        InitRequester(&blockReq);
        blockOK = Request(&blockReq, win);
        SetWindowPointer(win, WA_BusyPointer, TRUE, TAG_DONE);
    }
}

static void Unblock(void)
{
    if (--blockCount == 0 && win) {
        if (blockOK) EndRequest(&blockReq, win);
        blockOK = FALSE;
        SetWindowPointer(win, TAG_DONE);
    }
}

static void Busy(BOOL on)
{
    if (!win) return;
    if (on) SetWindowPointer(win, WA_BusyPointer, TRUE, TAG_DONE);
    else if (blockCount == 0) SetWindowPointer(win, TAG_DONE);
}

static LONG Req(const char *gads, const char *body, APTR a1, APTR a2, APTR a3)
{
    struct EasyStruct es;
    APTR args[3];
    LONG r;

    es.es_StructSize   = sizeof(struct EasyStruct);
    es.es_Flags        = 0;
    es.es_Title        = (UBYTE *)APPNAME;
    es.es_TextFormat   = (UBYTE *)body;
    es.es_GadgetFormat = (UBYTE *)gads;
    args[0] = a1; args[1] = a2; args[2] = a3;

    Block();
    r = EasyRequestArgs(reqWin ? reqWin : win, &es, NULL, args);
    Unblock();
    return r;
}

static void IoReq(const char *msg, const char *name)
{
    char err[100];
    Fault(IoErr(), NULL, (STRPTR)err, sizeof(err));
    Req("OK", "%s\n\n%s\n\n%s", (APTR)msg, (APTR)name, (APTR)err);
}

static void NoMem(void)
{
    Req("OK", "Not enough memory to complete this operation.", NULL, NULL, NULL);
}

/* ------------------------------------------------------------------ */
/*  Storage                                                            */
/* ------------------------------------------------------------------ */

static BOOL EnsureCap(LONG need)
{
    UBYTE *nb; LONG nc;
    if (need + 1 <= cap) return TRUE;
    nc = need + need / 2 + 4096;
    if (!(nb = AllocVec(nc, MEMF_ANY))) return FALSE;
    if (buf) { if (len) CopyMem(buf, nb, len); FreeVec(buf); }
    buf = nb; cap = nc;
    return TRUE;
}

static BOOL GrowLongs(LONG **a, LONG **b, LONG *capp, LONG need, LONG used)
{
    LONG *na, *nb, nc;
    if (need <= *capp) return TRUE;
    nc = need + need / 2 + 256;
    na = AllocVec(nc * sizeof(LONG), MEMF_ANY);
    nb = AllocVec(nc * sizeof(LONG), MEMF_ANY);
    if (!na || !nb) {
        if (na) FreeVec(na);
        if (nb) FreeVec(nb);
        return FALSE;
    }
    if (*a) { if (used) CopyMem(*a, na, used * sizeof(LONG)); FreeVec(*a); }
    if (*b) { if (used) CopyMem(*b, nb, used * sizeof(LONG)); FreeVec(*b); }
    *a = na; *b = nb; *capp = nc;
    return TRUE;
}

/* ------------------------------------------------------------------ */
/*  Text measuring                                                     */
/* ------------------------------------------------------------------ */

static LONG RunWidth(UBYTE *s, LONG n)
{
    LONG w = 0, k;
    if (fixedFont) return n * charW;
    while (n > 0) {
        k = n > 1000 ? 1000 : n;
        w += TextLength(rp, (STRPTR)s, (UWORD)k);
        s += k; n -= k;
    }
    return w;
}

/* pixel width of buf[s..p) where s is a row start */
static LONG MeasureX(LONG s, LONG p)
{
    LONG x = 0, i = s, j;
    while (i < p) {
        if (buf[i] == '\t') { x = (x / tabW + 1) * tabW; i++; }
        else {
            j = i;
            while (j < p && buf[j] != '\t' && j - i < 1000) j++;
            x += RunWidth(buf + i, j - i);
            i = j;
        }
    }
    return x;
}

/* how many chars from s (not past e) fit into maxW pixels */
static LONG FitChars(LONG s, LONG e, LONG maxW)
{
    LONG x = 0, i = s, j, nx, c, w;
    struct TextExtent te;

    while (i < e) {
        if (buf[i] == '\t') {
            nx = (x / tabW + 1) * tabW;
            if (nx > maxW) break;
            x = nx; i++;
        } else {
            j = i;
            while (j < e && buf[j] != '\t' && j - i < 1000) j++;
            if (fixedFont) {
                c = (maxW - x) / charW;
                if (c < j - i) { i += c; break; }
                x += (j - i) * charW; i = j;
            } else {
                w = TextLength(rp, (STRPTR)(buf + i), (UWORD)(j - i));
                if (x + w <= maxW) { x += w; i = j; }
                else {
                    c = TextFit(rp, (STRPTR)(buf + i), (UWORD)(j - i), &te, NULL, 1,
                                (UWORD)(maxW - x), 32767);
                    i += c;
                    break;
                }
            }
        }
    }
    return i - s;
}

/* char position in buf[s..e) nearest to pixel X */
static LONG PosFromX(LONG s, LONG e, LONG X)
{
    LONG x = 0, i = s, nx;
    if (X <= 0) return s;
    while (i < e) {
        if (buf[i] == '\t') nx = (x / tabW + 1) * tabW;
        else                nx = x + RunWidth(buf + i, 1);
        if (X < x + (nx - x) / 2) return i;
        x = nx; i++;
    }
    return e;
}

/* ------------------------------------------------------------------ */
/*  Row layout                                                         */
/* ------------------------------------------------------------------ */

static LONG RowOfPos(LONG p)
{
    LONG lo = 0, hi = nrows - 1, mid;
    if (p <= 0 || nrows <= 1) return 0;
    while (lo < hi) {
        mid = (lo + hi + 1) / 2;
        if (rowStart[mid] <= p) lo = mid; else hi = mid - 1;
    }
    return lo;
}

/* row content end, excluding the line feed */
static LONG RowEnd(LONG r)
{
    LONG e;
    if (r + 1 >= nrows) return len;
    e = rowStart[r + 1];
    if (buf[e - 1] == '\n') e--;
    return e;
}

/* last position the caret may take inside row r */
static LONG RowCaretEnd(LONG r)
{
    LONG e;
    if (r + 1 < nrows && buf[rowStart[r + 1] - 1] != '\n') {
        e = rowStart[r + 1] - 1;
        return e < rowStart[r] ? rowStart[r] : e;
    }
    return RowEnd(r);
}

/*
 * Lay out one display row starting at s.
 * Returns the start of the next row, or -1 if this is the last row.
 * *ce receives the end of visible content.
 */
static LONG NextRow(LONG s, LONG *ce)
{
    LONG e = s, lim, fit, brk, b;
    BOOL hardEnd;

    lim = wordWrap ? s + wrapW + 2 : len;
    if (lim > len) lim = len;
    while (e < lim && buf[e] != '\n') e++;
    hardEnd = (BOOL)(e == len || buf[e] == '\n');

    if (!wordWrap || e == s) {
        *ce = e;
        return (e < len) ? e + 1 : -1;
    }

    fit = FitChars(s, e, wrapW);
    if (s + fit >= e) {
        *ce = e;
        if (hardEnd) return (e < len) ? e + 1 : -1;
        return e;
    }
    if (fit < 1) fit = 1;
    brk = s + fit;

    if (IsSpace(buf[brk])) {
        /* trailing blanks hang on this row, like Notepad */
        while (brk < e && IsSpace(buf[brk])) brk++;
        if (brk >= e) {
            *ce = e;
            if (hardEnd) return (e < len) ? e + 1 : -1;
            return e;
        }
    } else {
        b = brk;
        while (b > s && !IsSpace(buf[b - 1])) b--;
        if (b > s) brk = b;
    }
    *ce = brk;
    return brk;
}

static void LayoutAll(void)
{
    LONG s = 0, line = 0, n, ce, w;

    nrows = 0;
    maxLineW = 0;
    for (;;) {
        if (!GrowLongs(&rowStart, &rowLine, &rowCap, nrows + 1, nrows)) break;
        rowStart[nrows] = s;
        rowLine[nrows]  = line;
        nrows++;
        n = NextRow(s, &ce);
        if (!wordWrap) {
            w = MeasureX(s, ce);
            if (w > maxLineW) maxLineW = w;
        }
        if (n < 0) break;
        if (buf[n - 1] == '\n') line++;
        s = n;
    }
    if (nrows == 0) {               /* out of memory fallback */
        if (GrowLongs(&rowStart, &rowLine, &rowCap, 1, 0)) {
            rowStart[0] = 0; rowLine[0] = 0; nrows = 1;
        }
    }
    dirtyAll = TRUE;
}

/*
 * Re-layout after an edit. Rows before r0 are unchanged. The edit replaced
 * old [pos, editEndOld) with new [pos, editEndNew). Lays out rows until it
 * re-joins the old row table at a logical-line boundary, then splices.
 */
static void Relayout(LONG r0, LONG editEndNew, LONG editEndOld,
                     LONG delta, LONG lineDelta, LONG *chgFirst, LONG *chgLast)
{
    LONG s, line, n, ce, k, cnt = 0, lo, hi, mid, old, found, tail, newN, i, w;

    s = rowStart[r0];
    line = rowLine[r0];
    k = nrows;

    for (;;) {
        if (!GrowLongs(&tmpStart, &tmpLine, &tmpCap, cnt + 1, cnt)) break;
        tmpStart[cnt] = s;
        tmpLine[cnt]  = line;
        cnt++;
        n = NextRow(s, &ce);
        if (!wordWrap) {
            w = MeasureX(s, ce);
            if (w > maxLineW) maxLineW = w;
        }
        if (n < 0) { k = nrows; break; }
        if (buf[n - 1] == '\n') line++;
        s = n;

        if (s >= editEndNew && buf[s - 1] == '\n') {
            old = s - delta;
            if (old >= editEndOld) {
                lo = r0; hi = nrows - 1; found = -1;
                while (lo <= hi) {
                    mid = (lo + hi) / 2;
                    if (rowStart[mid] == old) { found = mid; break; }
                    if (rowStart[mid] < old) lo = mid + 1; else hi = mid - 1;
                }
                if (found >= 0) { k = found; break; }
            }
        }
    }

    tail = nrows - k;
    newN = r0 + cnt + tail;
    if (!GrowLongs(&rowStart, &rowLine, &rowCap, newN, nrows)) {
        LayoutAll();
        *chgFirst = 0; *chgLast = -1;
        return;
    }
    if (tail > 0) {
        memmove(&rowStart[r0 + cnt], &rowStart[k], tail * sizeof(LONG));
        memmove(&rowLine[r0 + cnt],  &rowLine[k],  tail * sizeof(LONG));
        for (i = r0 + cnt; i < newN; i++) {
            rowStart[i] += delta;
            rowLine[i]  += lineDelta;
        }
    }
    for (i = 0; i < cnt; i++) {
        rowStart[r0 + i] = tmpStart[i];
        rowLine[r0 + i]  = tmpLine[i];
    }
    nrows = newN;

    *chgFirst = r0;
    *chgLast  = (cnt == k - r0) ? r0 + cnt - 1 : -1;
}

/* ------------------------------------------------------------------ */
/*  Drawing                                                            */
/* ------------------------------------------------------------------ */

static void Dirty(LONG a, LONG b)
{
    if (a > b) { LONG t = a; a = b; b = t; }
    if (a < dirtyA) dirtyA = a;
    if (b > dirtyB) dirtyB = b;
}

static void DirtyPos(LONG a, LONG b)
{
    Dirty(RowOfPos(a), RowOfPos(b));
}

/* buffer position of the first visible row (topRow may be out of range) */
static LONG TopPos(void)
{
    LONG t = topRow;
    if (!rowStart || nrows <= 0) return 0;
    if (t >= nrows) t = nrows - 1;
    if (t < 0) t = 0;
    return rowStart[t];
}

static void ComputeLayout(void)
{
    struct Rectangle r;
    LONG bottom;

    statusH = scrFont->tf_YSize + 5;
    textL = win->BorderLeft + 2;
    textT = win->BorderTop + 1;
    textR = win->Width - win->BorderRight - 3;
    bottom = win->Height - win->BorderBottom - 1;
    if (statusBar) bottom -= statusH;
    textB = (WORD)bottom;
    if (textR < textL) textR = textL;
    if (textB < textT) textB = textT;

    viewW = textR - textL + 1;
    viewH = textB - textT + 1;
    visRows = viewH / lineH;
    if (visRows < 1) visRows = 1;
    drawRows = (viewH + lineH - 1) / lineH;
    if (drawRows < 1) drawRows = 1;

    wrapW = viewW - 3;
    if (wrapW < charW) wrapW = charW;

    if (clipRgn) ClearRegion(clipRgn);
    else clipRgn = NewRegion();
    if (clipRgn) {
        r.MinX = textL; r.MinY = textT; r.MaxX = textR; r.MaxY = textB;
        OrRectRegion(clipRgn, &r);
    }
}

static void FillSpan(LONG a, LONG b, WORD y, BOOL sel)
{
    if (a < textL) a = textL;
    if (b > textR) b = textR;
    if (a > b) return;
    SetAPen(rp, sel ? penSelBG : penBG);
    RectFill(rp, (WORD)a, y, (WORD)b, (WORD)(y + lineH - 1));
}

static void DrawRow(LONG r)
{
    LONG s, e, i, j, lim, x, nx, w, ss, se, px, cx;
    LONG x0 = (LONG)textL - scrollX;
    WORD y;
    BOOL sel;

    if (r < topRow || r >= topRow + drawRows) return;
    y = (WORD)(textT + (r - topRow) * lineH);

    if (r >= nrows) {
        SetAPen(rp, penBG);
        RectFill(rp, textL, y, textR, (WORD)(y + lineH - 1));
        return;
    }

    s = rowStart[r];
    e = RowEnd(r);
    SelRange(&ss, &se);
    x = 0; i = s;

    while (i < e) {
        if (x0 + x > textR) break;
        sel = (BOOL)(i >= ss && i < se);
        if (buf[i] == '\t') {
            nx = (x / tabW + 1) * tabW;
            FillSpan(x0 + x, x0 + nx - 1, y, sel);
            x = nx; i++;
            continue;
        }
        lim = e;
        if (sel) { if (se < lim) lim = se; }
        else if (ss < se && ss > i && ss < lim) lim = ss;
        j = i;
        while (j < lim && buf[j] != '\t' && j - i < 256) j++;
        w = RunWidth(buf + i, j - i);
        if (x0 + x + w > textL) {
            SetABPenDrMd(rp, sel ? penSelFG : penFG, sel ? penSelBG : penBG, JAM2);
            Move(rp, (WORD)(x0 + x), (WORD)(y + baseLine));
            Text(rp, (STRPTR)(buf + i), (UWORD)(j - i));
        }
        x += w; i = j;
    }

    px = x0 + x;
    if (px < textL) px = textL;
    if (px <= textR) {
        SetAPen(rp, penBG);
        RectFill(rp, (WORD)px, y, textR, (WORD)(y + lineH - 1));
    }

    if (r == caretRow) {
        cx = x0 + MeasureX(s, cursor);
        if (cx >= textL - 1 && cx <= textR) {
            SetAPen(rp, penFG);
            RectFill(rp, (WORD)(cx < textL ? textL : cx), y,
                     (WORD)(cx + 1 > textR ? textR : cx + 1), (WORD)(y + lineH - 1));
        }
    }
}

static void DrawRows(LONG a, LONG b)
{
    struct Region *old = NULL;
    LONG r;
    if (clipRgn) old = InstallClipRegion(win->WLayer, clipRgn);
    for (r = a; r <= b; r++) DrawRow(r);
    if (clipRgn) InstallClipRegion(win->WLayer, old);
}

static void DrawStatus(BOOL force)
{
    char s1[48];
    const char *s2;
    LONG ln, col, p;
    WORD x0, x1, y, w, xa, xb;

    if (!statusBar) return;

    ln = rowLine[caretRow] + 1;
    p = cursor;
    while (p > 0 && buf[p - 1] != '\n') p--;
    col = cursor - p + 1;
    if (!force && !debugMode && ln == lastLn && col == lastCol) return;
    lastLn = ln; lastCol = col;

    sprintf(s1, "Ln %ld, Col %ld", (long)ln, (long)col);
    s2 = eolMode == EOL_CRLF ? "Windows (CRLF)" :
         eolMode == EOL_CR   ? "Mac (CR)"       : "Amiga (LF)";

    x0 = win->BorderLeft;
    x1 = win->Width - win->BorderRight - 1;
    y  = textB + 1;
    w  = x1 - x0;
    xa = x0 + (w * 55) / 100;
    xb = x0 + (w * 78) / 100;

    SetDrMd(rp, JAM1);
    SetAPen(rp, dri->dri_Pens[BACKGROUNDPEN]);
    RectFill(rp, x0, (WORD)(y + 1), x1, (WORD)(y + statusH - 1));
    SetAPen(rp, dri->dri_Pens[SHADOWPEN]);
    Move(rp, x0, y); Draw(rp, x1, y);
    Move(rp, (WORD)(xa - 6), (WORD)(y + 2)); Draw(rp, (WORD)(xa - 6), (WORD)(y + statusH - 2));
    Move(rp, (WORD)(xb - 6), (WORD)(y + 2)); Draw(rp, (WORD)(xb - 6), (WORD)(y + statusH - 2));

    SetFont(rp, scrFont);
    SetAPen(rp, dri->dri_Pens[TEXTPEN]);
    Move(rp, xa, (WORD)(y + 3 + scrFont->tf_Baseline));
    Text(rp, (STRPTR)s1, (UWORD)strlen(s1));
    Move(rp, xb, (WORD)(y + 3 + scrFont->tf_Baseline));
    Text(rp, (STRPTR)s2, (UWORD)strlen(s2));
    if (debugMode) {
        sprintf(dbgText + 40, "rows %ld wrap %d w %ld",
                (long)nrows, wordWrap ? 1 : 0, (long)wrapW);
        Move(rp, (WORD)(x0 + 4), (WORD)(y + 3 + scrFont->tf_Baseline));
        Text(rp, (STRPTR)dbgText, (UWORD)strlen(dbgText));
        Text(rp, (STRPTR)" ", 1);
        Text(rp, (STRPTR)(dbgText + 40), (UWORD)strlen(dbgText + 40));
    }
    SetFont(rp, edFont);
}

static void SetProp(struct Gadget *g, LONG total, LONG vis, LONG top,
                    LONG *cache, UWORD *shift)
{
    UWORD sh = 0;
    LONG v;
    if (!g) return;
    if (cache[0] == total && cache[1] == vis && cache[2] == top) return;
    cache[0] = total; cache[1] = vis; cache[2] = top;
    while ((total >> sh) > 30000) sh++;
    *shift = sh;
    v = vis >> sh; if (v < 1) v = 1;
    if (SetGadgetAttrs(g, win, NULL,
                       PGA_Total,   (ULONG)(total >> sh),
                       PGA_Visible, (ULONG)v,
                       PGA_Top,     (ULONG)(top >> sh),
                       TAG_DONE))
        RefreshGList(g, win, NULL, 1);
}

static LONG HMax(void)
{
    LONG m = maxLineW - viewW / 2;
    return m < 0 ? 0 : m;
}

static void UpdateScrollers(void)
{
    SetProp(vProp, nrows, visRows, topRow, vCache, &vShift);
    if (wordWrap) SetProp(hProp, 1, 1, 0, hCache, &hShift);
    else          SetProp(hProp, HMax() + viewW, viewW, scrollX, hCache, &hShift);
}

static void UpdateTitle(void)
{
    if (!titleDirty && shownModified == modified) return;
    titleDirty = FALSE;
    shownModified = modified;
    sprintf(titleBuf, "%s%s - %s", modified ? "*" : "", DisplayName(), APPNAME);
    SetWindowTitles(win, (UBYTE *)titleBuf, (UBYTE *)~0);
}

static UWORD MenuNumOf(LONG cmd)
{
    struct Menu *m;
    struct MenuItem *it;
    UWORD mi, ii;
    for (m = menuStrip, mi = 0; m; m = m->NextMenu, mi++)
        for (it = m->FirstItem, ii = 0; it; it = it->NextItem, ii++)
            if ((LONG)GTMENUITEM_USERDATA(it) == cmd)
                return (UWORD)FULLMENUNUM(mi, ii, NOSUB);
    return MENUNULL;
}

static void EnableCmd(LONG cmd, BOOL on)
{
    UWORD n;
    if (menuState[cmd] == (on ? 1 : 2)) return;
    menuState[cmd] = on ? 1 : 2;
    n = MenuNumOf(cmd);
    if (n == MENUNULL) return;
    if (on) OnMenu(win, n); else OffMenu(win, n);
}

static void UpdateMenus(void)
{
    BOOL sel = HasSel();
    EnableCmd(CMD_UNDO,     undo.valid);
    EnableCmd(CMD_CUT,      sel);
    EnableCmd(CMD_COPY,     sel);
    EnableCmd(CMD_DELETE,   sel);
    EnableCmd(CMD_FINDNEXT, (BOOL)(findStr[0] != 0));
    EnableCmd(CMD_FINDPREV, (BOOL)(findStr[0] != 0));
    EnableCmd(CMD_PASTE,    (BOOL)(IFFParseBase != NULL));
}

static void EnsureVisible(void)
{
    LONG crow = RowOfPos(cursor), cx;

    if (crow < topRow) topRow = crow;
    else if (crow >= topRow + visRows) topRow = crow - visRows + 1;

    if (wordWrap) { scrollX = 0; return; }
    cx = MeasureX(rowStart[crow], cursor);
    if (cx < scrollX) {
        scrollX = cx - viewW / 4;
        if (scrollX < 0) scrollX = 0;
    } else if (cx > scrollX + viewW - 4) {
        scrollX = cx - (viewW * 3) / 4;
    }
}

/* bring the screen up to date with the document state */
static void UpdateView(void)
{
    LONG maxTop, d, ss, se, a, b;

    if (!win) return;

    if (needEnsure) { EnsureVisible(); needEnsure = FALSE; }

    maxTop = nrows - visRows;
    if (maxTop < 0) maxTop = 0;
    if (topRow > maxTop) topRow = maxTop;
    if (topRow < 0) topRow = 0;
    if (wordWrap) scrollX = 0;
    if (scrollX > HMax()) scrollX = HMax();
    if (scrollX < 0) scrollX = 0;

    if (scrollX != shownScrollX) dirtyAll = TRUE;

    if (!dirtyAll && topRow != shownTop) {
        d = topRow - shownTop;
        if (d >= visRows || -d >= visRows) dirtyAll = TRUE;
        else {
            SetBPen(rp, penBG);
            ScrollRaster(rp, 0, (WORD)(d * lineH), textL, textT, textR, textB);
            if (d > 0) Dirty(topRow + visRows - d - 1, topRow + drawRows - 1);
            else       Dirty(topRow, topRow - d);
        }
    }

    caretRow = RowOfPos(cursor);
    SelRange(&ss, &se);

    if (cursor != shownCursor || caretRow != shownCursorRow) {
        Dirty(shownCursorRow, shownCursorRow);
        Dirty(caretRow, caretRow);
    }
    if (ss != shownSelA || se != shownSelB) {
        if (shownSelA == shownSelB)  { if (ss != se) DirtyPos(ss, se); }
        else if (ss == se)           DirtyPos(shownSelA, shownSelB);
        else if (ss == shownSelA)    DirtyPos(se, shownSelB);
        else if (se == shownSelB)    DirtyPos(ss, shownSelA);
        else { DirtyPos(ss, se); DirtyPos(shownSelA, shownSelB); }
    }

    if (dirtyAll) {
        SetAPen(rp, penBG);
        RectFill(rp, win->BorderLeft, win->BorderTop,
                 (WORD)(win->Width - win->BorderRight - 1), textB);
        DrawRows(topRow, topRow + drawRows - 1);
        DrawStatus(TRUE);
    } else if (dirtyB >= dirtyA) {
        a = dirtyA < topRow ? topRow : dirtyA;
        b = dirtyB > topRow + drawRows - 1 ? topRow + drawRows - 1 : dirtyB;
        if (a <= b) DrawRows(a, b);
    }

    dirtyAll = FALSE;
    dirtyA = BIGROW; dirtyB = -1;
    shownTop = topRow; shownScrollX = scrollX;
    shownCursor = cursor; shownCursorRow = caretRow;
    shownSelA = ss; shownSelB = se;

    UpdateScrollers();
    DrawStatus(FALSE);
    UpdateTitle();
    UpdateMenus();
}

/* ------------------------------------------------------------------ */
/*  Editing & undo                                                     */
/* ------------------------------------------------------------------ */

static void ReplaceText(LONG pos, LONG delLen, const UBYTE *ins, LONG insLen)
{
    LONG r0, i, nlDel = 0, nlIns = 0, cf, cl;

    r0 = RowOfPos(pos);
    if (wordWrap && r0 > 0) r0--;
    for (i = pos; i < pos + delLen; i++) if (buf[i] == '\n') nlDel++;
    for (i = 0; i < insLen; i++) if (ins[i] == '\n') nlIns++;

    if (len - pos - delLen > 0)
        memmove(buf + pos + insLen, buf + pos + delLen, len - pos - delLen);
    if (insLen) memcpy(buf + pos, ins, insLen);
    len += insLen - delLen;

    Relayout(r0, pos + insLen, pos + delLen, insLen - delLen, nlIns - nlDel, &cf, &cl);
    modified = TRUE;
    Dirty(cf, cl < 0 ? BIGROW : cl);
}

static BOOL UndoReserve(LONG need)
{
    UBYTE *nb; LONG nc;
    if (need + 1 <= undo.delCap) return TRUE;
    nc = need * 2 + 256;
    if (!(nb = AllocVec(nc, MEMF_ANY))) return FALSE;
    if (undo.del) { if (undo.delLen) CopyMem(undo.del, nb, undo.delLen); FreeVec(undo.del); }
    undo.del = nb; undo.delCap = nc;
    return TRUE;
}

static void UndoClear(void)
{
    undo.valid = FALSE;
    undoOpen = FALSE;
}

static void BreakUndo(void) { undoOpen = FALSE; }

static BOOL Edit(int kind, LONG pos, LONG delLen, const UBYTE *ins, LONG insLen)
{
    BOOL merged = FALSE;

    if (!EnsureCap(len - delLen + insLen)) { NoMem(); return FALSE; }

    if (undoOpen && undo.valid && kind == undo.kind && kind != UK_OTHER) {
        if (kind == UK_TYPE && delLen == 0 && pos == undo.pos + undo.insLen) {
            undo.insLen += insLen;
            merged = TRUE;
        } else if (kind == UK_BACK && insLen == 0 && undo.insLen == 0 &&
                   pos + delLen == undo.pos && UndoReserve(undo.delLen + delLen)) {
            memmove(undo.del + delLen, undo.del, undo.delLen);
            CopyMem(buf + pos, undo.del, delLen);
            undo.delLen += delLen;
            undo.pos = pos;
            merged = TRUE;
        } else if (kind == UK_DEL && insLen == 0 && undo.insLen == 0 &&
                   pos == undo.pos && UndoReserve(undo.delLen + delLen)) {
            CopyMem(buf + pos, undo.del + undo.delLen, delLen);
            undo.delLen += delLen;
            merged = TRUE;
        }
    }
    if (!merged) {
        undo.delLen = 0;
        if (UndoReserve(delLen)) {
            if (delLen) CopyMem(buf + pos, undo.del, delLen);
            undo.delLen = delLen;
            undo.pos    = pos;
            undo.insLen = insLen;
            undo.kind   = kind;
            undo.valid  = TRUE;
        } else undo.valid = FALSE;
    }

    ReplaceText(pos, delLen, ins, insLen);
    undoOpen = (BOOL)(kind != UK_OTHER);
    needEnsure = TRUE;
    desiredX = -1;
    return TRUE;
}

/* replace the selection with s[0..n) */
static void TypeText(int kind, const UBYTE *s, LONG n)
{
    LONG ss, se;
    SelRange(&ss, &se);
    if (se > ss && kind == UK_TYPE) BreakUndo();   /* new group replaces selection */
    if (Edit(kind, ss, se - ss, s, n)) cursor = anchor = ss + n;
}

static void DeleteSel(void)
{
    LONG ss, se;
    SelRange(&ss, &se);
    if (se > ss && Edit(UK_OTHER, ss, se - ss, NULL, 0)) cursor = anchor = ss;
}

static void CmdUndo(void)
{
    UBYTE *nd;
    LONG nlen, pos;

    if (!undo.valid) return;
    nlen = undo.insLen;
    if (!(nd = AllocVec(nlen + 1, MEMF_ANY))) { NoMem(); return; }
    if (!EnsureCap(len - undo.insLen + undo.delLen)) { FreeVec(nd); NoMem(); return; }
    if (nlen) CopyMem(buf + undo.pos, nd, nlen);

    pos = undo.pos;
    ReplaceText(pos, undo.insLen, undo.del, undo.delLen);

    anchor = pos;
    cursor = pos + undo.delLen;
    undo.insLen = undo.delLen;
    FreeVec(undo.del);
    undo.del = nd; undo.delLen = nlen; undo.delCap = nlen + 1;
    undo.kind = UK_OTHER;
    undoOpen = FALSE;
    needEnsure = TRUE;
    desiredX = -1;
}

/* ------------------------------------------------------------------ */
/*  Clipboard (IFF FTXT)                                               */
/* ------------------------------------------------------------------ */

static BOOL ClipWrite(UBYTE *s, LONG n)
{
    struct IFFHandle *iff;
    BOOL ok = FALSE;

    if (!IFFParseBase || !(iff = AllocIFF())) return FALSE;
    if ((iff->iff_Stream = (ULONG)OpenClipboard(0))) {
        InitIFFasClip(iff);
        if (!OpenIFF(iff, IFFF_WRITE)) {
            if (!PushChunk(iff, ID_FTXT, ID_FORM, IFFSIZE_UNKNOWN)) {
                if (!PushChunk(iff, 0, ID_CHRS, IFFSIZE_UNKNOWN)) {
                    if (WriteChunkBytes(iff, s, n) == n) ok = TRUE;
                    PopChunk(iff);
                }
                PopChunk(iff);
            }
            CloseIFF(iff);
        }
        CloseClipboard((struct ClipboardHandle *)iff->iff_Stream);
    }
    FreeIFF(iff);
    return ok;
}

static UBYTE *ClipRead(LONG *outLen)
{
    struct IFFHandle *iff;
    struct ContextNode *cn;
    UBYTE *data = NULL, *nd;
    LONG total = 0, dcap = 0, n, i, j;

    *outLen = 0;
    if (!IFFParseBase || !(iff = AllocIFF())) return NULL;
    if ((iff->iff_Stream = (ULONG)OpenClipboard(0))) {
        InitIFFasClip(iff);
        if (!OpenIFF(iff, IFFF_READ)) {
            if (!StopChunk(iff, ID_FTXT, ID_CHRS)) {
                while (ParseIFF(iff, IFFPARSE_SCAN) == 0) {
                    cn = CurrentChunk(iff);
                    if (!cn || cn->cn_Size <= 0) continue;
                    if (total + cn->cn_Size + 1 > dcap) {
                        dcap = total + cn->cn_Size + 1024;
                        if (!(nd = AllocVec(dcap, MEMF_ANY))) break;
                        if (data) { if (total) CopyMem(data, nd, total); FreeVec(data); }
                        data = nd;
                    }
                    n = ReadChunkBytes(iff, data + total, cn->cn_Size);
                    if (n > 0) total += n;
                }
            }
            CloseIFF(iff);
        }
        CloseClipboard((struct ClipboardHandle *)iff->iff_Stream);
    }
    FreeIFF(iff);

    if (data) {     /* drop CR of CR/LF pairs */
        for (i = j = 0; i < total; i++) {
            if (data[i] == '\r' && i + 1 < total && data[i + 1] == '\n') continue;
            data[j++] = data[i];
        }
        total = j;
        if (total == 0) { FreeVec(data); data = NULL; }
    }
    *outLen = total;
    return data;
}

static void CmdCopy(void)
{
    LONG ss, se;
    SelRange(&ss, &se);
    if (se > ss && !ClipWrite(buf + ss, se - ss)) DisplayBeep(scr);
}

static void CmdCut(void)
{
    LONG ss, se;
    SelRange(&ss, &se);
    if (se <= ss) return;
    if (ClipWrite(buf + ss, se - ss)) DeleteSel();
    else DisplayBeep(scr);
}

static void CmdPaste(void)
{
    UBYTE *d; LONG n;
    if (!(d = ClipRead(&n))) { DisplayBeep(scr); return; }
    BreakUndo();
    TypeText(UK_OTHER, d, n);
    FreeVec(d);
}

/* ------------------------------------------------------------------ */
/*  Files                                                              */
/* ------------------------------------------------------------------ */

static void ResetView(void)
{
    cursor = anchor = 0;
    topRow = 0; scrollX = 0;
    desiredX = -1;
    UndoClear();
    LayoutAll();
    titleDirty = TRUE;
    lastLn = -1;
}

static BOOL LoadFile(const char *name)
{
    BPTR fh;
    LONG size, n, i, j;
    UBYTE *nb;
    int mode = EOL_LF;

    if (!(fh = Open((STRPTR)name, MODE_OLDFILE))) {
        IoReq("Cannot open file", name);
        return FALSE;
    }
    Seek(fh, 0, OFFSET_END);
    size = Seek(fh, 0, OFFSET_BEGINNING);
    if (size < 0) { IoReq("Cannot read file", name); Close(fh); return FALSE; }

    if (!(nb = AllocVec(size + 4096, MEMF_ANY))) { Close(fh); NoMem(); return FALSE; }
    Busy(TRUE);
    n = Read(fh, nb, size);
    Close(fh);
    Busy(FALSE);
    if (n != size) { IoReq("Cannot read file", name); FreeVec(nb); return FALSE; }

    /* the first line break decides the file's format (as Notepad++ does) */
    for (i = 0; i < n; i++) {
        if (nb[i] == '\r') { mode = (i + 1 < n && nb[i + 1] == '\n') ? EOL_CRLF : EOL_CR; break; }
        if (nb[i] == '\n') break;
    }
    if (mode != EOL_LF) {
        for (i = j = 0; i < n; i++) {
            if (nb[i] == '\r') {
                if (i + 1 < n && nb[i + 1] == '\n') continue;   /* CR of CR/LF */
                if (mode == EOL_CR) { nb[j++] = '\n'; continue; } /* lone CR */
            }
            nb[j++] = nb[i];
        }
        n = j;
    }

    if (buf) FreeVec(buf);
    buf = nb; cap = size + 4096; len = n;
    eolMode = mode;
    SyncEolMenu();
    strncpy(fileName, name, PATHLEN - 1);
    fileName[PATHLEN - 1] = 0;
    modified = FALSE;
    ResetView();
    return TRUE;
}

/* DOS error after a failed write; a short write with no error code set
   is treated as a full disk so it can never pass as success */
static LONG WriteErr(void)
{
    LONG e = IoErr();
    return e ? e : ERROR_DISK_FULL;
}

/* write the buffer to fh using eolMode; returns 0 or the DOS error */
static LONG WriteText(BPTR fh)
{
    static UBYTE out[8192];
    LONG i, o = 0;

    if (eolMode == EOL_LF) {
        if (len && Write(fh, buf, len) != len) return WriteErr();
        return 0;
    }
    for (i = 0; i < len; i++) {
        if (buf[i] == '\n') {
            out[o++] = '\r';
            if (eolMode == EOL_CRLF) out[o++] = '\n';
        } else out[o++] = buf[i];
        if (o >= (LONG)sizeof(out) - 2) {
            if (Write(fh, out, o) != o) return WriteErr();
            o = 0;
        }
    }
    if (o && Write(fh, out, o) != o) return WriteErr();
    return 0;
}

/* open, write and close one file; returns 0 or the DOS error */
static LONG WriteFileTo(const char *name)
{
    BPTR fh;
    LONG err;

    if (!(fh = Open((STRPTR)name, MODE_NEWFILE))) return WriteErr();
    err = WriteText(fh);
    if (!Close(fh) && !err) err = WriteErr();
    return err;
}

static void ErrReq(LONG err, const char *msg, const char *name)
{
    SetIoErr(err);
    IoReq(msg, name);
}

/*
 * Safe save: the text is written to a temporary file in the same drawer
 * and the original is only replaced once that write has succeeded, so a
 * full disk or a write error never destroys the existing file.
 * Protection bits and the file comment are carried over.
 */
static BOOL SaveFile(const char *name)
{
    static char tmp[PATHLEN + 16], tname[16], comment[80];  /* static: keep stack small */
    struct FileInfoBlock *fib;
    BPTR lock;
    LONG err, prot = 0;
    BOOL exists = FALSE;

    comment[0] = 0;
    if ((lock = Lock((STRPTR)name, ACCESS_READ))) {
        if ((fib = AllocDosObject(DOS_FIB, NULL))) {
            if (Examine(lock, fib)) {
                if (fib->fib_DirEntryType > 0) {
                    FreeDosObject(DOS_FIB, fib);
                    UnLock(lock);
                    ErrReq(ERROR_OBJECT_WRONG_TYPE, "Cannot save file", name);
                    return FALSE;
                }
                exists = TRUE;
                prot = fib->fib_Protection;
                strncpy(comment, (char *)fib->fib_Comment, sizeof(comment) - 1);
                comment[sizeof(comment) - 1] = 0;
            }
            FreeDosObject(DOS_FIB, fib);
        }
        UnLock(lock);
    }
    if (exists && (prot & FIBF_WRITE)) {        /* bit set = write protected */
        ErrReq(ERROR_WRITE_PROTECTED, "Cannot save file", name);
        return FALSE;
    }

    /* short temp name (fits 30-char FFS names), unique per task */
    strncpy(tmp, name, PATHLEN - 1);
    tmp[PATHLEN - 1] = 0;
    *PathPart((STRPTR)tmp) = 0;
    sprintf(tname, "WN%08lx.tmp", (unsigned long)FindTask(NULL));
    AddPart((STRPTR)tmp, (STRPTR)tname, sizeof(tmp));

    Busy(TRUE);
    err = WriteFileTo(tmp);
    Busy(FALSE);

    if (err) {
        DeleteFile((STRPTR)tmp);
        if (!exists) {
            /* nothing to protect: write the file itself (e.g. devices) */
            Busy(TRUE);
            err = WriteFileTo(name);
            Busy(FALSE);
            if (err) { ErrReq(err, "Error writing file", name); return FALSE; }
        } else if (err == ERROR_DISK_FULL &&
                   Req("Overwrite|Cancel",
                       "There is not enough room on the disk to save\n"
                       "%s safely.\n\n"
                       "Overwrite the existing file directly?\n"
                       "If this fails too, the file will be lost.",
                       (APTR)FilePart((STRPTR)name), NULL, NULL) == 1) {
            Busy(TRUE);
            err = WriteFileTo(name);
            Busy(FALSE);
            if (err) { ErrReq(err, "Error writing file", name); return FALSE; }
        } else {
            if (err != ERROR_DISK_FULL)
                ErrReq(err, "Cannot save file\n(the original was not changed)", name);
            return FALSE;
        }
    } else {
        if (exists) {
            if (prot & FIBF_DELETE) SetProtection((STRPTR)name, prot & ~FIBF_DELETE);
            if (!DeleteFile((STRPTR)name)) {
                err = IoErr();
                SetProtection((STRPTR)name, prot);
                DeleteFile((STRPTR)tmp);
                ErrReq(err, "Cannot replace file", name);
                return FALSE;
            }
        }
        if (!Rename((STRPTR)tmp, (STRPTR)name)) {
            err = IoErr();
            Req("OK", "Could not rename\n%s\nto\n%s\n\nYour text is saved in the first file.",
                (APTR)tmp, (APTR)name, NULL);
            SetIoErr(err);
            return FALSE;
        }
        if (exists) {
            SetProtection((STRPTR)name, prot & ~FIBF_ARCHIVE);  /* changed: not archived */
            if (comment[0]) SetComment((STRPTR)name, (STRPTR)comment);
        }
    }

    if (name != fileName) {
        strncpy(fileName, name, PATHLEN - 1);
        fileName[PATHLEN - 1] = 0;
    }
    modified = FALSE;
    titleDirty = TRUE;
    return TRUE;
}

static BOOL FileReq(BOOL save, char *out)
{
    struct FileRequester *fr;
    static char drawer[PATHLEN];
    char *file = "";
    BOOL ok = FALSE;

    if (fileName[0]) {
        strcpy(drawer, fileName);
        *PathPart((STRPTR)drawer) = 0;
        if (save) file = (char *)FilePart((STRPTR)fileName);
    } else strcpy(drawer, lastDrawer);

    fr = AllocAslRequestTags(ASL_FileRequest,
            ASLFR_TitleText,     (ULONG)(save ? "Save As" : "Open"),
            ASLFR_Window,        (ULONG)win,
            ASLFR_SleepWindow,   TRUE,
            ASLFR_InitialDrawer, (ULONG)drawer,
            ASLFR_InitialFile,   (ULONG)file,
            ASLFR_DoSaveMode,    (ULONG)save,
            ASLFR_DoPatterns,    TRUE,
            ASLFR_InitialPattern,(ULONG)"#?",
            ASLFR_RejectIcons,   TRUE,
            TAG_DONE);
    if (!fr) { NoMem(); return FALSE; }

    if (AslRequest(fr, NULL) && fr->fr_File && fr->fr_File[0]) {
        strncpy(out, (char *)fr->fr_Drawer, PATHLEN - 1);
        out[PATHLEN - 1] = 0;
        strncpy(lastDrawer, out, PATHLEN - 1);
        AddPart((STRPTR)out, fr->fr_File, PATHLEN);
        ok = TRUE;
    }
    FreeAslRequest(fr);
    return ok;
}

static BOOL CmdSaveAs(void)
{
    static char path[PATHLEN];
    BPTR lock;

    if (!FileReq(TRUE, path)) return FALSE;
    if (!strchr((char *)FilePart((STRPTR)path), '.') && strlen(path) < PATHLEN - 5)
        strcat(path, ".txt");                       /* Notepad adds .txt */
    if ((lock = Lock((STRPTR)path, ACCESS_READ))) {
        UnLock(lock);
        if (Req("Yes|No", "%s already exists.\nDo you want to replace it?",
                (APTR)FilePart((STRPTR)path), NULL, NULL) != 1)
            return FALSE;
    }
    return SaveFile(path);
}

static BOOL CmdSave(void)
{
    if (!fileName[0]) return CmdSaveAs();
    return SaveFile(fileName);
}

/* TRUE if it is OK to throw away the current document */
static BOOL CheckSave(void)
{
    LONG r;
    if (!modified) return TRUE;
    r = Req("Save|Don't Save|Cancel", "Do you want to save changes to %s?",
            (APTR)DisplayName(), NULL, NULL);
    if (r == 1) return CmdSave();
    return (BOOL)(r == 2);
}

static void CmdNew(void)
{
    if (!CheckSave()) return;
    len = 0;
    fileName[0] = 0;
    eolMode = EOL_LF;
    SyncEolMenu();
    modified = FALSE;
    ResetView();
}

static void CmdOpen(void)
{
    static char path[PATHLEN];
    if (!CheckSave()) return;
    if (FileReq(FALSE, path)) LoadFile(path);
}

static void OpenNamed(const char *path)
{
    BPTR lock;
    if ((lock = Lock((STRPTR)path, ACCESS_READ))) {
        UnLock(lock);
        LoadFile(path);
    } else if (Req("Yes|No", "Cannot find the file %s.\n\nDo you want to create a new file?",
                   (APTR)path, NULL, NULL) == 1) {
        strncpy(fileName, path, PATHLEN - 1);
        fileName[PATHLEN - 1] = 0;
        titleDirty = TRUE;
    }
}

static void CmdPrint(void)
{
    BPTR fh;
    BOOL ok = TRUE;

    if (Req("Print|Cancel", "Print \"%s\" on PRT:?", (APTR)DisplayName(), NULL, NULL) != 1)
        return;
    if (!(fh = Open((STRPTR)"PRT:", MODE_NEWFILE))) {
        IoReq("Cannot open the printer", "PRT:");
        return;
    }
    Busy(TRUE);
    if (len && Write(fh, buf, len) != len) ok = FALSE;
    if (ok && len && buf[len - 1] != '\n') Write(fh, "\n", 1);
    if (ok) Write(fh, "\f", 1);
    Close(fh);
    Busy(FALSE);
    if (!ok) IoReq("Printing failed", "PRT:");
}

/* ------------------------------------------------------------------ */
/*  Search                                                             */
/* ------------------------------------------------------------------ */

static BOOL MatchAt(LONG p, const char *s, LONG n)
{
    LONG i;
    if (p < 0 || p + n > len) return FALSE;
    if (matchCase) {
        for (i = 0; i < n; i++) if (buf[p + i] != (UBYTE)s[i]) return FALSE;
    } else {
        for (i = 0; i < n; i++) if (Lower(buf[p + i]) != Lower((UBYTE)s[i])) return FALSE;
    }
    return TRUE;
}

static LONG SearchFwd(LONG from, LONG to, const char *s, LONG n)
{
    LONG p;
    for (p = from; p + n <= to; p++) if (MatchAt(p, s, n)) return p;
    return -1;
}

static LONG SearchBack(LONG from, LONG downTo, const char *s, LONG n)
{
    LONG p;
    if (from + n > len) from = len - n;
    for (p = from; p >= downTo; p--) if (MatchAt(p, s, n)) return p;
    return -1;
}

static BOOL DoFind(BOOL up)
{
    LONG n = strlen(findStr), ss, se, p;

    if (!n) return FALSE;
    SelRange(&ss, &se);
    if (!up) {
        p = SearchFwd(se, len, findStr, n);
        if (p < 0 && wrapAround) p = SearchFwd(0, se, findStr, n);
    } else {
        p = SearchBack(ss - 1, 0, findStr, n);
        if (p < 0 && wrapAround) p = SearchBack(len - n, ss, findStr, n);
    }
    if (p < 0) {
        Req("OK", "Cannot find \"%s\"", (APTR)findStr, NULL, NULL);
        return FALSE;
    }
    anchor = p;
    cursor = p + n;
    needEnsure = TRUE;
    desiredX = -1;
    BreakUndo();
    return TRUE;
}

static BOOL SelMatches(void)
{
    LONG ss, se, n = strlen(findStr);
    SelRange(&ss, &se);
    return (BOOL)(n && se - ss == n && MatchAt(ss, findStr, n));
}

static void DoReplace(void)
{
    LONG ss, se, rl = strlen(replStr);
    if (SelMatches()) {
        SelRange(&ss, &se);
        if (Edit(UK_OTHER, ss, se - ss, (UBYTE *)replStr, rl)) {
            anchor = ss; cursor = ss + rl;
        }
    }
    DoFind(FALSE);
}

static void DoReplaceAll(void)
{
    LONG n = strlen(findStr), rl = strlen(replStr), p, count = 0, outLen, o;
    UBYTE *nb;

    if (!n) return;
    for (p = 0; p + n <= len; )
        if (MatchAt(p, findStr, n)) { count++; p += n; } else p++;
    if (!count) {
        Req("OK", "Cannot find \"%s\"", (APTR)findStr, NULL, NULL);
        return;
    }
    outLen = len + count * (rl - n);
    if (!(nb = AllocVec(outLen + 1, MEMF_ANY))) { NoMem(); return; }
    for (p = 0, o = 0; p < len; ) {
        if (p + n <= len && MatchAt(p, findStr, n)) {
            if (rl) CopyMem(replStr, nb + o, rl);
            o += rl; p += n;
        } else nb[o++] = buf[p++];
    }
    BreakUndo();
    if (Edit(UK_OTHER, 0, len, nb, o)) {
        cursor = anchor = 0;
        dirtyAll = TRUE;
    }
    FreeVec(nb);
}

/* ------------------------------------------------------------------ */
/*  Dialogs (GadTools, modal)                                          */
/* ------------------------------------------------------------------ */

static struct Window *OpenDialog(const char *title, WORD w, WORD h, struct Gadget *glist)
{
    struct Window *dw;
    WORD l = win->LeftEdge + 40, t = win->TopEdge + 30;

    if (l + w > scr->Width)  l = scr->Width - w;
    if (t + h > scr->Height) t = scr->Height - h;
    if (l < 0) l = 0;
    if (t < 0) t = 0;

    dw = OpenWindowTags(NULL,
            WA_Left,        l,
            WA_Top,         t,
            WA_Width,       w,
            WA_Height,      h,
            WA_Title,       (ULONG)title,
            WA_Gadgets,     (ULONG)glist,
            WA_PubScreen,   (ULONG)scr,
            WA_DragBar,     TRUE,
            WA_DepthGadget, TRUE,
            WA_CloseGadget, TRUE,
            WA_Activate,    TRUE,
            WA_RMBTrap,     TRUE,
            WA_SmartRefresh,TRUE,
            WA_IDCMP,       IDCMP_CLOSEWINDOW | IDCMP_REFRESHWINDOW | IDCMP_VANILLAKEY |
                            BUTTONIDCMP | STRINGIDCMP | CHECKBOXIDCMP | MXIDCMP |
                            INTEGERIDCMP,
            TAG_DONE);
    if (dw) GT_RefreshWindow(dw, NULL);
    return dw;
}

static BOOL GetCheck(struct Gadget *g, struct Window *w)
{
    ULONG v = 0;
    GT_GetGadgetAttrs(g, w, NULL, GTCB_Checked, (ULONG)&v, TAG_DONE);
    return (BOOL)(v != 0);
}

static char *StrOf(struct Gadget *g)
{
    return (char *)((struct StringInfo *)g->SpecialInfo)->Buffer;
}

static void FindReplaceDialog(BOOL replace)
{
    static STRPTR dirLabels[] = { (STRPTR)"Up", (STRPTR)"Down", NULL };
    struct Gadget *glist = NULL, *g, *gFind, *gRepl = NULL, *gCase, *gWrap;
    struct NewGadget ng;
    struct Window *dw;
    struct IntuiMessage *im;
    ULONG cls; UWORD code; struct Gadget *gad;
    WORD bx, by, ww, wh, cy;
    int action;
    BOOL done = FALSE;

    bx = scr->WBorLeft + 8;
    by = scr->WBorTop + scr->Font->ta_YSize + 1 + 6;

    if (!(g = CreateContext(&glist))) return;
    memset(&ng, 0, sizeof(ng));
    ng.ng_TextAttr   = &topaz8;
    ng.ng_VisualInfo = vi;

    ng.ng_LeftEdge = bx + 112; ng.ng_TopEdge = by;
    ng.ng_Width = 184; ng.ng_Height = 14;
    ng.ng_GadgetText = (UBYTE *)"Find what:";
    ng.ng_GadgetID = DG_FINDSTR; ng.ng_Flags = PLACETEXT_LEFT;
    g = gFind = CreateGadget(STRING_KIND, g, &ng,
                             GTST_String, (ULONG)findStr, GTST_MaxChars, FINDLEN - 1, TAG_DONE);
    if (replace) {
        ng.ng_TopEdge = by + 18;
        ng.ng_GadgetText = (UBYTE *)"Replace with:";
        ng.ng_GadgetID = DG_REPLSTR;
        g = gRepl = CreateGadget(STRING_KIND, g, &ng,
                                 GTST_String, (ULONG)replStr, GTST_MaxChars, FINDLEN - 1, TAG_DONE);
    }

    ng.ng_LeftEdge = bx + 308; ng.ng_Width = 104; ng.ng_Flags = PLACETEXT_IN;
    ng.ng_TopEdge = by; ng.ng_GadgetText = (UBYTE *)"Find Next"; ng.ng_GadgetID = DG_FINDNEXT;
    g = CreateGadget(BUTTON_KIND, g, &ng, TAG_DONE);
    if (replace) {
        ng.ng_TopEdge = by + 18; ng.ng_GadgetText = (UBYTE *)"Replace"; ng.ng_GadgetID = DG_REPLACE;
        g = CreateGadget(BUTTON_KIND, g, &ng, TAG_DONE);
        ng.ng_TopEdge = by + 36; ng.ng_GadgetText = (UBYTE *)"Replace All"; ng.ng_GadgetID = DG_REPLALL;
        g = CreateGadget(BUTTON_KIND, g, &ng, TAG_DONE);
        ng.ng_TopEdge = by + 54;
    } else ng.ng_TopEdge = by + 18;
    ng.ng_GadgetText = (UBYTE *)"Cancel"; ng.ng_GadgetID = DG_CANCEL;
    g = CreateGadget(BUTTON_KIND, g, &ng, TAG_DONE);

    cy = replace ? by + 42 : by + 24;
    ng.ng_LeftEdge = bx; ng.ng_TopEdge = cy;
    ng.ng_Width = 26; ng.ng_Height = 11; ng.ng_Flags = PLACETEXT_RIGHT;
    ng.ng_GadgetText = (UBYTE *)"Match case"; ng.ng_GadgetID = DG_CASE;
    g = gCase = CreateGadget(CHECKBOX_KIND, g, &ng,
                             GTCB_Checked, (ULONG)matchCase, GTCB_Scaled, TRUE, TAG_DONE);
    ng.ng_TopEdge = cy + 14;
    ng.ng_GadgetText = (UBYTE *)"Wrap around"; ng.ng_GadgetID = DG_WRAP;
    g = gWrap = CreateGadget(CHECKBOX_KIND, g, &ng,
                             GTCB_Checked, (ULONG)wrapAround, GTCB_Scaled, TRUE, TAG_DONE);

    if (!replace) {
        ng.ng_LeftEdge = bx + 216; ng.ng_TopEdge = cy + 1;
        ng.ng_Width = 17; ng.ng_Height = 9;
        ng.ng_GadgetText = (UBYTE *)"Direction:"; ng.ng_GadgetID = DG_DIR;
        ng.ng_Flags = PLACETEXT_RIGHT;
        g = CreateGadget(MX_KIND, g, &ng,
                         GTMX_Labels, (ULONG)dirLabels,
                         GTMX_Active, searchUp ? 0 : 1,
                         GTMX_Spacing, 4,
                         GTMX_Scaled, TRUE,
                         GTMX_TitlePlace, PLACETEXT_LEFT,
                         TAG_DONE);
    }
    if (!g) { FreeGadgets(glist); NoMem(); return; }

    ww = bx + 308 + 104 + 8 + scr->WBorRight;
    wh = (replace ? by + 68 : by + 50) + 6 + scr->WBorBottom;

    Block();
    if ((dw = OpenDialog(replace ? "Replace" : "Find", ww, wh, glist))) {
        reqWin = dw;
        ActivateGadget(gFind, dw, NULL);
        while (!done) {
            WaitPort(dw->UserPort);
            while (!done && (im = GT_GetIMsg(dw->UserPort))) {
                cls = im->Class; code = im->Code; gad = (struct Gadget *)im->IAddress;
                GT_ReplyIMsg(im);
                action = 0;
                switch (cls) {
                    case IDCMP_CLOSEWINDOW: done = TRUE; break;
                    case IDCMP_REFRESHWINDOW:
                        GT_BeginRefresh(dw); GT_EndRefresh(dw, TRUE); break;
                    case IDCMP_VANILLAKEY:
                        if (code == 27) done = TRUE;
                        else if (code == 13) action = DG_FINDNEXT;
                        break;
                    case IDCMP_GADGETDOWN:
                        if (gad->GadgetID == DG_DIR) searchUp = (BOOL)(code == 0);
                        break;
                    case IDCMP_GADGETUP:
                        switch (gad->GadgetID) {
                            case DG_FINDSTR:
                                if (code == 9) { if (gRepl) ActivateGadget(gRepl, dw, NULL); }
                                else action = DG_FINDNEXT;
                                break;
                            case DG_REPLSTR:
                                if (code == 9) ActivateGadget(gFind, dw, NULL);
                                else action = DG_FINDNEXT;
                                break;
                            case DG_CASE: matchCase  = GetCheck(gCase, dw); break;
                            case DG_WRAP: wrapAround = GetCheck(gWrap, dw); break;
                            case DG_CANCEL: done = TRUE; break;
                            default: action = gad->GadgetID; break;
                        }
                        break;
                }
                if (action) {
                    strcpy(findStr, StrOf(gFind));
                    if (gRepl) strcpy(replStr, StrOf(gRepl));
                    if (findStr[0]) {
                        if (action == DG_FINDNEXT) DoFind(replace ? FALSE : searchUp);
                        else if (action == DG_REPLACE) DoReplace();
                        else if (action == DG_REPLALL) DoReplaceAll();
                        UpdateView();
                    }
                }
            }
        }
        strcpy(findStr, StrOf(gFind));
        if (gRepl) strcpy(replStr, StrOf(gRepl));
        reqWin = NULL;
        CloseWindow(dw);
    }
    Unblock();
    FreeGadgets(glist);
}

static void CmdGoto(void)
{
    struct Gadget *glist = NULL, *g, *gLine;
    struct NewGadget ng;
    struct Window *dw;
    struct IntuiMessage *im;
    ULONG cls; UWORD code; struct Gadget *gad;
    WORD bx, by;
    LONG total = rowLine[nrows - 1] + 1, v, lo, hi, mid;
    BOOL done = FALSE, go;

    bx = scr->WBorLeft + 8;
    by = scr->WBorTop + scr->Font->ta_YSize + 1 + 6;

    if (!(g = CreateContext(&glist))) return;
    memset(&ng, 0, sizeof(ng));
    ng.ng_TextAttr = &topaz8; ng.ng_VisualInfo = vi;

    ng.ng_LeftEdge = bx + 104; ng.ng_TopEdge = by; ng.ng_Width = 120; ng.ng_Height = 14;
    ng.ng_GadgetText = (UBYTE *)"Line number:"; ng.ng_GadgetID = DG_LINE;
    ng.ng_Flags = PLACETEXT_LEFT;
    g = gLine = CreateGadget(INTEGER_KIND, g, &ng,
                             GTIN_Number, (ULONG)(rowLine[caretRow] + 1),
                             GTIN_MaxChars, 9, TAG_DONE);
    ng.ng_LeftEdge = bx; ng.ng_TopEdge = by + 22; ng.ng_Width = 104;
    ng.ng_Flags = PLACETEXT_IN;
    ng.ng_GadgetText = (UBYTE *)"Go To"; ng.ng_GadgetID = DG_OK;
    g = CreateGadget(BUTTON_KIND, g, &ng, TAG_DONE);
    ng.ng_LeftEdge = bx + 120;
    ng.ng_GadgetText = (UBYTE *)"Cancel"; ng.ng_GadgetID = DG_CANCEL;
    g = CreateGadget(BUTTON_KIND, g, &ng, TAG_DONE);
    if (!g) { FreeGadgets(glist); NoMem(); return; }

    Block();
    if ((dw = OpenDialog("Go To Line", bx + 232 + scr->WBorRight,
                         by + 36 + 6 + scr->WBorBottom, glist))) {
        reqWin = dw;
        ActivateGadget(gLine, dw, NULL);
        while (!done) {
            WaitPort(dw->UserPort);
            while (!done && (im = GT_GetIMsg(dw->UserPort))) {
                cls = im->Class; code = im->Code; gad = (struct Gadget *)im->IAddress;
                GT_ReplyIMsg(im);
                go = FALSE;
                switch (cls) {
                    case IDCMP_CLOSEWINDOW: done = TRUE; break;
                    case IDCMP_REFRESHWINDOW:
                        GT_BeginRefresh(dw); GT_EndRefresh(dw, TRUE); break;
                    case IDCMP_VANILLAKEY:
                        if (code == 27) done = TRUE;
                        else if (code == 13) go = TRUE;
                        break;
                    case IDCMP_GADGETUP:
                        if (gad->GadgetID == DG_CANCEL) done = TRUE;
                        else if (gad->GadgetID == DG_OK) go = TRUE;
                        else if (gad->GadgetID == DG_LINE && code != 9) go = TRUE;
                        break;
                }
                if (go) {
                    v = ((struct StringInfo *)gLine->SpecialInfo)->LongInt;
                    if (v < 1 || v > total) {
                        Req("OK", "The line number is beyond the total number of lines",
                            NULL, NULL, NULL);
                        ActivateGadget(gLine, dw, NULL);
                    } else {
                        lo = 0; hi = nrows - 1;          /* first row of line v */
                        while (lo < hi) {
                            mid = (lo + hi) / 2;
                            if (rowLine[mid] < v - 1) lo = mid + 1; else hi = mid;
                        }
                        cursor = anchor = rowStart[lo];
                        needEnsure = TRUE; desiredX = -1; BreakUndo();
                        done = TRUE;
                    }
                }
            }
        }
        reqWin = NULL;
        CloseWindow(dw);
    }
    Unblock();
    FreeGadgets(glist);
}

/* ------------------------------------------------------------------ */
/*  Fonts, wrap, status bar                                            */
/* ------------------------------------------------------------------ */

static BOOL SetEditorFont(const char *name, UWORD size)
{
    struct TextAttr ta;
    struct TextFont *f = NULL;
    LONG firstPos = TopPos();

    ta.ta_Name = (STRPTR)name; ta.ta_YSize = size; ta.ta_Style = 0; ta.ta_Flags = 0;
    if (DiskfontBase) f = OpenDiskFont(&ta);
    if (!f) f = OpenFont(&ta);
    if (!f) return FALSE;

    if (edFont) CloseFont(edFont);
    edFont = f;
    strncpy(edFontName, name, sizeof(edFontName) - 1);
    edFontName[sizeof(edFontName) - 1] = 0;
    edFontSize = f->tf_YSize;

    SetFont(rp, edFont);
    lineH     = edFont->tf_YSize;
    baseLine  = edFont->tf_Baseline;
    charW     = edFont->tf_XSize ? edFont->tf_XSize : 8;
    fixedFont = (BOOL)!(edFont->tf_Flags & FPF_PROPORTIONAL);
    tabW      = TABSTOP * TextLength(rp, (STRPTR)" ", 1);
    if (tabW <= 0) tabW = TABSTOP * charW;

    ComputeLayout();
    LayoutAll();
    topRow = RowOfPos(firstPos);
    needEnsure = TRUE;
    return TRUE;
}

static void CmdFont(void)
{
    struct FontRequester *fo;
    fo = AllocAslRequestTags(ASL_FontRequest,
            ASLFO_TitleText,   (ULONG)"Font",
            ASLFO_Window,      (ULONG)win,
            ASLFO_SleepWindow, TRUE,
            ASLFO_InitialName, (ULONG)edFontName,
            ASLFO_InitialSize, edFontSize,
            ASLFO_MaxHeight,   72,
            TAG_DONE);
    if (!fo) { NoMem(); return; }
    if (AslRequest(fo, NULL)) {
        if (!SetEditorFont((char *)fo->fo_Attr.ta_Name, fo->fo_Attr.ta_YSize))
            Req("OK", "Cannot open font %s.", (APTR)fo->fo_Attr.ta_Name, NULL, NULL);
    }
    FreeAslRequest(fo);
}

static void Relayout_KeepTop(void)
{
    LONG firstPos = TopPos();
    LayoutAll();
    topRow = RowOfPos(firstPos);
}

static void SetWrap(BOOL on)
{
    if (on == wordWrap) return;
    wordWrap = on;
    scrollX = 0;
    Relayout_KeepTop();
    needEnsure = TRUE;
}

static void SetStatusBar(BOOL on)
{
    statusBar = on;
    ComputeLayout();
    if (wordWrap) Relayout_KeepTop();
    dirtyAll = TRUE;
    lastLn = -1;
}

static void CmdTimeDate(void)
{
    static const UBYTE mdays[] = { 31,28,31,30,31,30,31,31,30,31,30,31 };
    struct DateStamp ds;
    char s[40];
    LONG days, y = 1978, m = 0, dlen, h, mi;
    BOOL leap;

    DateStamp(&ds);
    days = ds.ds_Days;
    for (;;) {
        leap = (BOOL)((y % 4 == 0 && y % 100 != 0) || y % 400 == 0);
        dlen = leap ? 366 : 365;
        if (days < dlen) break;
        days -= dlen; y++;
    }
    for (m = 0; m < 12; m++) {
        dlen = mdays[m] + ((m == 1 && leap) ? 1 : 0);
        if (days < dlen) break;
        days -= dlen;
    }
    h = ds.ds_Minute / 60; mi = ds.ds_Minute % 60;
    sprintf(s, "%ld:%02ld %s %ld/%ld/%ld",
            (long)(h % 12 == 0 ? 12 : h % 12), (long)mi, h < 12 ? "AM" : "PM",
            (long)(m + 1), (long)(days + 1), (long)y);
    BreakUndo();
    TypeText(UK_OTHER, (UBYTE *)s, strlen(s));
}

static void CmdAbout(void)
{
    Req("OK",
        "WNote " WNOTE_VERSION " (" WNOTE_DATE ")\n"
        "A Windows Notepad work-alike for AmigaOS 3.1+\n\n"
        "Document: %s\n"
        "%ld lines, %ld characters",
        (APTR)DisplayName(), (APTR)(rowLine[nrows - 1] + 1), (APTR)len);
}

/* ------------------------------------------------------------------ */
/*  Command dispatch                                                   */
/* ------------------------------------------------------------------ */

static BOOL running = TRUE;

static void DoCommand(LONG cmd, struct MenuItem *item)
{
    switch (cmd) {
        case CMD_NEW:      CmdNew(); break;
        case CMD_OPEN:     CmdOpen(); break;
        case CMD_SAVE:     CmdSave(); break;
        case CMD_SAVEAS:   CmdSaveAs(); break;
        case CMD_PRINT:    CmdPrint(); break;
        case CMD_EXIT:     if (CheckSave()) running = FALSE; break;
        case CMD_UNDO:     CmdUndo(); break;
        case CMD_CUT:      CmdCut(); break;
        case CMD_COPY:     CmdCopy(); break;
        case CMD_PASTE:    CmdPaste(); break;
        case CMD_DELETE:   BreakUndo(); DeleteSel(); break;
        case CMD_FIND:     FindReplaceDialog(FALSE); break;
        case CMD_FINDNEXT:
            if (findStr[0]) DoFind(FALSE); else FindReplaceDialog(FALSE);
            break;
        case CMD_FINDPREV:
            if (findStr[0]) DoFind(TRUE); else FindReplaceDialog(FALSE);
            break;
        case CMD_REPLACE:  FindReplaceDialog(TRUE); break;
        case CMD_GOTO:     CmdGoto(); break;
        case CMD_SELALL:   anchor = 0; cursor = len; needEnsure = TRUE; BreakUndo(); break;
        case CMD_TIMEDATE: CmdTimeDate(); break;
        case CMD_WRAP:
            SetWrap(item ? (BOOL)((item->Flags & CHECKED) != 0) : (BOOL)!wordWrap);
            break;
        case CMD_FONT:     CmdFont(); break;
        case CMD_EOL_CRLF: SetEol(EOL_CRLF); break;
        case CMD_EOL_LF:   SetEol(EOL_LF); break;
        case CMD_EOL_CR:   SetEol(EOL_CR); break;
        case CMD_STATUS:
            SetStatusBar(item ? (BOOL)((item->Flags & CHECKED) != 0) : (BOOL)!statusBar);
            break;
        case CMD_ABOUT:    CmdAbout(); break;
    }
}

/* ------------------------------------------------------------------ */
/*  Keyboard                                                           */
/* ------------------------------------------------------------------ */

static LONG MapKey(UWORD code, UWORD qual, APTR prev, UBYTE *out, LONG max)
{
    struct InputEvent ie;
    memset(&ie, 0, sizeof(ie));
    ie.ie_Class = IECLASS_RAWKEY;
    ie.ie_Code = code;
    ie.ie_Qualifier = qual;
    ie.ie_EventAddress = (APTR *)prev;
    return MapRawKey(&ie, (STRPTR)out, max, NULL);
}

static void MoveTo(LONG p, BOOL shift)
{
    if (p < 0) p = 0;
    if (p > len) p = len;
    cursor = p;
    if (!shift) anchor = p;
    needEnsure = TRUE;
    BreakUndo();
}

static LONG WordLeft(LONG p)
{
    while (p > 0 && IsSpace(buf[p - 1])) p--;
    if (p > 0 && buf[p - 1] == '\n') return p - 1;
    if (p > 0 && IsWordChar(buf[p - 1])) {
        while (p > 0 && IsWordChar(buf[p - 1])) p--;
    } else if (p > 0) {
        while (p > 0 && !IsWordChar(buf[p - 1]) && !IsSpace(buf[p - 1]) && buf[p - 1] != '\n') p--;
    }
    return p;
}

static LONG WordRight(LONG p)
{
    if (p < len && buf[p] == '\n') return p + 1;
    if (p < len && IsWordChar(buf[p])) {
        while (p < len && IsWordChar(buf[p])) p++;
    } else {
        while (p < len && !IsWordChar(buf[p]) && !IsSpace(buf[p]) && buf[p] != '\n') p++;
    }
    while (p < len && IsSpace(buf[p])) p++;
    return p;
}

static void MoveVert(LONG drows, BOOL shift)
{
    LONG crow = RowOfPos(cursor), r, keep;
    if (desiredX < 0) desiredX = MeasureX(rowStart[crow], cursor);
    keep = desiredX;
    r = crow + drows;
    if (r < 0) r = 0;
    if (r >= nrows) r = nrows - 1;
    if (r == crow) {                  /* already at top/bottom */
        if (drows < 0) MoveTo(0, shift);
        else if (drows > 0) MoveTo(len, shift);
        desiredX = -1;
        return;
    }
    MoveTo(PosFromX(rowStart[r], RowCaretEnd(r), keep), shift);
    desiredX = keep;
}

static void HandleKey(UWORD code, UWORD qual, APTR prev)
{
    BOOL shift = (BOOL)((qual & QUAL_SHIFT) != 0);
    BOOL ctrl  = (BOOL)((qual & QUAL_CTRL) != 0);
    BOOL alt   = (BOOL)((qual & QUAL_ALT) != 0);
    UBYTE out[16];
    LONG n, i, crow, ss, se;
    UBYTE c;

    if (code & IECODE_UP_PREFIX) return;
    if (debugMode) {
        sprintf(dbgText, "key $%02X qual $%04X", (unsigned)code, (unsigned)qual);
        lastLn = -1;                        /* force status redraw */
    }
    if (qual & QUAL_AMIGA) return;          /* menu shortcuts */

    crow = RowOfPos(cursor);
    SelRange(&ss, &se);

    switch (code) {
        case RAW_LEFT:
            desiredX = -1;
            if (alt) MoveTo(rowStart[crow], shift);
            else if (ctrl) MoveTo(WordLeft(cursor), shift);
            else if (!shift && se > ss) MoveTo(ss, FALSE);
            else MoveTo(cursor - 1, shift);
            return;
        case RAW_RIGHT:
            desiredX = -1;
            if (alt) MoveTo(RowCaretEnd(crow), shift);
            else if (ctrl) MoveTo(WordRight(cursor), shift);
            else if (!shift && se > ss) MoveTo(se, FALSE);
            else MoveTo(cursor + 1, shift);
            return;
        case RAW_UP:
            if (ctrl) { desiredX = -1; MoveTo(0, shift); }
            else if (alt) { topRow -= visRows; MoveVert(-visRows, shift); }
            else MoveVert(-1, shift);
            return;
        case RAW_DOWN:
            if (ctrl) { desiredX = -1; MoveTo(len, shift); }
            else if (alt) { topRow += visRows; MoveVert(visRows, shift); }
            else MoveVert(1, shift);
            return;
        case RAW_PGUP:
            topRow -= visRows; MoveVert(-visRows, shift); return;
        case RAW_PGDN:
            topRow += visRows; MoveVert(visRows, shift); return;
        case RAW_HOME:
            desiredX = -1;
            MoveTo(ctrl ? 0 : rowStart[crow], shift); return;
        case RAW_END:
            desiredX = -1;
            MoveTo(ctrl ? len : RowCaretEnd(crow), shift); return;
        case RAW_WHEELUP:
            topRow -= 3; return;
        case RAW_WHEELDN:
            topRow += 3; return;
        case RAW_F1:
            CmdAbout(); return;
        case RAW_F3:
            DoCommand(shift ? CMD_FINDPREV : CMD_FINDNEXT, NULL); return;
        case RAW_F5:
            CmdTimeDate(); return;
        case RAW_INSERT:
            if (shift) CmdPaste();
            else if (ctrl) CmdCopy();
            return;
        case RAW_ESC:
            return;
        case RAW_RETURN: case RAW_ENTER:
            out[0] = '\n';
            if (se > ss) BreakUndo();
            TypeText(UK_TYPE, out, 1);
            return;
        case RAW_TAB:
            out[0] = '\t';
            TypeText(UK_TYPE, out, 1);
            return;
        case RAW_BACKSP:
            if (se > ss) { BreakUndo(); DeleteSel(); }
            else if (cursor > 0) {
                i = ctrl ? WordLeft(cursor) : cursor - 1;
                if (Edit(UK_BACK, i, cursor - i, NULL, 0)) cursor = anchor = i;
            }
            return;
        case RAW_DEL:
            if (shift && se > ss) { CmdCut(); return; }
            if (se > ss) { BreakUndo(); DeleteSel(); }
            else if (cursor < len) {
                i = ctrl ? WordRight(cursor) : cursor + 1;
                if (Edit(UK_DEL, cursor, i - cursor, NULL, 0)) anchor = cursor;
            }
            return;
    }

    if (ctrl) {
        n = MapKey(code, (UWORD)(qual & ~(QUAL_CTRL | QUAL_SHIFT)), prev, out, sizeof(out));
        if (n < 1) return;
        switch (Lower(out[0])) {
            case 'n': DoCommand(CMD_NEW, NULL); break;
            case 'o': DoCommand(CMD_OPEN, NULL); break;
            case 's': DoCommand(shift ? CMD_SAVEAS : CMD_SAVE, NULL); break;
            case 'p': DoCommand(CMD_PRINT, NULL); break;
            case 'z': DoCommand(CMD_UNDO, NULL); break;
            case 'x': DoCommand(CMD_CUT, NULL); break;
            case 'c': DoCommand(CMD_COPY, NULL); break;
            case 'v': DoCommand(CMD_PASTE, NULL); break;
            case 'f': DoCommand(CMD_FIND, NULL); break;
            case 'h': DoCommand(CMD_REPLACE, NULL); break;
            case 'g': DoCommand(CMD_GOTO, NULL); break;
            case 'a': DoCommand(CMD_SELALL, NULL); break;
        }
        return;
    }

    n = MapKey(code, qual, prev, out, sizeof(out));
    for (i = 0; i < n; i++) {
        c = out[i];
        if (c < 32 || c == 127 || (c >= 128 && c < 160)) continue;
        TypeText(UK_TYPE, &out[i], 1);
    }
}

/* ------------------------------------------------------------------ */
/*  Mouse                                                              */
/* ------------------------------------------------------------------ */

static LONG PosFromXY(WORD mx, WORD my)
{
    LONG dy = my - textT, r;
    r = topRow + (dy >= 0 ? dy / lineH : -((-dy + lineH - 1) / lineH));
    if (r < 0) return 0;
    if (r >= nrows) return len;
    return PosFromX(rowStart[r], RowCaretEnd(r), (LONG)mx - textL + scrollX);
}

static BOOL InText(WORD mx, WORD my)
{
    return (BOOL)(mx >= textL - 2 && mx <= textR + 2 && my >= textT && my <= textB);
}

static void SelectWord(LONG p)
{
    LONG a = p, b = p;
    if (p < len && IsWordChar(buf[p])) {
        while (a > 0 && IsWordChar(buf[a - 1])) a--;
        while (b < len && IsWordChar(buf[b])) b++;
        while (b < len && buf[b] == ' ') b++;
    } else if (p < len && IsSpace(buf[p])) {
        while (a > 0 && IsSpace(buf[a - 1])) a--;
        while (b < len && IsSpace(buf[b])) b++;
    } else if (p < len && buf[p] != '\n') b = p + 1;
    anchor = a; cursor = b;
    needEnsure = TRUE;
}

/* ------------------------------------------------------------------ */
/*  Menus                                                              */
/* ------------------------------------------------------------------ */

static struct NewMenu newMenu[] = {
    { NM_TITLE, (STRPTR)"File",                 NULL,        0, 0, NULL },
    { NM_ITEM,  (STRPTR)"New",                  (STRPTR)"N", 0, 0, (APTR)CMD_NEW },
    { NM_ITEM,  (STRPTR)"Open...",              (STRPTR)"O", 0, 0, (APTR)CMD_OPEN },
    { NM_ITEM,  (STRPTR)"Save",                 (STRPTR)"S", 0, 0, (APTR)CMD_SAVE },
    { NM_ITEM,  (STRPTR)"Save As...",           NULL,        0, 0, (APTR)CMD_SAVEAS },
    { NM_ITEM,  NM_BARLABEL,                    NULL,        0, 0, NULL },
    { NM_ITEM,  (STRPTR)"Print...",             (STRPTR)"P", 0, 0, (APTR)CMD_PRINT },
    { NM_ITEM,  NM_BARLABEL,                    NULL,        0, 0, NULL },
    { NM_ITEM,  (STRPTR)"Exit",                 (STRPTR)"Q", 0, 0, (APTR)CMD_EXIT },

    { NM_TITLE, (STRPTR)"Edit",                 NULL,        0, 0, NULL },
    { NM_ITEM,  (STRPTR)"Undo",                 (STRPTR)"Z", 0, 0, (APTR)CMD_UNDO },
    { NM_ITEM,  NM_BARLABEL,                    NULL,        0, 0, NULL },
    { NM_ITEM,  (STRPTR)"Cut",                  (STRPTR)"X", 0, 0, (APTR)CMD_CUT },
    { NM_ITEM,  (STRPTR)"Copy",                 (STRPTR)"C", 0, 0, (APTR)CMD_COPY },
    { NM_ITEM,  (STRPTR)"Paste",                (STRPTR)"V", 0, 0, (APTR)CMD_PASTE },
    { NM_ITEM,  (STRPTR)"Delete         Del",   NULL,        0, 0, (APTR)CMD_DELETE },
    { NM_ITEM,  NM_BARLABEL,                    NULL,        0, 0, NULL },
    { NM_ITEM,  (STRPTR)"Find...",              (STRPTR)"F", 0, 0, (APTR)CMD_FIND },
    { NM_ITEM,  (STRPTR)"Find Next      F3",    NULL,        0, 0, (APTR)CMD_FINDNEXT },
    { NM_ITEM,  (STRPTR)"Find Previous  Sh-F3", NULL,        0, 0, (APTR)CMD_FINDPREV },
    { NM_ITEM,  (STRPTR)"Replace...",           (STRPTR)"H", 0, 0, (APTR)CMD_REPLACE },
    { NM_ITEM,  (STRPTR)"Go To...",             (STRPTR)"G", 0, 0, (APTR)CMD_GOTO },
    { NM_ITEM,  NM_BARLABEL,                    NULL,        0, 0, NULL },
    { NM_ITEM,  (STRPTR)"Select All",           (STRPTR)"A", 0, 0, (APTR)CMD_SELALL },
    { NM_ITEM,  (STRPTR)"Time/Date      F5",    NULL,        0, 0, (APTR)CMD_TIMEDATE },

    { NM_TITLE, (STRPTR)"Format",               NULL,        0, 0, NULL },
    { NM_ITEM,  (STRPTR)"Word Wrap",            (STRPTR)"W", CHECKIT | MENUTOGGLE, 0, (APTR)CMD_WRAP },
    { NM_ITEM,  (STRPTR)"Font...",              NULL,        0, 0, (APTR)CMD_FONT },
    { NM_ITEM,  NM_BARLABEL,                    NULL,        0, 0, NULL },
    /* mutual-exclude bits are item positions in this menu (3, 4, 5) */
    { NM_ITEM,  (STRPTR)"EOL: Windows (CRLF)",  NULL,        CHECKIT, 0x30, (APTR)CMD_EOL_CRLF },
    { NM_ITEM,  (STRPTR)"EOL: Amiga (LF)",      NULL,        CHECKIT, 0x28, (APTR)CMD_EOL_LF },
    { NM_ITEM,  (STRPTR)"EOL: Mac (CR)",        NULL,        CHECKIT, 0x18, (APTR)CMD_EOL_CR },

    { NM_TITLE, (STRPTR)"View",                 NULL,        0, 0, NULL },
    { NM_ITEM,  (STRPTR)"Status Bar",           NULL,        CHECKIT | MENUTOGGLE, 0, (APTR)CMD_STATUS },

    { NM_TITLE, (STRPTR)"Help",                 NULL,        0, 0, NULL },
    { NM_ITEM,  (STRPTR)"About Notepad",        NULL,        0, 0, (APTR)CMD_ABOUT },

    { NM_END,   NULL,                           NULL,        0, 0, NULL }
};

static void SetNewMenuCheck(LONG cmd, BOOL on)
{
    struct NewMenu *nm;
    for (nm = newMenu; nm->nm_Type != NM_END; nm++)
        if ((LONG)nm->nm_UserData == cmd) {
            if (on) nm->nm_Flags |= CHECKED; else nm->nm_Flags &= ~CHECKED;
        }
}

/* put the check mark on the menu item matching eolMode */
static void SyncEolMenu(void)
{
    static const LONG cmds[3] = { CMD_EOL_LF, CMD_EOL_CRLF, CMD_EOL_CR };
    struct Menu *m;
    struct MenuItem *it;
    LONG cmd;
    int i;

    for (i = 0; i < 3; i++) SetNewMenuCheck(cmds[i], (BOOL)(i == eolMode));
    if (!win || !menuStrip) return;

    ClearMenuStrip(win);
    for (m = menuStrip; m; m = m->NextMenu)
        for (it = m->FirstItem; it; it = it->NextItem) {
            cmd = (LONG)GTMENUITEM_USERDATA(it);
            for (i = 0; i < 3; i++)
                if (cmd == cmds[i]) {
                    if (i == eolMode) it->Flags |= CHECKED; else it->Flags &= ~CHECKED;
                }
        }
    ResetMenuStrip(win, menuStrip);
}

static void SetEol(int mode)
{
    if (mode != eolMode) {
        eolMode = mode;
        modified = TRUE;          /* the file on disk will change */
        lastLn = -1;              /* redraw the status bar        */
    }
    SyncEolMenu();
}

/* ------------------------------------------------------------------ */
/*  Preferences                                                        */
/* ------------------------------------------------------------------ */

static void LoadPrefs(void)
{
    static char b[512];
    char *p, *q;
    BPTR fh;
    LONG n;

    if (!(fh = Open((STRPTR)"ENV:WNote.prefs", MODE_OLDFILE))) return;
    n = Read(fh, b, sizeof(b) - 1);
    Close(fh);
    if (n <= 0) return;
    b[n] = 0;

    for (p = b; *p; ) {
        if (!strncmp(p, "WRAP=", 5))        { p += 5; wordWrap  = (BOOL)(ParseNum(&p) != 0); }
        else if (!strncmp(p, "STATUS=", 7)) { p += 7; statusBar = (BOOL)(ParseNum(&p) != 0); }
        else if (!strncmp(p, "SIZE=", 5))   { p += 5; edFontSize = (UWORD)ParseNum(&p); }
        else if (!strncmp(p, "FONT=", 5)) {
            p += 5;
            for (q = edFontName; *p && *p != '\n' && q < edFontName + sizeof(edFontName) - 1; )
                *q++ = *p++;
            *q = 0;
        } else if (!strncmp(p, "WIN=", 4)) {
            p += 4;
            prefL = (WORD)ParseNum(&p); prefT = (WORD)ParseNum(&p);
            prefW = (WORD)ParseNum(&p); prefH = (WORD)ParseNum(&p);
        } else if (!strncmp(p, "DRAWER=", 7)) {
            p += 7;
            for (q = lastDrawer; *p && *p != '\n' && q < lastDrawer + PATHLEN - 1; ) *q++ = *p++;
            *q = 0;
        }
        while (*p && *p != '\n') p++;
        if (*p) p++;
    }
}

static void WritePrefsTo(const char *name, const char *data)
{
    BPTR fh;
    if ((fh = Open((STRPTR)name, MODE_NEWFILE))) {
        Write(fh, (APTR)data, strlen(data));
        Close(fh);
    }
}

static void SavePrefs(void)
{
    static char b[800];
    if (!win) return;
    sprintf(b, "WRAP=%d\nSTATUS=%d\nFONT=%s\nSIZE=%d\nWIN=%d %d %d %d\nDRAWER=%s\n",
            wordWrap ? 1 : 0, statusBar ? 1 : 0, edFontName, (int)edFontSize,
            (int)win->LeftEdge, (int)win->TopEdge, (int)win->Width, (int)win->Height,
            lastDrawer);
    WritePrefsTo("ENV:WNote.prefs", b);
    WritePrefsTo("ENVARC:WNote.prefs", b);
}

/* ------------------------------------------------------------------ */
/*  Setup / teardown                                                   */
/* ------------------------------------------------------------------ */

static BOOL OpenLibs(void)
{
    IntuitionBase = (struct IntuitionBase *)OpenLibrary((STRPTR)"intuition.library", 39);
    GfxBase       = (struct GfxBase *)OpenLibrary((STRPTR)"graphics.library", 39);
    LayersBase    = OpenLibrary((STRPTR)"layers.library", 39);
    GadToolsBase  = OpenLibrary((STRPTR)"gadtools.library", 39);
    AslBase       = OpenLibrary((STRPTR)"asl.library", 38);
    KeymapBase    = OpenLibrary((STRPTR)"keymap.library", 37);
    IFFParseBase  = OpenLibrary((STRPTR)"iffparse.library", 39);
    DiskfontBase  = OpenLibrary((STRPTR)"diskfont.library", 36);
    WorkbenchBase = OpenLibrary((STRPTR)"workbench.library", 37);
    return (BOOL)(IntuitionBase && GfxBase && LayersBase && GadToolsBase &&
                  AslBase && KeymapBase);
}

static void CloseLibs(void)
{
    if (WorkbenchBase) CloseLibrary(WorkbenchBase);
    if (DiskfontBase)  CloseLibrary(DiskfontBase);
    if (IFFParseBase)  CloseLibrary(IFFParseBase);
    if (KeymapBase)    CloseLibrary(KeymapBase);
    if (AslBase)       CloseLibrary(AslBase);
    if (GadToolsBase)  CloseLibrary(GadToolsBase);
    if (LayersBase)    CloseLibrary(LayersBase);
    if (GfxBase)       CloseLibrary((struct Library *)GfxBase);
    if (IntuitionBase) CloseLibrary((struct Library *)IntuitionBase);
}

static APTR SysImage(ULONG which, UWORD size)
{
    return NewObject(NULL, (UBYTE *)SYSICLASS,
                     SYSIA_DrawInfo, (ULONG)dri,
                     SYSIA_Which,    which,
                     SYSIA_Size,     size,
                     TAG_DONE);
}

static BOOL CreateScrollers(void)
{
    UWORD res = (scr->Flags & SCREENHIRES) ? SYSISIZE_MEDRES : SYSISIZE_LOWRES;
    WORD sw, sh, uph, dnh, lfw, rtw, btop;
    BOOL borderless = (BOOL)((dri->dri_Flags & DRIF_NEWLOOK) && dri->dri_Depth != 1);

    sizeImg  = SysImage(SIZEIMAGE, res);
    upImg    = SysImage(UPIMAGE, res);
    downImg  = SysImage(DOWNIMAGE, res);
    leftImg  = SysImage(LEFTIMAGE, res);
    rightImg = SysImage(RIGHTIMAGE, res);
    if (!sizeImg || !upImg || !downImg || !leftImg || !rightImg) return FALSE;

    sw  = ((struct Image *)sizeImg)->Width;
    sh  = ((struct Image *)sizeImg)->Height;
    uph = ((struct Image *)upImg)->Height;
    dnh = ((struct Image *)downImg)->Height;
    lfw = ((struct Image *)leftImg)->Width;
    rtw = ((struct Image *)rightImg)->Width;
    btop = scr->WBorTop + scr->Font->ta_YSize + 1;

    vProp = NewObject(NULL, (UBYTE *)PROPGCLASS,
                GA_ID,          GID_VPROP,
                GA_RelRight,    -(sw - 5),
                GA_Top,         btop + 1,
                GA_Width,       sw - 8,
                GA_RelHeight,   -(btop + 1 + uph + dnh + sh + 1),
                GA_RightBorder, TRUE,
                PGA_Freedom,    FREEVERT,
                PGA_NewLook,    TRUE,
                PGA_Borderless, (ULONG)borderless,
                PGA_Total,      1,
                PGA_Visible,    1,
                ICA_TARGET,     ICTARGET_IDCMP,
                TAG_DONE);
    upBtn = NewObject(NULL, (UBYTE *)BUTTONGCLASS,
                GA_ID,          GID_UP,
                GA_Image,       (ULONG)upImg,
                GA_RelRight,    -(sw - 1),
                GA_RelBottom,   -(sh + dnh + uph - 1),
                GA_Width,       ((struct Image *)upImg)->Width,
                GA_Height,      uph,
                GA_RightBorder, TRUE,
                GA_Previous,    (ULONG)vProp,
                ICA_TARGET,     ICTARGET_IDCMP,
                TAG_DONE);
    downBtn = NewObject(NULL, (UBYTE *)BUTTONGCLASS,
                GA_ID,          GID_DOWN,
                GA_Image,       (ULONG)downImg,
                GA_RelRight,    -(sw - 1),
                GA_RelBottom,   -(sh + dnh - 1),
                GA_Width,       ((struct Image *)downImg)->Width,
                GA_Height,      dnh,
                GA_RightBorder, TRUE,
                GA_Previous,    (ULONG)upBtn,
                ICA_TARGET,     ICTARGET_IDCMP,
                TAG_DONE);
    hProp = NewObject(NULL, (UBYTE *)PROPGCLASS,
                GA_ID,          GID_HPROP,
                GA_Left,        3,
                GA_RelBottom,   -(sh - 4),
                GA_RelWidth,    -(sw + lfw + rtw + 4),
                GA_Height,      sh - 6,
                GA_BottomBorder,TRUE,
                GA_Previous,    (ULONG)downBtn,
                PGA_Freedom,    FREEHORIZ,
                PGA_NewLook,    TRUE,
                PGA_Borderless, (ULONG)borderless,
                PGA_Total,      1,
                PGA_Visible,    1,
                ICA_TARGET,     ICTARGET_IDCMP,
                TAG_DONE);
    leftBtn = NewObject(NULL, (UBYTE *)BUTTONGCLASS,
                GA_ID,          GID_LEFT,
                GA_Image,       (ULONG)leftImg,
                GA_RelRight,    -(sw + rtw + lfw - 1),
                GA_RelBottom,   -(((struct Image *)leftImg)->Height - 1),
                GA_Width,       lfw,
                GA_Height,      ((struct Image *)leftImg)->Height,
                GA_BottomBorder,TRUE,
                GA_Previous,    (ULONG)hProp,
                ICA_TARGET,     ICTARGET_IDCMP,
                TAG_DONE);
    rightBtn = NewObject(NULL, (UBYTE *)BUTTONGCLASS,
                GA_ID,          GID_RIGHT,
                GA_Image,       (ULONG)rightImg,
                GA_RelRight,    -(sw + rtw - 1),
                GA_RelBottom,   -(((struct Image *)rightImg)->Height - 1),
                GA_Width,       rtw,
                GA_Height,      ((struct Image *)rightImg)->Height,
                GA_BottomBorder,TRUE,
                GA_Previous,    (ULONG)leftBtn,
                ICA_TARGET,     ICTARGET_IDCMP,
                TAG_DONE);

    return (BOOL)(vProp && upBtn && downBtn && hProp && leftBtn && rightBtn);
}

static void FreeScrollers(void)
{
    if (rightBtn) DisposeObject(rightBtn);
    if (leftBtn)  DisposeObject(leftBtn);
    if (hProp)    DisposeObject(hProp);
    if (downBtn)  DisposeObject(downBtn);
    if (upBtn)    DisposeObject(upBtn);
    if (vProp)    DisposeObject(vProp);
    if (rightImg) DisposeObject(rightImg);
    if (leftImg)  DisposeObject(leftImg);
    if (downImg)  DisposeObject(downImg);
    if (upImg)    DisposeObject(upImg);
    if (sizeImg)  DisposeObject(sizeImg);
}

static BOOL OpenGUI(void)
{
    WORD l, t, w, h;
    struct TextFont *df;

    if (!(scr = LockPubScreen(NULL))) return FALSE;
    if (!(dri = GetScreenDrawInfo(scr))) return FALSE;
    if (!(vi = GetVisualInfoA(scr, NULL))) return FALSE;
    scrFont = dri->dri_Font;

    /* Notepad colours: black text on white, highlighted selection */
    penBG    = dri->dri_Pens[SHINEPEN];
    penFG    = dri->dri_Pens[TEXTPEN];
    penSelBG = dri->dri_Pens[FILLPEN];
    penSelFG = dri->dri_Pens[FILLTEXTPEN];
    if (penBG == penFG) penBG = dri->dri_Pens[BACKGROUNDPEN];

    if (!CreateScrollers()) return FALSE;

    SetNewMenuCheck(CMD_WRAP, wordWrap);
    SetNewMenuCheck(CMD_STATUS, statusBar);
    SyncEolMenu();                  /* win is not open yet: newMenu only */
    if (!(menuStrip = CreateMenus(newMenu, TAG_DONE))) return FALSE;
    if (!LayoutMenus(menuStrip, vi, GTMN_NewLookMenus, TRUE, TAG_DONE)) return FALSE;

    w = (prefW > 0) ? prefW : (scr->Width > 700 ? 640 : scr->Width - 40);
    h = (prefH > 0) ? prefH : (scr->Height * 2) / 3;
    if (w > scr->Width)  w = scr->Width;
    if (h > scr->Height) h = scr->Height;
    l = (prefL >= 0) ? prefL : 20;
    t = (prefT >= 0) ? prefT : scr->BarHeight + 10;
    if (l + w > scr->Width)  l = scr->Width - w;
    if (t + h > scr->Height) t = scr->Height - h;

    win = OpenWindowTags(NULL,
            WA_Left,         l,
            WA_Top,          t,
            WA_Width,        w,
            WA_Height,       h,
            WA_MinWidth,     200,
            WA_MinHeight,    100,
            WA_MaxWidth,     ~0,
            WA_MaxHeight,    ~0,
            WA_Title,        (ULONG)"Untitled - Notepad",
            WA_PubScreen,    (ULONG)scr,
            WA_Gadgets,      (ULONG)vProp,
            WA_SizeGadget,   TRUE,
            WA_SizeBRight,   TRUE,
            WA_SizeBBottom,  TRUE,
            WA_DragBar,      TRUE,
            WA_DepthGadget,  TRUE,
            WA_CloseGadget,  TRUE,
            WA_Activate,     TRUE,
            WA_ReportMouse,  TRUE,
            WA_SmartRefresh, TRUE,
            WA_NewLookMenus, TRUE,
            WA_IDCMP,        IDCMP_CLOSEWINDOW | IDCMP_NEWSIZE | IDCMP_REFRESHWINDOW |
                             IDCMP_MENUPICK | IDCMP_RAWKEY | IDCMP_MOUSEBUTTONS |
                             IDCMP_MOUSEMOVE | IDCMP_INTUITICKS | IDCMP_IDCMPUPDATE,
            TAG_DONE);
    if (!win) return FALSE;
    rp = win->RPort;
    SetMenuStrip(win, menuStrip);

    /* editor font: prefs, else the system default (fixed width) font */
    if (!edFontName[0] || !edFontSize || !SetEditorFont(edFontName, edFontSize)) {
        df = GfxBase->DefaultFont;
        if (!SetEditorFont(df->tf_Message.mn_Node.ln_Name, df->tf_YSize)) {
            if (!SetEditorFont("topaz.font", 8)) return FALSE;
        }
    }

    if (WorkbenchBase && (appPort = CreateMsgPort()))
        appWin = AddAppWindowA(1, 0, win, appPort, NULL);

    return TRUE;
}

static void CloseGUI(void)
{
    struct Message *m;

    if (appWin) RemoveAppWindow(appWin);
    if (appPort) {
        while ((m = GetMsg(appPort))) ReplyMsg(m);
        DeleteMsgPort(appPort);
    }
    if (win) {
        ClearMenuStrip(win);
        CloseWindow(win);
        win = NULL;
    }
    if (edFont)    CloseFont(edFont);
    if (clipRgn)   DisposeRegion(clipRgn);
    if (menuStrip) FreeMenus(menuStrip);
    FreeScrollers();
    if (vi)  FreeVisualInfo(vi);
    if (dri) FreeScreenDrawInfo(scr, dri);
    if (scr) UnlockPubScreen(NULL, scr);
}

static void FreeBuffers(void)
{
    if (buf)      FreeVec(buf);
    if (rowStart) FreeVec(rowStart);
    if (rowLine)  FreeVec(rowLine);
    if (tmpStart) FreeVec(tmpStart);
    if (tmpLine)  FreeVec(tmpLine);
    if (undo.del) FreeVec(undo.del);
}

static void PathFromLock(BPTR lock, STRPTR name, char *out)
{
    out[0] = 0;
    if (lock && NameFromLock(lock, (STRPTR)out, PATHLEN)) {
        if (name && name[0]) AddPart((STRPTR)out, name, PATHLEN);
    } else if (name) {
        strncpy(out, (char *)name, PATHLEN - 1);
        out[PATHLEN - 1] = 0;
    }
}

/* ------------------------------------------------------------------ */
/*  Event loop                                                         */
/* ------------------------------------------------------------------ */

static void EventLoop(void)
{
    struct IntuiMessage *im;
    struct AppMessage *am;
    struct MenuItem *item;
    ULONG cls, sigs, secs, micros, tagv;
    UWORD code, qual, menuNum;
    WORD mx, my;
    APTR iaddr, prev;
    LONG gid, ptop, p, oldViewW;
    BOOL hasTop;
    static char dropped[PATHLEN];

    while (running) {
        UpdateView();
        sigs = Wait((1UL << win->UserPort->mp_SigBit) |
                    (appPort ? (1UL << appPort->mp_SigBit) : 0) |
                    SIGBREAKF_CTRL_C);

        if (sigs & SIGBREAKF_CTRL_C) {
            if (CheckSave()) running = FALSE;
        }

        while (running && (im = GT_GetIMsg(win->UserPort))) {
            cls = im->Class; code = im->Code; qual = im->Qualifier;
            mx = im->MouseX; my = im->MouseY;
            secs = im->Seconds; micros = im->Micros;
            iaddr = im->IAddress;
            prev = NULL;
            gid = 0; hasTop = FALSE; ptop = 0;
            if (cls == IDCMP_RAWKEY && iaddr) prev = *(APTR *)iaddr;
            if (cls == IDCMP_IDCMPUPDATE) {
                if (FindTag((struct TagItem *)iaddr, GA_ID, &tagv)) gid = (LONG)tagv;
                if (FindTag((struct TagItem *)iaddr, PGA_Top, &tagv)) { hasTop = TRUE; ptop = (LONG)tagv; }
            }
            GT_ReplyIMsg(im);

            switch (cls) {
                case IDCMP_CLOSEWINDOW:
                    if (CheckSave()) running = FALSE;
                    break;

                case IDCMP_REFRESHWINDOW:
                    BeginRefresh(win);
                    EndRefresh(win, TRUE);
                    dirtyAll = TRUE;
                    break;

                case IDCMP_NEWSIZE:
                    oldViewW = viewW;
                    ComputeLayout();
                    if (wordWrap && viewW != oldViewW) Relayout_KeepTop();
                    dirtyAll = TRUE;
                    lastLn = -1;
                    break;

                case IDCMP_MENUPICK:
                    menuNum = code;
                    while (menuNum != MENUNULL && running) {
                        item = ItemAddress(menuStrip, menuNum);
                        if (!item) break;
                        DoCommand((LONG)GTMENUITEM_USERDATA(item), item);
                        UpdateView();
                        menuNum = item->NextSelect;
                    }
                    break;

                case IDCMP_RAWKEY:
                    HandleKey(code, qual, prev);
                    break;

                case IDCMP_MOUSEBUTTONS:
                    if (code == SELECTDOWN && InText(mx, my)) {
                        p = PosFromXY(mx, my);
                        BreakUndo();
                        desiredX = -1;
                        if (p == lastClickPos && DoubleClick(lastSecs, lastMicros, secs, micros)) {
                            SelectWord(p);
                            dragging = FALSE;
                            lastClickPos = -1;
                        } else {
                            cursor = p;
                            if (!(qual & QUAL_SHIFT)) anchor = p;
                            dragging = TRUE;
                            lastClickPos = p;
                            lastSecs = secs; lastMicros = micros;
                        }
                        needEnsure = TRUE;
                    } else if (code == SELECTUP) dragging = FALSE;
                    break;

                case IDCMP_MOUSEMOVE:
                    if (dragging && !(qual & IEQUALIFIER_LEFTBUTTON)) dragging = FALSE;
                    if (dragging) {
                        cursor = PosFromXY(mx, my);
                        needEnsure = TRUE;
                    }
                    break;

                case IDCMP_INTUITICKS:
                    if (dragging && !(qual & IEQUALIFIER_LEFTBUTTON)) dragging = FALSE;
                    if (dragging) {
                        mx = win->MouseX; my = win->MouseY;
                        if (my < textT || my > textB || mx < textL || mx > textR) {
                            cursor = PosFromXY(mx, my);
                            needEnsure = TRUE;
                        }
                    }
                    break;

                case IDCMP_IDCMPUPDATE:
                    switch (gid) {
                        case GID_VPROP:
                            if (hasTop && ptop != (vCache[2] >> vShift))
                                topRow = ptop << vShift;
                            break;
                        case GID_HPROP:
                            if (hasTop && ptop != (hCache[2] >> hShift))
                                scrollX = ptop << hShift;
                            break;
                        case GID_UP:    topRow--; break;
                        case GID_DOWN:  topRow++; break;
                        case GID_LEFT:  scrollX -= charW * 4; break;
                        case GID_RIGHT: scrollX += charW * 4; break;
                    }
                    break;
            }
        }

        if (appPort) {
            dropped[0] = 0;
            while ((am = (struct AppMessage *)GetMsg(appPort))) {
                if (am->am_NumArgs > 0 && !dropped[0])
                    PathFromLock(am->am_ArgList[0].wa_Lock, am->am_ArgList[0].wa_Name, dropped);
                ReplyMsg((struct Message *)am);
            }
            if (dropped[0] && running) {
                WindowToFront(win);
                ActivateWindow(win);
                if (CheckSave()) LoadFile(dropped);
            }
        }
    }
}

/* ------------------------------------------------------------------ */
/*  main                                                               */
/* ------------------------------------------------------------------ */

/*
 * The Shell's default stack is only 4K, and the ASL requesters, GadTools
 * and the layers code all run on our stack. Overflowing it silently
 * corrupts free memory and crashes later (e.g. Guru 80000006 when a large
 * file is then loaded). So WNote switches itself to a 32K stack whenever
 * it was started with less, whatever the Shell or icon says.
 *
 * SAS/C: its startup code (c.o) does the swap itself when __stack is set,
 * and keeps its stack checking in step with the new stack. A manual swap
 * would trip SAS/C's default stack checking, so it is only used for
 * other compilers.
 */
#define WANT_STACK 32768UL

#ifdef __SASC
long __stack = WANT_STACK;

static int RealMain(void);
static int    gArgc;
static char **gArgv;

int main(int argc, char **argv)
{
    gArgc = argc;
    gArgv = argv;
    return RealMain();
}
#else
static int    gArgc;
static char **gArgv;
static int    gRc;
static APTR   gStack;
static struct StackSwapStruct gSwap;

static int RealMain(void);

int main(int argc, char **argv)
{
    struct Task *me = FindTask(NULL);

    gArgc = argc;
    gArgv = argv;
    if ((ULONG)me->tc_SPUpper - (ULONG)me->tc_SPLower >= WANT_STACK ||
        !(gStack = AllocVec(WANT_STACK, MEMF_ANY)))
        return RealMain();              /* big enough already, or no memory */

    /* only statics from here until the stack is swapped back, and
       RealMain takes no arguments, so nothing refers to the old stack */
    gSwap.stk_Lower   = gStack;
    gSwap.stk_Upper   = (ULONG)gStack + WANT_STACK;
    gSwap.stk_Pointer = (APTR)gSwap.stk_Upper;
    StackSwap(&gSwap);
    gRc = RealMain();
    StackSwap(&gSwap);
    FreeVec(gStack);
    return gRc;
}
#endif /* __SASC */

static int RealMain(void)
{
    static char startFile[PATHLEN];
    struct WBStartup *wbs;
    int argc = gArgc;
    char **argv = gArgv;
    int rc = 20;

    startFile[0] = 0;
    fileName[0] = 0;
    lastDrawer[0] = 0;
    edFontName[0] = 0;
    memset(&undo, 0, sizeof(undo));

    if (!OpenLibs()) goto done;

    if (argc >= 2) {
        strncpy(startFile, argv[1], PATHLEN - 1);
        startFile[PATHLEN - 1] = 0;
    } else if (argc == 0 && argv) {
        wbs = (struct WBStartup *)argv;
        if (wbs->sm_NumArgs > 1)
            PathFromLock(wbs->sm_ArgList[1].wa_Lock, wbs->sm_ArgList[1].wa_Name, startFile);
    }

    if (!EnsureCap(4096)) goto done;
    LoadPrefs();
    {
        char v[8];
        debugMode = (BOOL)(GetVar((STRPTR)"WNote.debug", (STRPTR)v, sizeof(v), 0) > 0 && v[0] == '1');
        dbgText[0] = 0; dbgText[40] = 0;
    }
    if (!OpenGUI()) goto done;

    ResetView();
    if (startFile[0]) OpenNamed(startFile);

    EventLoop();
    SavePrefs();
    rc = 0;

done:
    CloseGUI();
    CloseLibs();
    FreeBuffers();
    return rc;
}
