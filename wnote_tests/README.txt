WNote 1.1 test files
====================

Tests for the two new features: line-ending handling and safe save.
"Status" means the line-ending field at the right of the status bar.
To see the actual bytes of a file from the Shell:

    Type <file> HEX

In HEX output, 0D = CR and 0A = LF.

Tip: copy this drawer to RAM: first, so the originals stay unchanged:

    Copy wnote_tests RAM:wt ALL
    CD RAM:wt


1. Line endings: open, check, save unchanged
--------------------------------------------
For each file: open it, check what you see, then make a small edit,
undo it (or type a character and delete it) and Save (Ctrl+S). Then
compare the bytes with Type HEX.

File                  Status          Expected on screen / after save
--------------------  --------------  -----------------------------------
eol_crlf.txt          Windows (CRLF)  4 lines, third indented by a tab.
                                      Saved file is byte-identical.
eol_lf.txt            Amiga (LF)      4 lines. Byte-identical.
eol_cr.txt            Mac (CR)        4 lines. (WNote 1.0 showed one long
                                      line.) Byte-identical.
cr_at_end.txt         Mac (CR)        "abc" plus an empty 2nd line.
                                      Byte-identical (61 62 63 0D).
cr_blank_last.txt     Mac (CR)        Text line, then two empty lines.
                                      Byte-identical.
no_final_eol.txt      Windows (CRLF)  2 lines, no break after the last.
                                      Byte-identical (no CR/LF added).
one_line.txt          Amiga (LF)      1 line (no break at all: LF is the
                                      default). Byte-identical.
empty.txt             Amiga (LF)      Empty. Saves as 0 bytes.
big_crlf.txt          Windows (CRLF)  6000 lines, 414000 bytes.
                                      Byte-identical.

Mixed files (the first line break decides the format):

mixed_crlf_first.txt  Windows (CRLF)  The lone LF is a line break; the
                                      lone CR is NOT (shown as a control
                                      character). After save the lone LF
                                      becomes CR LF; the lone CR stays.
mixed_cr_first.txt    Mac (CR)        4 lines: CR, CRLF and LF all count
                                      as breaks. After save every break
                                      is a single CR (0D).
mixed_lf_first.txt    Amiga (LF)      3 lines; the stray CR is shown as a
                                      control character and saved as-is.


2. Line endings: converting with the Format menu
------------------------------------------------
a) Open eol_lf.txt. The Format menu shows a check on "EOL: Amiga (LF)".
b) Choose "EOL: Windows (CRLF)". Expect: check mark moves, status shows
   Windows (CRLF), title gets a "*" (modified).
c) Save. Type HEX shows 0D 0A at every line end.
d) Choose "EOL: Mac (CR)", save: every line end is 0D only.
e) Choose "EOL: Amiga (LF)", save: back to 0A only, identical to the
   original eol_lf.txt.
f) Choosing the item that is already checked must NOT mark the file
   modified.
g) File > New: check mark returns to "EOL: Amiga (LF)".
h) Open eol_cr.txt, then eol_crlf.txt: the check mark follows each file.


3. Safe save: protection bits and comments are kept
---------------------------------------------------
    Copy eol_lf.txt prot.txt
    Protect prot.txt +a
    SetComment prot.txt "keep this comment"
    List prot.txt

Open prot.txt, edit, save, then List prot.txt again. Expect:
- the comment is still there,
- the protection bits are the same except "a" (archived) is cleared,
- no WN????????.tmp file is left in the drawer.

Delete-protected file (should save fine, and stay delete-protected):

    Protect prot.txt -d
    (open in WNote, edit, save)
    List prot.txt          ; "d" is still missing
    Protect prot.txt +d

Write-protected file (should be refused, file unchanged):

    Protect prot.txt -w
    (open in WNote, edit, save)

Expect a "Cannot save file" error (write protected). The file on
disk is unchanged and the title keeps its "*".

    Protect prot.txt +w


4. Safe save: disk full
-----------------------
Use a blank, scratch floppy (or a blank ADF in the emulator) - this test
fills it up. A DD floppy holds about 880K; big_crlf.txt is 414000 bytes.

    Format DRIVE DF0: NAME Scratch NOICONS QUICK
    Copy big_crlf.txt DF0:a.txt
    Copy big_crlf.txt DF0:b.txt
    Info DF0:              ; should be nearly full

Open DF0:a.txt in WNote, add a line, Save. There is no room for a second
copy, so expect the requester:

    "There is not enough room on the disk to save a.txt safely.
     Overwrite the existing file directly? ..."

- Cancel: a.txt on disk is unchanged (check with Type, or compare its
  size with List); no .tmp file is left; the title keeps its "*".
- Overwrite: the file is written directly (as WNote 1.0 always did)
  and the "*" goes away.

Then Delete DF0:b.txt and save again: it should save without asking.


5. Safe save: other cases
-------------------------
- Save As a new name in a drawer: the file is created normally.
- MakeDir RAM:dir.txt, then Save As RAM:dir.txt and answer Yes to
  "replace it?": expect a "Cannot save file" error (wrong object type);
  the drawer is untouched. (Save As adds ".txt" to names without a dot,
  so the drawer name needs one.)
- Save As "RAM:" path with a 30-character file name, e.g.
  RAM:abcdefghijklmnopqrstuvwxyz.txt : must work (temp name is short).
- Write-protected disk (floppy write-protect tab on): expect an error,
  original untouched.
