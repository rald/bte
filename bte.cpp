#define _WIN32_IE 0x0500
#include <windows.h>
#include <commdlg.h>
#include <string>
#include <vector>
#include <fstream>
#include <algorithm>
#include <cctype>
#include <cstddef>

namespace {

enum ResourceIds {
    IDI_APP_ICON       = 101,
    IDR_MAINMENU       = 102,
    IDD_GOTO           = 103,
    IDD_FIND           = 104,
    IDD_REPLACE        = 105,

    IDC_GOTO_EDIT      = 201,
    IDC_FIND_EDIT      = 202,
    IDC_FIND_NEXT      = 203,
    IDC_FIND_PREV      = 204,
    IDC_REPLACE_FIND   = 205,
    IDC_REPLACE_WITH   = 206,
    IDC_REPLACE_NEXT   = 207,
    IDC_REPLACE_PREV   = 208,
    IDC_REPLACE_ONE    = 209,
    IDC_REPLACE_ALL    = 210,

    IDM_FILE_NEW       = 1001,
    IDM_FILE_OPEN      = 1002,
    IDM_FILE_SAVE      = 1003,
    IDM_FILE_SAVEAS    = 1004,
    IDM_FILE_EXIT      = 1005,

    IDM_EDIT_UNDO      = 1101,
    IDM_EDIT_REDO      = 1102,
    IDM_EDIT_CUT       = 1103,
    IDM_EDIT_COPY      = 1104,
    IDM_EDIT_PASTE     = 1105,
    IDM_EDIT_SELECTALL = 1106,
    IDM_EDIT_INDENT    = 1107,
    IDM_EDIT_UNINDENT  = 1108,
    IDM_EDIT_GOTO      = 1109,
    IDM_EDIT_FIND      = 1110,
    IDM_EDIT_REPLACE   = 1111
};

const char* kWndClassName = "BteEditorWindowClass";
const char* kAppTitle     = "BTE - Minimalist Notepad";

const COLORREF kDarkBgColor   = RGB(30, 30, 30);
const COLORREF kDarkTextColor = RGB(212, 212, 212);

std::string toLowerAscii(const std::string& s) {
    std::string out(s);
    for (size_t i = 0; i < out.size(); ++i) {
        out[i] = static_cast<char>(std::tolower(static_cast<unsigned char>(out[i])));
    }
    return out;
}

std::string normalizeToCrlf(const std::string& text) {
    std::string out;
    out.reserve(text.size() + 16);
    for (size_t i = 0; i < text.size(); ++i) {
        char c = text[i];
        if (c == '\r') {
            out.push_back('\r');
            if (i + 1 < text.size() && text[i + 1] == '\n') {
                out.push_back('\n');
                ++i;
            } else {
                out.push_back('\n');
            }
        } else if (c == '\n') {
            out.push_back('\r');
            out.push_back('\n');
        } else {
            out.push_back(c);
        }
    }
    return out;
}

} // namespace

class EditorApp {
public:
    EditorApp(const std::string& cmdLine = std::string())
        : hInstance_(NULL),
          hMainWnd_(NULL),
          hEditWnd_(NULL),
          origEditProc_(NULL),
          hFont_(NULL),
          hDarkBrush_(NULL),
          hFindDlg_(NULL),
          hReplaceDlg_(NULL),
          cmdLine_(cmdLine),
          dirty_(false),
          suppressChange_(false),
          searchDir_(1),
          undoIndex_(0) {}

    ~EditorApp() {
        if (hFont_) {
            DeleteObject(hFont_);
            hFont_ = NULL;
        }
        if (hDarkBrush_) {
            DeleteObject(hDarkBrush_);
            hDarkBrush_ = NULL;
        }
    }

    int run(HINSTANCE hInstance, int nCmdShow) {
        hInstance_ = hInstance;

        if (!registerWindowClass()) {
            return 1;
        }

        hMainWnd_ = CreateWindowExA(
            0,
            kWndClassName,
            kAppTitle,
            WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
            CW_USEDEFAULT, CW_USEDEFAULT, 900, 620,
            NULL,
            LoadMenuA(hInstance_, MAKEINTRESOURCEA(IDR_MAINMENU)),
            hInstance_,
            this
        );

        if (!hMainWnd_) {
            return 1;
        }

        ShowWindow(hMainWnd_, nCmdShow);
        UpdateWindow(hMainWnd_);
        openFileFromCommandLine();
        updateTitle();

        MSG msg;
        while (GetMessageA(&msg, NULL, 0, 0) > 0) {
            if (hFindDlg_ && IsDialogMessageA(hFindDlg_, &msg)) {
                continue;
            }
            if (hReplaceDlg_ && IsDialogMessageA(hReplaceDlg_, &msg)) {
                continue;
            }
            if (handleAccelerator(&msg)) {
                continue;
            }
            TranslateMessage(&msg);
            DispatchMessageA(&msg);
        }

        return static_cast<int>(msg.wParam);
    }

private:
    struct EditSnapshot {
        std::string text;
        DWORD selStart;
        DWORD selEnd;
    };

