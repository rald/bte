BTE Text Editor
===============
Build (classic MinGW32 g++ 6.3.0):
  mingw32-make
Clean:
  mingw32-make clean
Run: bte.exe [filename]
Menus: Alt (Alt+F File, Alt+E Edit, Alt+S Search)
Menu Accelerators: press bracketed letter inside an open menu
Selection: Shift+Arrows/Home/End/PgUp/PgDn, Esc (Clear)
Search/Replace: Interactive Find and Replace status bar prompts with Find [N]ext / Find [P]rev; selection-scoped Replace/Replace All supported
Clipboard: Internal editor buffer only
Indent/Unindent: Tab to indent selection, Shift+Tab to unindent (also in Edit menu; default: tabs, tab size 4)
Edit Conversions: Tabs to Spaces and Spaces to Tabs in Edit menu (selection-scoped if active, otherwise whole buffer)
Go To Line: Search menu -> [G]o To Line...
Default App Registration:
  bte.exe --register [.ext ...]
  bte.exe --unregister [.ext ...]
