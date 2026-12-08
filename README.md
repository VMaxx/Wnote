# Wnote
Windows Notepad work-alike for AmigaOS 3.1+ (Kickstart V39)

Claude generated

# Features
File   : New, Open..., Save, Save As..., Print..., Exit
Edit   : Undo (single level, undo-of-undo = redo), Cut, Copy, Paste,
         Delete, Find..., Find Next (F3), Find Previous (Shift+F3),
         Replace..., Go To..., Select All, Time/Date (F5)
Format : Word Wrap, Font...
View   : Status Bar (Ln/Col and line-ending type)
Help   : About
 - "*Untitled - Notepad" style title, save-changes prompt on New/Open/Exit
 - Resizable window with border scrollbars, mouse selection,
   double-click word select, shift-click, drag auto-scroll, mouse wheel
 - Shared clipboard (IFF FTXT on clipboard.device unit 0)
 - Windows (CRLF), Amiga (LF) and old Mac (CR) line endings are detected
   and kept on save; Format menu converts between them
 - Safe save: writes a temp file, then replaces the original, so a full
   disk or write error never destroys the existing file
 - Open files from the Shell, by icon (default tool / shift-click),
   or by dropping icons on the window (AppWindow)
 - Settings (font, wrap, status bar, window box) kept in ENV(ARC):WNote.prefs

# Keys
   (Windows style, Ctrl based; Right-Amiga menu shortcuts also work):
 - Ctrl+N/O/S/P        New / Open / Save (Ctrl+Shift+S = Save As) / Print
 - Ctrl+Z/X/C/V/A      Undo / Cut / Copy / Paste / Select All
 - Ctrl+F/H/G          Find / Replace / Go To
 - F3, Shift+F3, F5    Find Next / Find Previous / Time-Date
 - Shift+Del, Ctrl+Ins, Shift+Ins   Cut / Copy / Paste
 - Arrows (+Shift to select), Ctrl+Left/Right word, Ctrl+Bksp/Del word delete
 - Home/End/PgUp/PgDn (PC keyboard) - or Alt+Left/Right (line start/end),
 - Alt+Up/Down (page), Ctrl+Up/Down or Ctrl+Home/End (document start/end)
 
 # Build
    vbcc     : 'vc +aos68k -c99 -O2 -o WNote wnote.c -lamiga'
    gcc      : 'm68k-amigaos-gcc -O2 -noixemul -o WNote wnote.c'
    SAS/C    : 'sc wnote.c LINK PROGRAMNAME=WNote'
               (without LINK, sc only compiles to wnote.o)