    HINSTANCE hInstance_;
    HWND hMainWnd_;
    HWND hEditWnd_;
    WNDPROC origEditProc_;
    HFONT hFont_;
    HBRUSH hDarkBrush_;
    HWND hFindDlg_;
    HWND hReplaceDlg_;
    std::string cmdLine_;
    std::string filePath_;
    bool dirty_;
    bool suppressChange_;
    std::string lastFind_;
    std::string lastReplace_;
    int searchDir_; // 1 = DOWN (Find Next), -1 = UP (Find Prev)
    std::vector<EditSnapshot> undoStack_;
    size_t undoIndex_;

    bool registerWindowClass() {
        WNDCLASSEXA wc;
        ZeroMemory(&wc, sizeof(wc));
        wc.cbSize        = sizeof(wc);
        wc.style         = CS_HREDRAW | CS_VREDRAW;
        wc.lpfnWndProc   = EditorApp::staticWndProc;
        wc.cbClsExtra    = 0;
        wc.cbWndExtra    = sizeof(LONG_PTR);
        wc.hInstance     = hInstance_;
        wc.hIcon         = LoadIconA(hInstance_, MAKEINTRESOURCEA(IDI_APP_ICON));
        if (!wc.hIcon) {
            wc.hIcon = LoadIconA(NULL, IDI_APPLICATION);
        }
        wc.hCursor       = LoadCursorA(NULL, IDC_IBEAM);
        wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
        wc.lpszMenuName  = MAKEINTRESOURCEA(IDR_MAINMENU);
        wc.lpszClassName = kWndClassName;
        wc.hIconSm       = wc.hIcon;
        return RegisterClassExA(&wc) != 0;
    }

    static LRESULT CALLBACK staticWndProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam) {
        EditorApp* self = NULL;
        if (msg == WM_NCCREATE) {
            CREATESTRUCTA* cs = reinterpret_cast<CREATESTRUCTA*>(lParam);
            self = reinterpret_cast<EditorApp*>(cs->lpCreateParams);
            SetWindowLongPtrA(hWnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
            self->hMainWnd_ = hWnd;
        } else {
            self = reinterpret_cast<EditorApp*>(GetWindowLongPtrA(hWnd, GWLP_USERDATA));
        }
        if (self) {
            return self->wndProc(hWnd, msg, wParam, lParam);
        }
        return DefWindowProcA(hWnd, msg, wParam, lParam);
    }

    static LRESULT CALLBACK editSubclassProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam) {
        EditorApp* self = reinterpret_cast<EditorApp*>(GetPropA(hWnd, "BteAppPtr"));
        if (self) {
            if (msg == WM_GETDLGCODE) {
                return DLGC_WANTALLKEYS | DLGC_WANTCHARS | DLGC_WANTTAB;
            }
            if (msg == WM_KEYDOWN && wParam == VK_TAB) {
                bool shift = ((GetKeyState(VK_SHIFT) & 0x8000) != 0) ||
                             ((GetAsyncKeyState(VK_SHIFT) & 0x8000) != 0);
                if (shift) {
                    self->editUnindent();
                } else {
                    self->editIndent();
                }
                return 0;
            }
            if (msg == WM_CHAR && (wParam == '\t' || wParam == '\r')) {
                return 0;
            }
            if (msg == WM_KEYDOWN && wParam == VK_RETURN) {
                bool ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
                bool alt  = (GetKeyState(VK_MENU) & 0x8000) != 0;
                if (!ctrl && !alt) {
                    self->editAutoIndent();
                    return 0;
                }
            }
            if (msg == WM_NCDESTROY) {
                RemovePropA(hWnd, "BteAppPtr");
            }
            if (self->origEditProc_) {
                return CallWindowProcA(self->origEditProc_, hWnd, msg, wParam, lParam);
            }
        }
        return DefWindowProcA(hWnd, msg, wParam, lParam);
    }

    LRESULT wndProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam) {
        switch (msg) {
            case WM_CREATE:
                createEditControl(hWnd);
                pushUndoSnapshot();
                return 0;

            case WM_CTLCOLOREDIT:
                if (reinterpret_cast<HWND>(lParam) == hEditWnd_) {
                    HDC hdc = reinterpret_cast<HDC>(wParam);
                    SetTextColor(hdc, kDarkTextColor);
                    SetBkColor(hdc, kDarkBgColor);
                    if (!hDarkBrush_) {
                        hDarkBrush_ = CreateSolidBrush(kDarkBgColor);
                    }
                    return reinterpret_cast<LRESULT>(hDarkBrush_);
                }
                break;

            case WM_SIZE:
                if (hEditWnd_) {
                    MoveWindow(hEditWnd_, 0, 0, LOWORD(lParam), HIWORD(lParam), TRUE);
                }
                return 0;

            case WM_SETFOCUS:
                if (hEditWnd_) {
                    SetFocus(hEditWnd_);
                }
                return 0;

            case WM_COMMAND:
                return handleCommand(wParam, lParam);

            case WM_CLOSE:
                if (!confirmDiscardChanges()) {
                    return 0;
                }
                DestroyWindow(hWnd);
                return 0;

            case WM_DESTROY:
                PostQuitMessage(0);
                return 0;
        }
        return DefWindowProcA(hWnd, msg, wParam, lParam);
    }

    void createEditControl(HWND parent) {
        RECT rc;
        GetClientRect(parent, &rc);

        hEditWnd_ = CreateWindowExA(
            WS_EX_CLIENTEDGE,
            "EDIT",
            "",
            WS_CHILD | WS_VISIBLE | WS_VSCROLL | WS_HSCROLL |
            ES_MULTILINE | ES_AUTOVSCROLL | ES_AUTOHSCROLL | ES_NOHIDESEL,
            0, 0, rc.right, rc.bottom,
            parent,
            reinterpret_cast<HMENU>(1),
            hInstance_,
            NULL
        );

        SetPropA(hEditWnd_, "BteAppPtr", this);
        origEditProc_ = reinterpret_cast<WNDPROC>(
            SetWindowLongPtrA(hEditWnd_, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(EditorApp::editSubclassProc))
        );

        hFont_ = CreateFontA(
            -16, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
            ANSI_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
            DEFAULT_QUALITY, FIXED_PITCH | FF_MODERN, "Consolas"
        );
        if (!hFont_) {
            hFont_ = static_cast<HFONT>(GetStockObject(ANSI_FIXED_FONT));
        }
        SendMessageA(hEditWnd_, WM_SETFONT, reinterpret_cast<WPARAM>(hFont_), TRUE);
        SendMessageA(hEditWnd_, EM_SETLIMITTEXT, 0, 0);
        DWORD tabStop = 16; // 4 dialog units per tab stop
        SendMessageA(hEditWnd_, EM_SETTABSTOPS, 1, reinterpret_cast<LPARAM>(&tabStop));
    }

    bool handleAccelerator(const MSG* msg) {
        if (msg->message != WM_KEYDOWN && msg->message != WM_SYSKEYDOWN) {
            return false;
        }
        bool ctrl  = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
        bool shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
        bool alt   = (GetKeyState(VK_MENU) & 0x8000) != 0;

        if (alt) {
            return false;
        }

        if (ctrl && !shift) {
            switch (msg->wParam) {
                case 'N': fileNew(); return true;
                case 'O': fileOpen(); return true;
                case 'S': fileSave(false); return true;
                case 'Q': SendMessageA(hMainWnd_, WM_CLOSE, 0, 0); return true;
                case 'C': editCopy(); return true;
                case 'X': editCut(); return true;
                case 'V': editPaste(); return true;
                case 'A': editSelectAll(); return true;
                case 'Z': editUndo(); return true;
                case 'Y': editRedo(); return true;
                case 'G': openGoToDialog(); return true;
                case 'F': openFindDialog(); return true;
                case 'R': openReplaceDialog(); return true;
            }
        }

        return false;
    }

    LRESULT handleCommand(WPARAM wParam, LPARAM lParam) {
        WORD id   = LOWORD(wParam);
        WORD code = HIWORD(wParam);

        if (reinterpret_cast<HWND>(lParam) == hEditWnd_ && code == EN_CHANGE) {
            if (!suppressChange_) {
                dirty_ = true;
                pushUndoSnapshot();
                updateTitle();
            }
            return 0;
        }

        switch (id) {
            case IDM_FILE_NEW:       fileNew(); break;
            case IDM_FILE_OPEN:      fileOpen(); break;
            case IDM_FILE_SAVE:      fileSave(false); break;
            case IDM_FILE_SAVEAS:    fileSave(true); break;
            case IDM_FILE_EXIT:      SendMessageA(hMainWnd_, WM_CLOSE, 0, 0); break;

            case IDM_EDIT_UNDO:      editUndo(); break;
            case IDM_EDIT_REDO:      editRedo(); break;
            case IDM_EDIT_CUT:       editCut(); break;
            case IDM_EDIT_COPY:      editCopy(); break;
            case IDM_EDIT_PASTE:     editPaste(); break;
            case IDM_EDIT_SELECTALL: editSelectAll(); break;
            case IDM_EDIT_INDENT:    editIndent(); break;
            case IDM_EDIT_UNINDENT:  editUnindent(); break;
            case IDM_EDIT_GOTO:      openGoToDialog(); break;
            case IDM_EDIT_FIND:      openFindDialog(); break;
            case IDM_EDIT_REPLACE:   openReplaceDialog(); break;
        }
        return 0;
    }

    std::string getEditorText() const {
        int len = GetWindowTextLengthA(hEditWnd_);
        if (len <= 0) {
            return std::string();
        }
        std::string buf(static_cast<size_t>(len), '\0');
        GetWindowTextA(hEditWnd_, &buf[0], len + 1);
        return buf;
    }

    void setEditorText(const std::string& text, bool keepUndoReset = false) {
        suppressChange_ = true;
        SetWindowTextA(hEditWnd_, text.c_str());
        DWORD tabStop = 16;
        SendMessageA(hEditWnd_, EM_SETTABSTOPS, 1, reinterpret_cast<LPARAM>(&tabStop));
        suppressChange_ = false;
        if (keepUndoReset) {
            undoStack_.clear();
            undoIndex_ = 0;
            pushUndoSnapshot();
        }
    }

    void getSelection(DWORD& start, DWORD& end) const {
        SendMessageA(hEditWnd_, EM_GETSEL, reinterpret_cast<WPARAM>(&start), reinterpret_cast<LPARAM>(&end));
    }

    void setSelection(DWORD start, DWORD end) {
        SendMessageA(hEditWnd_, EM_SETSEL, static_cast<WPARAM>(start), static_cast<WPARAM>(end));
        SendMessageA(hEditWnd_, EM_SCROLLCARET, 0, 0);
    }

    void pushUndoSnapshot() {
        EditSnapshot snap;
        snap.text = getEditorText();
        getSelection(snap.selStart, snap.selEnd);

        if (!undoStack_.empty() && undoIndex_ < undoStack_.size()) {
            if (undoStack_[undoIndex_ - 1].text == snap.text) {
                return;
            }
            undoStack_.erase(undoStack_.begin() + static_cast<std::ptrdiff_t>(undoIndex_), undoStack_.end());
        }
        undoStack_.push_back(snap);
        undoIndex_ = undoStack_.size();
    }

    void editUndo() {
        if (undoIndex_ <= 1) {
            return;
        }
        --undoIndex_;
        const EditSnapshot& snap = undoStack_[undoIndex_ - 1];
        suppressChange_ = true;
        SetWindowTextA(hEditWnd_, snap.text.c_str());
        SendMessageA(hEditWnd_, EM_SETSEL, snap.selStart, snap.selEnd);
        SendMessageA(hEditWnd_, EM_SCROLLCARET, 0, 0);
        suppressChange_ = false;
        dirty_ = (undoIndex_ != 1) || !filePath_.empty();
        updateTitle();
    }

    void editRedo() {
        if (undoIndex_ >= undoStack_.size()) {
            return;
        }
        ++undoIndex_;
        const EditSnapshot& snap = undoStack_[undoIndex_ - 1];
        suppressChange_ = true;
        SetWindowTextA(hEditWnd_, snap.text.c_str());
        SendMessageA(hEditWnd_, EM_SETSEL, snap.selStart, snap.selEnd);
        SendMessageA(hEditWnd_, EM_SCROLLCARET, 0, 0);
        suppressChange_ = false;
        dirty_ = true;
        updateTitle();
    }

    void editCut() {
        SendMessageA(hEditWnd_, WM_CUT, 0, 0);
    }

    void editCopy() {
        SendMessageA(hEditWnd_, WM_COPY, 0, 0);
    }

    void editPaste() {
        SendMessageA(hEditWnd_, WM_PASTE, 0, 0);
    }

    void editSelectAll() {
        int len = GetWindowTextLengthA(hEditWnd_);
        setSelection(0, static_cast<DWORD>(len));
    }

    void editIndent() {
        std::string text = getEditorText();
        DWORD selStart = 0, selEnd = 0;
        getSelection(selStart, selEnd);

        if (selStart == selEnd) {
            const char* indent = "\t";
            suppressChange_ = true;
            SendMessageA(hEditWnd_, EM_REPLACESEL, TRUE, reinterpret_cast<LPARAM>(indent));
            suppressChange_ = false;
            dirty_ = true;
            pushUndoSnapshot();
            updateTitle();
            return;
        }

        size_t lineStart = text.rfind('\n', selStart > 0 ? selStart - 1 : 0);
        lineStart = (lineStart == std::string::npos) ? 0 : lineStart + 1;

        size_t lineEnd = text.find('\n', selEnd);
        lineEnd = (lineEnd == std::string::npos) ? text.size() : lineEnd;

        std::string before = text.substr(0, lineStart);
        std::string block  = text.substr(lineStart, lineEnd - lineStart);
        std::string after  = text.substr(lineEnd);

        std::string indented;
        indented.reserve(block.size() + 16);
        indented.push_back('\t');
        for (size_t i = 0; i < block.size(); ++i) {
            indented.push_back(block[i]);
            if (block[i] == '\n' && i + 1 < block.size()) {
                indented.push_back('\t');
            }
        }

        setEditorText(before + indented + after, false);
        dirty_ = true;
        pushUndoSnapshot();
        updateTitle();
        setSelection(static_cast<DWORD>(lineStart), static_cast<DWORD>(lineStart + indented.size()));
    }

    void editUnindent() {
        std::string text = getEditorText();
        DWORD selStart = 0, selEnd = 0;
        getSelection(selStart, selEnd);

        size_t lineStart = text.rfind('\n', selStart > 0 ? selStart - 1 : 0);
        lineStart = (lineStart == std::string::npos) ? 0 : lineStart + 1;

        size_t lineEnd = text.find('\n', selEnd);
        lineEnd = (lineEnd == std::string::npos) ? text.size() : lineEnd;

        std::string before = text.substr(0, lineStart);
        std::string block  = text.substr(lineStart, lineEnd - lineStart);
        std::string after  = text.substr(lineEnd);

        auto stripLeadingIndent = [](const std::string& line) {
            if (!line.empty() && line[0] == '\t') {
                return line.substr(1);
            }
            return line;
        };

        std::string unindented;
        size_t removedFirst = 0;
        size_t removedTotal = 0;
        size_t pos = 0;
        size_t lineIdx = 0;
        while (pos <= block.size()) {
            size_t nl = block.find('\n', pos);
            std::string line = (nl == std::string::npos) ? block.substr(pos) : block.substr(pos, nl - pos);

            size_t removed = (!line.empty() && line[0] == '\t') ? 1 : 0;
            if (lineIdx == 0) {
                removedFirst = removed;
            }
            removedTotal += removed;

            unindented += stripLeadingIndent(line);
            if (nl == std::string::npos) {
                break;
            }
            unindented.push_back('\n');
            pos = nl + 1;
            ++lineIdx;
        }

        setEditorText(before + unindented + after, false);
        dirty_ = true;
        pushUndoSnapshot();
        updateTitle();
        if (selStart == selEnd) {
            size_t adj = (selStart > lineStart) ? std::min<size_t>(removedFirst, selStart - lineStart) : 0;
            DWORD nextPos = static_cast<DWORD>(selStart - adj);
            setSelection(nextPos, nextPos);
        } else {
            size_t adjStart = (selStart > lineStart) ? std::min<size_t>(removedFirst, selStart - lineStart) : 0;
            size_t newStart = selStart - adjStart;
            size_t newEnd = (selEnd >= lineStart + removedTotal) ? (selEnd - removedTotal) : lineStart;
            if (newEnd < newStart) {
                newEnd = newStart;
            }
            setSelection(static_cast<DWORD>(newStart), static_cast<DWORD>(newEnd));
        }
    }

    static bool isIndentChar(char c) {
        return c == '\t' || c == ' ';
    }

    static size_t prevNonSpace(const std::string& text, size_t pos, size_t minPos) {
        while (pos > minPos && isIndentChar(text[pos - 1])) {
            --pos;
        }
        return pos;
    }

    static size_t nextNonSpace(const std::string& text, size_t pos, size_t maxPos) {
        while (pos < maxPos && isIndentChar(text[pos])) {
            ++pos;
        }
        return pos;
    }

    void editAutoIndent() {
        std::string text = getEditorText();
        DWORD selStart = 0, selEnd = 0;
        getSelection(selStart, selEnd);

        size_t start = static_cast<size_t>(selStart < selEnd ? selStart : selEnd);
        size_t end   = static_cast<size_t>(selStart > selEnd ? selStart : selEnd);
        if (start > text.size()) start = text.size();
        if (end   > text.size()) end   = text.size();

        size_t lineStart = text.rfind('\n', start > 0 ? start - 1 : 0);
        lineStart = (lineStart == std::string::npos) ? 0 : lineStart + 1;

        size_t lineEnd = text.find('\n', end);
        if (lineEnd == std::string::npos) {
            lineEnd = text.size();
        }

        size_t indentEnd = lineStart;
        while (indentEnd < lineEnd && isIndentChar(text[indentEnd])) {
            ++indentEnd;
        }
        std::string baseIndent = text.substr(lineStart, indentEnd - lineStart);

        // Trim trailing '\r' before newline if present for content inspection.
        size_t contentEnd = lineEnd;
        if (contentEnd > lineStart && text[contentEnd - 1] == '\r') {
            --contentEnd;
        }

        size_t beforeTrim = prevNonSpace(text, start, lineStart);
        size_t afterTrim  = nextNonSpace(text, end, contentEnd);

        bool lineBeforeCaretIsBlank = (beforeTrim == lineStart);
        bool opensBrace = (beforeTrim > lineStart && text[beforeTrim - 1] == '{');
        bool closesBraceAfter = (afterTrim < contentEnd && text[afterTrim] == '}');

        std::string nextIndent = baseIndent;
        if (lineBeforeCaretIsBlank && start >= contentEnd) {
            nextIndent.clear();
        }
        if (opensBrace) {
            nextIndent.push_back('\t');
        }

        // If splitting "{ ... }" with caret between '{' and '}', place closing '}' on its own line.
        if (opensBrace && closesBraceAfter) {
            std::string insertion = "\r\n" + nextIndent + "\r\n" + baseIndent;
            size_t caretOffset = 2 + nextIndent.size(); // after "\r\n" + nextIndent

            std::string nextText = text.substr(0, start) + insertion + text.substr(end);
            setEditorText(nextText, false);
            dirty_ = true;
            pushUndoSnapshot();
            updateTitle();
            DWORD caretPos = static_cast<DWORD>(start + caretOffset);
            setSelection(caretPos, caretPos);
            return;
        }

        std::string insertion = "\r\n" + nextIndent;
        std::string nextText = text.substr(0, start) + insertion + text.substr(end);
        setEditorText(nextText, false);
        dirty_ = true;
        pushUndoSnapshot();
        updateTitle();
        DWORD caretPos = static_cast<DWORD>(start + insertion.size());
        setSelection(caretPos, caretPos);
    }

    bool confirmDiscardChanges() {
        if (!dirty_) {
            return true;
        }
        int res = MessageBoxA(
            hMainWnd_,
            "Do you want to save changes to the current file?",
            kAppTitle,
            MB_YESNOCANCEL | MB_ICONQUESTION
        );
        if (res == IDCANCEL) {
            return false;
        }
        if (res == IDYES) {
            return fileSave(false);
        }
        return true;
    }

    void fileNew() {
        if (!confirmDiscardChanges()) {
            return;
        }
        filePath_.clear();
        dirty_ = false;
        setEditorText("", true);
        updateTitle();
    }

    static std::string extractFirstArg(const std::string& raw) {
        size_t i = 0;
        while (i < raw.size() && (raw[i] == ' ' || raw[i] == '\t')) {
            ++i;
        }
        if (i >= raw.size()) {
            return std::string();
        }
        if (raw[i] == '"') {
            ++i;
            size_t end = raw.find('"', i);
            if (end == std::string::npos) {
                return raw.substr(i);
            }
            return raw.substr(i, end - i);
        }
        size_t end = i;
        while (end < raw.size() && raw[end] != ' ' && raw[end] != '\t') {
            ++end;
        }
        return raw.substr(i, end - i);
    }

    void openFileFromCommandLine() {
        std::string target = extractFirstArg(cmdLine_);
        if (target.empty()) {
            return;
        }
        std::ifstream ifs(target.c_str(), std::ios::binary);
        if (!ifs) {
            std::string msg = "Failed to open file from command line:\n" + target;
            MessageBoxA(hMainWnd_, msg.c_str(), kAppTitle, MB_ICONWARNING);
            return;
        }
        std::string raw((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
        filePath_ = target;
        dirty_ = false;
        setEditorText(normalizeToCrlf(raw), true);
    }

    void fileOpen() {
        if (!confirmDiscardChanges()) {
            return;
        }
        char path[MAX_PATH] = {0};
        OPENFILENAMEA ofn;
        ZeroMemory(&ofn, sizeof(ofn));
        ofn.lStructSize  = sizeof(ofn);
        ofn.hwndOwner    = hMainWnd_;
        ofn.lpstrFilter  = "Text Files (*.txt)\0*.txt\0All Files (*.*)\0*.*\0";
        ofn.lpstrFile    = path;
        ofn.nMaxFile     = MAX_PATH;
        ofn.Flags        = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST;

        if (!GetOpenFileNameA(&ofn)) {
            return;
        }

        std::ifstream ifs(path, std::ios::binary);
        if (!ifs) {
            MessageBoxA(hMainWnd_, "Failed to open file.", kAppTitle, MB_ICONERROR);
            return;
        }
        std::string raw((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
        filePath_ = path;
        dirty_ = false;
        setEditorText(normalizeToCrlf(raw), true);
        updateTitle();
    }

    bool fileSave(bool saveAs) {
        std::string target = filePath_;
        if (saveAs || target.empty()) {
            char path[MAX_PATH] = {0};
            if (!target.empty() && target.size() < MAX_PATH) {
                std::copy(target.begin(), target.end(), path);
            }
            OPENFILENAMEA ofn;
            ZeroMemory(&ofn, sizeof(ofn));
            ofn.lStructSize  = sizeof(ofn);
            ofn.hwndOwner    = hMainWnd_;
            ofn.lpstrFilter  = "Text Files (*.txt)\0*.txt\0All Files (*.*)\0*.*\0";
            ofn.lpstrFile    = path;
            ofn.nMaxFile     = MAX_PATH;
            ofn.lpstrDefExt  = "txt";
            ofn.Flags        = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST;

            if (!GetSaveFileNameA(&ofn)) {
                return false;
            }
            target = path;
        }

        std::string text = normalizeToCrlf(getEditorText());
        std::ofstream ofs(target.c_str(), std::ios::binary);
        if (!ofs) {
            MessageBoxA(hMainWnd_, "Failed to save file.", kAppTitle, MB_ICONERROR);
            return false;
        }
        ofs.write(text.data(), static_cast<std::streamsize>(text.size()));
        filePath_ = target;
        dirty_ = false;
        updateTitle();
        return true;
    }

    void updateTitle() {
        std::string name = "Untitled";
        if (!filePath_.empty()) {
            size_t slash = filePath_.find_last_of("\\/");
            name = (slash == std::string::npos) ? filePath_ : filePath_.substr(slash + 1);
        }
        std::string title = name;
        if (dirty_) {
            title += "*";
        }
        title += " - ";
        title += kAppTitle;
        SetWindowTextA(hMainWnd_, title.c_str());
    }

    void openGoToDialog() {
        DialogBoxParamA(
            hInstance_,
            MAKEINTRESOURCEA(IDD_GOTO),
            hMainWnd_,
            EditorApp::goToDlgProc,
            reinterpret_cast<LPARAM>(this)
        );
    }

    static INT_PTR CALLBACK goToDlgProc(HWND hDlg, UINT msg, WPARAM wParam, LPARAM lParam) {
        EditorApp* self = reinterpret_cast<EditorApp*>(GetWindowLongPtrA(hDlg, GWLP_USERDATA));
        if (msg == WM_INITDIALOG) {
            self = reinterpret_cast<EditorApp*>(lParam);
            SetWindowLongPtrA(hDlg, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
            DWORD line = static_cast<DWORD>(SendMessageA(self->hEditWnd_, EM_LINEFROMCHAR, static_cast<WPARAM>(-1), 0)) + 1;
            SetDlgItemInt(hDlg, IDC_GOTO_EDIT, line, FALSE);
            return TRUE;
        }
        if (msg == WM_COMMAND) {
            WORD id = LOWORD(wParam);
            if (id == IDOK && self) {
                BOOL ok = FALSE;
                UINT lineNum = GetDlgItemInt(hDlg, IDC_GOTO_EDIT, &ok, FALSE);
                if (ok && lineNum > 0) {
                    int idx = static_cast<int>(SendMessageA(self->hEditWnd_, EM_LINEINDEX, static_cast<WPARAM>(lineNum - 1), 0));
                    if (idx >= 0) {
                        self->setSelection(static_cast<DWORD>(idx), static_cast<DWORD>(idx));
                    }
                }
                EndDialog(hDlg, IDOK);
                return TRUE;
            }
            if (id == IDCANCEL) {
                EndDialog(hDlg, IDCANCEL);
                return TRUE;
            }
        }
        return FALSE;
    }

    void openFindDialog() {
        if (hFindDlg_) {
            SetFocus(hFindDlg_);
            return;
        }
        hFindDlg_ = CreateDialogParamA(
            hInstance_,
            MAKEINTRESOURCEA(IDD_FIND),
            hMainWnd_,
            EditorApp::findDlgProc,
            reinterpret_cast<LPARAM>(this)
        );
        if (hFindDlg_) {
            ShowWindow(hFindDlg_, SW_SHOW);
        }
    }

    static INT_PTR CALLBACK findDlgProc(HWND hDlg, UINT msg, WPARAM wParam, LPARAM lParam) {
        EditorApp* self = reinterpret_cast<EditorApp*>(GetWindowLongPtrA(hDlg, GWLP_USERDATA));
        if (msg == WM_INITDIALOG) {
            self = reinterpret_cast<EditorApp*>(lParam);
            SetWindowLongPtrA(hDlg, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
            SetDlgItemTextA(hDlg, IDC_FIND_EDIT, self->lastFind_.c_str());
            return TRUE;
        }
        if (msg == WM_COMMAND && self) {
            WORD id = LOWORD(wParam);
            char buf[512] = {0};
            GetDlgItemTextA(hDlg, IDC_FIND_EDIT, buf, sizeof(buf));
            self->lastFind_ = buf;

            if (id == IDC_FIND_NEXT) {
                self->findNext(self->lastFind_);
                return TRUE;
            }
            if (id == IDC_FIND_PREV) {
                self->findPrev(self->lastFind_);
                return TRUE;
            }
            if (id == IDCANCEL) {
                DestroyWindow(hDlg);
                self->hFindDlg_ = NULL;
                return TRUE;
            }
        }
        if (msg == WM_CLOSE) {
            DestroyWindow(hDlg);
            if (self) self->hFindDlg_ = NULL;
            return TRUE;
        }
        return FALSE;
    }

    void openReplaceDialog() {
        if (hReplaceDlg_) {
            SetFocus(hReplaceDlg_);
            return;
        }
        hReplaceDlg_ = CreateDialogParamA(
            hInstance_,
            MAKEINTRESOURCEA(IDD_REPLACE),
            hMainWnd_,
            EditorApp::replaceDlgProc,
            reinterpret_cast<LPARAM>(this)
        );
        if (hReplaceDlg_) {
            ShowWindow(hReplaceDlg_, SW_SHOW);
        }
    }

    static INT_PTR CALLBACK replaceDlgProc(HWND hDlg, UINT msg, WPARAM wParam, LPARAM lParam) {
        EditorApp* self = reinterpret_cast<EditorApp*>(GetWindowLongPtrA(hDlg, GWLP_USERDATA));
        if (msg == WM_INITDIALOG) {
            self = reinterpret_cast<EditorApp*>(lParam);
            SetWindowLongPtrA(hDlg, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
            SetDlgItemTextA(hDlg, IDC_REPLACE_FIND, self->lastFind_.c_str());
            SetDlgItemTextA(hDlg, IDC_REPLACE_WITH, self->lastReplace_.c_str());
            return TRUE;
        }
        if (msg == WM_COMMAND && self) {
            WORD id = LOWORD(wParam);
            char findBuf[512] = {0};
            char repBuf[512]  = {0};
            GetDlgItemTextA(hDlg, IDC_REPLACE_FIND, findBuf, sizeof(findBuf));
            GetDlgItemTextA(hDlg, IDC_REPLACE_WITH, repBuf, sizeof(repBuf));
            self->lastFind_ = findBuf;
            self->lastReplace_ = repBuf;

            if (id == IDC_REPLACE_NEXT) {
                self->searchDir_ = 1;
                self->findNext(self->lastFind_);
                return TRUE;
            }
            if (id == IDC_REPLACE_PREV) {
                self->searchDir_ = -1;
                self->findPrev(self->lastFind_);
                return TRUE;
            }
            if (id == IDC_REPLACE_ONE) {
                self->replaceCurrent(self->lastFind_, self->lastReplace_);
                return TRUE;
            }
            if (id == IDC_REPLACE_ALL) {
                self->replaceAll(self->lastFind_, self->lastReplace_);
                return TRUE;
            }
            if (id == IDCANCEL) {
                DestroyWindow(hDlg);
                self->hReplaceDlg_ = NULL;
                return TRUE;
            }
        }
        if (msg == WM_CLOSE) {
            DestroyWindow(hDlg);
            if (self) self->hReplaceDlg_ = NULL;
            return TRUE;
        }
        return FALSE;
    }

    bool findNext(const std::string& needle) {
        if (needle.empty()) {
            return false;
        }
        std::string hay = toLowerAscii(getEditorText());
        std::string ndl = toLowerAscii(needle);
        DWORD selStart = 0, selEnd = 0;
        getSelection(selStart, selEnd);

        size_t pos = hay.find(ndl, static_cast<size_t>(selEnd));
        if (pos == std::string::npos) {
            pos = hay.find(ndl, 0);
        }
        if (pos == std::string::npos) {
            MessageBoxA(hMainWnd_, "Text not found.", kAppTitle, MB_ICONINFORMATION);
            return false;
        }
        setSelection(static_cast<DWORD>(pos), static_cast<DWORD>(pos + needle.size()));
        return true;
    }

    bool findPrev(const std::string& needle) {
        if (needle.empty()) {
            return false;
        }
        std::string hay = toLowerAscii(getEditorText());
        std::string ndl = toLowerAscii(needle);
        DWORD selStart = 0, selEnd = 0;
        getSelection(selStart, selEnd);

        size_t searchEnd = (selStart > 0) ? static_cast<size_t>(selStart - 1) : 0;
        size_t pos = hay.rfind(ndl, searchEnd);
        if (pos == std::string::npos) {
            pos = hay.rfind(ndl);
        }
        if (pos == std::string::npos) {
            MessageBoxA(hMainWnd_, "Text not found.", kAppTitle, MB_ICONINFORMATION);
            return false;
        }
        setSelection(static_cast<DWORD>(pos), static_cast<DWORD>(pos + needle.size()));
        return true;
    }

    void replaceCurrent(const std::string& needle, const std::string& replacement) {
        if (needle.empty()) {
            return;
        }
        std::string text = getEditorText();
        DWORD selStart = 0, selEnd = 0;
        getSelection(selStart, selEnd);

        std::string selected = (selEnd >= selStart) ? text.substr(selStart, selEnd - selStart) : std::string();
        if (toLowerAscii(selected) == toLowerAscii(needle)) {
            std::string repCrlf = normalizeToCrlf(replacement);
            std::string nextText = text.substr(0, selStart) + repCrlf + text.substr(selEnd);
            setEditorText(nextText, false);
            dirty_ = true;
            pushUndoSnapshot();
            updateTitle();
            setSelection(selStart, static_cast<DWORD>(selStart + repCrlf.size()));
        }
        if (searchDir_ < 0) {
            findPrev(needle);
        } else {
            findNext(needle);
        }
    }

    void replaceAll(const std::string& needle, const std::string& replacement) {
        if (needle.empty()) {
            return;
        }
        std::string text = getEditorText();
        std::string hayLower = toLowerAscii(text);
        std::string ndlLower = toLowerAscii(needle);
        std::string repCrlf  = normalizeToCrlf(replacement);

        std::string out;
        size_t pos = 0;
        size_t count = 0;
        while (true) {
            size_t found = hayLower.find(ndlLower, pos);
            if (found == std::string::npos) {
                out.append(text, pos, text.size() - pos);
                break;
            }
            out.append(text, pos, found - pos);
            out.append(repCrlf);
            pos = found + needle.size();
            ++count;
        }

        if (count > 0) {
            setEditorText(out, false);
            dirty_ = true;
            pushUndoSnapshot();
            updateTitle();
        }
        char msg[128];
        wsprintfA(msg, "Replaced %u occurrence(s).", static_cast<unsigned int>(count));
        MessageBoxA(hMainWnd_, msg, kAppTitle, MB_ICONINFORMATION);
    }
};

int WINAPI WinMain(HINSTANCE hInstance, HINSTANCE, LPSTR lpCmdLine, int nCmdShow) {
    EditorApp app(lpCmdLine ? lpCmdLine : "");
    return app.run(hInstance, nCmdShow);
}
