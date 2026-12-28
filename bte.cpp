#define _WIN32_WINNT 0x0501
#include <windows.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

struct EditSnapshot {
    std::vector<std::string> lines;
    size_t cursorRow;
    size_t cursorCol;
    bool dirty;
};

class HistoryStack {
private:
    std::vector<EditSnapshot> undoStack;
    std::vector<EditSnapshot> redoStack;
    size_t maxDepth;

public:
    explicit HistoryStack(size_t maxItems = 200) : maxDepth(maxItems) {}

    void clear() {
        undoStack.clear();
        redoStack.clear();
    }

    bool canUndo() const { return !undoStack.empty(); }
    bool canRedo() const { return !redoStack.empty(); }

    void pushUndo(const EditSnapshot& snap) {
        if (undoStack.size() >= maxDepth) {
            undoStack.erase(undoStack.begin());
        }
        undoStack.push_back(snap);
        redoStack.clear();
    }

    bool undo(const EditSnapshot& current, EditSnapshot& out) {
        if (undoStack.empty()) return false;
        if (redoStack.size() >= maxDepth) {
            redoStack.erase(redoStack.begin());
        }
        redoStack.push_back(current);
        out = undoStack.back();
        undoStack.pop_back();
        return true;
    }

    bool redo(const EditSnapshot& current, EditSnapshot& out) {
        if (redoStack.empty()) return false;
        if (undoStack.size() >= maxDepth) {
            undoStack.erase(undoStack.begin());
        }
        undoStack.push_back(current);
        out = redoStack.back();
        redoStack.pop_back();
        return true;
    }
};

class Buffer {
private:
    std::vector<std::string> lines;
    std::string filename;
    bool dirty;
    HistoryStack history;

    EditSnapshot capture(size_t row, size_t col) const {
        EditSnapshot snap;
        snap.lines = lines;
        snap.cursorRow = row;
        snap.cursorCol = col;
        snap.dirty = dirty;
        return snap;
    }

    void applySnapshot(const EditSnapshot& snap, size_t& row, size_t& col) {
        lines = snap.lines;
        if (lines.empty()) {
            lines.push_back("");
        }
        dirty = snap.dirty;
        row = snap.cursorRow;
        if (row >= lines.size()) row = lines.size() - 1;
        col = snap.cursorCol;
        if (col > lines[row].size()) col = lines[row].size();
    }

public:
    Buffer() : dirty(false), history(200) {
        lines.push_back("");
    }

    const std::string& getFilename() const { return filename; }
    void setFilename(const std::string& name) { filename = name; }
    bool isDirty() const { return dirty; }
    size_t lineCount() const { return lines.size(); }

    const std::string& getLine(size_t row) const {
        return lines[row];
    }

    bool canUndo() const { return history.canUndo(); }
    bool canRedo() const { return history.canRedo(); }

    bool undo(size_t& row, size_t& col) {
        EditSnapshot current = capture(row, col);
        EditSnapshot prev;
        if (!history.undo(current, prev)) return false;
        applySnapshot(prev, row, col);
        return true;
    }

    bool redo(size_t& row, size_t& col) {
        EditSnapshot current = capture(row, col);
        EditSnapshot next;
        if (!history.redo(current, next)) return false;
        applySnapshot(next, row, col);
        return true;
    }

    void clearNew() {
        lines.clear();
        lines.push_back("");
        filename.clear();
        dirty = false;
        history.clear();
    }

    bool loadFromFile(const std::string& path) {
        filename = path;
        FILE* fp = std::fopen(path.c_str(), "rb");
        if (!fp) {
            lines.clear();
            lines.push_back("");
            dirty = false;
            history.clear();
            return false;
        }

        lines.clear();
        std::string current;
        int ch;
        while ((ch = std::fgetc(fp)) != EOF) {
            if (ch == '\r') {
                continue;
            }
            if (ch == '\n') {
                lines.push_back(current);
                current.clear();
            } else {
                current.push_back(static_cast<char>(ch));
            }
        }
        lines.push_back(current);
        std::fclose(fp);
        dirty = false;
        history.clear();
        return true;
    }

    bool saveToFile(const std::string& path) {
        std::string target = path.empty() ? filename : path;
        if (target.empty()) {
            return false;
        }
        FILE* fp = std::fopen(target.c_str(), "wb");
        if (!fp) {
            return false;
        }
        for (size_t i = 0; i < lines.size(); ++i) {
            std::fwrite(lines[i].data(), 1, lines[i].size(), fp);
            if (i + 1 < lines.size()) {
                std::fwrite("\r\n", 1, 2, fp);
            }
        }
        std::fclose(fp);
        filename = target;
        dirty = false;
        return true;
    }

    void insertChar(size_t row, size_t col, char ch) {
        if (row >= lines.size()) return;
        history.pushUndo(capture(row, col));
        if (col > lines[row].size()) col = lines[row].size();
        lines[row].insert(lines[row].begin() + col, ch);
        dirty = true;
    }

    void backspace(size_t& row, size_t& col) {
        if (row >= lines.size()) return;
        if (col > 0) {
            history.pushUndo(capture(row, col));
            lines[row].erase(col - 1, 1);
            col--;
            dirty = true;
        } else if (row > 0) {
            history.pushUndo(capture(row, col));
            size_t prevLen = lines[row - 1].size();
            lines[row - 1] += lines[row];
            lines.erase(lines.begin() + row);
            row--;
            col = prevLen;
            dirty = true;
        }
    }

    void deleteChar(size_t row, size_t col) {
        if (row >= lines.size()) return;
        if (col < lines[row].size()) {
            history.pushUndo(capture(row, col));
            lines[row].erase(col, 1);
            dirty = true;
        } else if (row + 1 < lines.size()) {
            history.pushUndo(capture(row, col));
            lines[row] += lines[row + 1];
            lines.erase(lines.begin() + row + 1);
            dirty = true;
        }
    }

    void insertNewline(size_t& row, size_t& col) {
        if (row >= lines.size()) return;
        history.pushUndo(capture(row, col));
        if (col > lines[row].size()) col = lines[row].size();
        std::string tail = lines[row].substr(col);
        lines[row].erase(col);
        lines.insert(lines.begin() + row + 1, tail);
        row++;
        col = 0;
        dirty = true;
    }

    void deleteLine(size_t& row, size_t& col) {
        if (row >= lines.size()) return;
        history.pushUndo(capture(row, col));
        if (lines.size() == 1) {
            lines[0].clear();
            col = 0;
        } else {
            lines.erase(lines.begin() + row);
            if (row >= lines.size()) {
                row = lines.size() - 1;
            }
            col = 0;
        }
        dirty = true;
    }

    void insertLineBelow(size_t& row, size_t& col, const std::string& text) {
        if (row >= lines.size()) return;
        history.pushUndo(capture(row, col));
        lines.insert(lines.begin() + row + 1, text);
        row++;
        col = 0;
        dirty = true;
    }

    void indentLines(size_t startRow, size_t endRow, size_t& cursorRow, size_t& cursorCol, int spaces = 4) {
        if (lines.empty() || spaces <= 0) return;
        if (startRow >= lines.size()) startRow = lines.size() - 1;
        if (endRow >= lines.size()) endRow = lines.size() - 1;
        if (startRow > endRow) std::swap(startRow, endRow);
        history.pushUndo(capture(cursorRow, cursorCol));
        std::string pad(static_cast<size_t>(spaces), ' ');
        for (size_t r = startRow; r <= endRow; ++r) {
            lines[r].insert(0, pad);
        }
        cursorCol += static_cast<size_t>(spaces);
        dirty = true;
    }

    size_t unindentLines(size_t startRow, size_t endRow, size_t& cursorRow, size_t& cursorCol, int spaces = 4) {
        if (lines.empty() || spaces <= 0) return 0;
        if (startRow >= lines.size()) startRow = lines.size() - 1;
        if (endRow >= lines.size()) endRow = lines.size() - 1;
        if (startRow > endRow) std::swap(startRow, endRow);
        history.pushUndo(capture(cursorRow, cursorCol));
        size_t changed = 0;
        for (size_t r = startRow; r <= endRow; ++r) {
            int rem = 0;
            while (rem < spaces && !lines[r].empty() && lines[r][0] == ' ') {
                lines[r].erase(0, 1);
                rem++;
            }
            if (rem == 0 && !lines[r].empty() && lines[r][0] == '\t') {
                lines[r].erase(0, 1);
                rem = 1;
            }
            if (rem > 0) {
                changed++;
                if (r == cursorRow) {
                    cursorCol = (cursorCol >= static_cast<size_t>(rem)) ? (cursorCol - static_cast<size_t>(rem)) : 0;
                }
            }
        }
        if (cursorCol > lines[cursorRow].size()) cursorCol = lines[cursorRow].size();
        if (changed > 0) dirty = true;
        return changed;
    }

    std::string getRangeText(size_t r1, size_t c1, size_t r2, size_t c2) const {
        if (lines.empty()) return "";
        if (r1 > r2 || (r1 == r2 && c1 > c2)) {
            std::swap(r1, r2);
            std::swap(c1, c2);
        }
        if (r1 >= lines.size()) return "";
        if (r2 >= lines.size()) { r2 = lines.size() - 1; c2 = lines[r2].size(); }
        if (c1 > lines[r1].size()) c1 = lines[r1].size();
        if (c2 > lines[r2].size()) c2 = lines[r2].size();
        if (r1 == r2) {
            return lines[r1].substr(c1, c2 - c1);
        }
        std::string out = lines[r1].substr(c1);
        for (size_t r = r1 + 1; r < r2; ++r) {
            out += "\n";
            out += lines[r];
        }
        out += "\n";
        out += lines[r2].substr(0, c2);
        return out;
    }

    void deleteRange(size_t r1, size_t c1, size_t r2, size_t c2, size_t& outRow, size_t& outCol) {
        if (lines.empty()) { outRow = 0; outCol = 0; return; }
        if (r1 > r2 || (r1 == r2 && c1 > c2)) {
            std::swap(r1, r2);
            std::swap(c1, c2);
        }
        if (r1 >= lines.size()) return;
        if (r2 >= lines.size()) { r2 = lines.size() - 1; c2 = lines[r2].size(); }
        if (c1 > lines[r1].size()) c1 = lines[r1].size();
        if (c2 > lines[r2].size()) c2 = lines[r2].size();
        history.pushUndo(capture(outRow, outCol));
        if (r1 == r2) {
            lines[r1].erase(c1, c2 - c1);
        } else {
            std::string tail = lines[r2].substr(c2);
            lines[r1].erase(c1);
            lines[r1] += tail;
            lines.erase(lines.begin() + r1 + 1, lines.begin() + r2 + 1);
        }
        outRow = r1;
        outCol = c1;
        dirty = true;
    }

    void insertText(size_t& row, size_t& col, const std::string& text) {
        if (lines.empty()) lines.push_back("");
        if (row >= lines.size()) row = lines.size() - 1;
        if (col > lines[row].size()) col = lines[row].size();
        history.pushUndo(capture(row, col));
        for (size_t i = 0; i < text.size(); ++i) {
            char ch = text[i];
            if (ch == '\r') continue;
            if (ch == '\n') {
                std::string tail = lines[row].substr(col);
                lines[row].erase(col);
                lines.insert(lines.begin() + row + 1, tail);
                row++;
                col = 0;
            } else {
                lines[row].insert(lines[row].begin() + col, ch);
                col++;
            }
        }
        dirty = true;
    }

    bool findNext(const std::string& needle, size_t& row, size_t& col) const {
        if (needle.empty() || lines.empty()) return false;
        for (size_t offset = 0; offset < lines.size(); ++offset) {
            size_t r = (row + offset) % lines.size();
            size_t startCol = (offset == 0) ? col + 1 : 0;
            if (startCol <= lines[r].size()) {
                size_t pos = lines[r].find(needle, startCol);
                if (pos != std::string::npos) {
                    row = r;
                    col = pos;
                    return true;
                }
            }
        }
        return false;
    }

    bool findPrev(const std::string& needle, size_t& row, size_t& col) const {
        if (needle.empty() || lines.empty()) return false;
        size_t n = lines.size();
        for (size_t offset = 0; offset < n; ++offset) {
            size_t r = (row + n - offset) % n;
            size_t searchEnd = std::string::npos;
            if (offset == 0) {
                if (col == 0) continue;
                searchEnd = col - 1;
            }
            size_t pos = lines[r].rfind(needle, searchEnd);
            if (pos != std::string::npos) {
                row = r;
                col = pos;
                return true;
            }
        }
        return false;
    }

    size_t replaceAll(const std::string& needle, const std::string& replacement, size_t& row, size_t& col) {
        if (needle.empty() || lines.empty()) return 0;
        size_t count = 0;
        bool pushed = false;
        for (size_t r = 0; r < lines.size(); ++r) {
            size_t pos = 0;
            while ((pos = lines[r].find(needle, pos)) != std::string::npos) {
                if (!pushed) {
                    history.pushUndo(capture(row, col));
                    pushed = true;
                }
                lines[r].replace(pos, needle.size(), replacement);
                pos += replacement.size();
                count++;
                dirty = true;
            }
        }
        if (row >= lines.size()) row = lines.size() - 1;
        if (col > lines[row].size()) col = lines[row].size();
        return count;
    }

    bool replaceNext(const std::string& needle, const std::string& replacement, size_t& row, size_t& col) {
        if (needle.empty() || lines.empty()) return false;
        size_t r = row;
        size_t c = col;
        if (!findNext(needle, r, c)) {
            r = row;
            c = col;
            size_t n = lines.size();
            bool foundAtCursor = false;
            for (size_t offset = 0; offset < n; ++offset) {
                size_t rr = (row + offset) % n;
                size_t startCol = (offset == 0) ? col : 0;
                if (startCol <= lines[rr].size()) {
                    size_t pos = lines[rr].find(needle, startCol);
                    if (pos != std::string::npos) {
                        r = rr;
                        c = pos;
                        foundAtCursor = true;
                        break;
                    }
                }
            }
            if (!foundAtCursor) return false;
        }
        history.pushUndo(capture(row, col));
        lines[r].replace(c, needle.size(), replacement);
        row = r;
        col = c + replacement.size();
        dirty = true;
        return true;
    }

    bool findAtOrAfter(const std::string& needle, size_t startRow, size_t startCol, size_t& outRow, size_t& outCol) const {
        if (needle.empty() || lines.empty()) return false;
        size_t n = lines.size();
        for (size_t offset = 0; offset < n; ++offset) {
            size_t r = (startRow + offset) % n;
            size_t c0 = (offset == 0) ? startCol : 0;
            if (c0 <= lines[r].size()) {
                size_t pos = lines[r].find(needle, c0);
                if (pos != std::string::npos) {
                    outRow = r;
                    outCol = pos;
                    return true;
                }
            }
        }
        return false;
    }

    bool findInRange(const std::string& needle,
                     size_t r1, size_t c1, size_t r2, size_t c2,
                     size_t startRow, size_t startCol,
                     size_t& outRow, size_t& outCol) const {
        if (needle.empty() || lines.empty()) return false;
        if (r1 > r2 || (r1 == r2 && c1 > c2)) {
            std::swap(r1, r2);
            std::swap(c1, c2);
        }
        if (r1 >= lines.size()) return false;
        if (r2 >= lines.size()) { r2 = lines.size() - 1; c2 = lines[r2].size(); }
        if (c1 > lines[r1].size()) c1 = lines[r1].size();
        if (c2 > lines[r2].size()) c2 = lines[r2].size();

        size_t sr = startRow, sc = startCol;
        if (sr < r1 || (sr == r1 && sc < c1)) {
            sr = r1;
            sc = c1;
        }
        if (sr > r2 || (sr == r2 && sc > c2)) return false;

        for (size_t r = sr; r <= r2; ++r) {
            size_t segStart = (r == r1) ? c1 : 0;
            if (r == sr && sc > segStart) segStart = sc;
            size_t segEnd = (r == r2) ? c2 : lines[r].size();
            if (segStart >= segEnd) continue;
            size_t pos = lines[r].find(needle, segStart);
            if (pos != std::string::npos && pos + needle.size() <= segEnd) {
                outRow = r;
                outCol = pos;
                return true;
            }
        }
        return false;
    }

    bool replaceAt(size_t r, size_t c, const std::string& needle, const std::string& replacement, size_t& outRow, size_t& outCol) {
        if (needle.empty() || r >= lines.size() || c > lines[r].size()) return false;
        if (lines[r].compare(c, needle.size(), needle) != 0) return false;
        history.pushUndo(capture(outRow, outCol));
        lines[r].replace(c, needle.size(), replacement);
        outRow = r;
        outCol = c + replacement.size();
        dirty = true;
        return true;
    }

    size_t replaceRangeAll(const std::string& needle,
                           const std::string& replacement,
                           size_t r1, size_t c1, size_t r2, size_t c2,
                           size_t& row, size_t& col) {
        if (needle.empty() || lines.empty()) return 0;
        if (r1 > r2 || (r1 == r2 && c1 > c2)) {
            std::swap(r1, r2);
            std::swap(c1, c2);
        }
        if (r1 >= lines.size()) return 0;
        if (r2 >= lines.size()) { r2 = lines.size() - 1; c2 = lines[r2].size(); }
        if (c1 > lines[r1].size()) c1 = lines[r1].size();
        if (c2 > lines[r2].size()) c2 = lines[r2].size();

        size_t count = 0;
        bool pushed = false;
        size_t curR = r1;
        size_t curC = c1;
        size_t mr = 0, mc = 0;

        while (findInRange(needle, r1, c1, r2, c2, curR, curC, mr, mc)) {
            if (!pushed) {
                history.pushUndo(capture(row, col));
                pushed = true;
            }
            lines[mr].replace(mc, needle.size(), replacement);
            count++;
            dirty = true;

            if (mr == r2) {
                if (replacement.size() >= needle.size()) {
                    c2 += (replacement.size() - needle.size());
                } else {
                    size_t diff = needle.size() - replacement.size();
                    c2 = (c2 >= diff) ? (c2 - diff) : 0;
                }
            }
            curR = mr;
            curC = mc + replacement.size();
            row = mr;
            col = curC;
        }
        return count;
    }
};

class ConsoleScreen {
private:
    HANDLE hInput;
    HANDLE hOutput;
    CONSOLE_SCREEN_BUFFER_INFO origInfo;
    CONSOLE_CURSOR_INFO origCursorInfo;
    DWORD origMode;
    SHORT width;
    SHORT height;
    std::vector<CHAR_INFO> backBuffer;

public:
    ConsoleScreen()
        : hInput(GetStdHandle(STD_INPUT_HANDLE)),
          hOutput(GetStdHandle(STD_OUTPUT_HANDLE)),
          origMode(0),
          width(80),
          height(25) {
        std::memset(&origInfo, 0, sizeof(origInfo));
        origCursorInfo.dwSize = 20;
        origCursorInfo.bVisible = TRUE;
    }

    bool init() {
        if (hInput == INVALID_HANDLE_VALUE || hOutput == INVALID_HANDLE_VALUE) {
            return false;
        }
        GetConsoleMode(hInput, &origMode);
        GetConsoleScreenBufferInfo(hOutput, &origInfo);
        GetConsoleCursorInfo(hOutput, &origCursorInfo);

        DWORD newMode = origMode;
        newMode &= ~ENABLE_PROCESSED_INPUT;
        newMode &= ~ENABLE_LINE_INPUT;
        newMode &= ~ENABLE_ECHO_INPUT;
        newMode &= ~0x0040; // ENABLE_QUICK_EDIT_MODE
        newMode &= ~0x0020; // ENABLE_INSERT_MODE
        newMode |= 0x0080;  // ENABLE_EXTENDED_FLAGS
        newMode |= ENABLE_WINDOW_INPUT;
        SetConsoleMode(hInput, newMode);

        SetConsoleTitleA("BTE Text Editor");
        refreshSize();
        return true;
    }

    void restore() {
        SetConsoleMode(hInput, origMode);
        SetConsoleTextAttribute(hOutput, origInfo.wAttributes);
        COORD home = { 0, 0 };
        DWORD written = 0;
        DWORD cells = static_cast<DWORD>(origInfo.dwSize.X) * static_cast<DWORD>(origInfo.dwSize.Y);
        FillConsoleOutputCharacterA(hOutput, ' ', cells, home, &written);
        FillConsoleOutputAttribute(hOutput, origInfo.wAttributes, cells, home, &written);
        SetConsoleCursorPosition(hOutput, home);
        CONSOLE_CURSOR_INFO cci = origCursorInfo;
        cci.bVisible = TRUE;
        SetConsoleCursorInfo(hOutput, &cci);
    }

    void refreshSize() {
        CONSOLE_SCREEN_BUFFER_INFO info;
        if (GetConsoleScreenBufferInfo(hOutput, &info)) {
            width = info.srWindow.Right - info.srWindow.Left + 1;
            height = info.srWindow.Bottom - info.srWindow.Top + 1;
            if (width < 24) width = 24;
            if (height < 6) height = 6;
            backBuffer.resize(static_cast<size_t>(width) * static_cast<size_t>(height));
        }
    }

    SHORT getWidth() const { return width; }
    SHORT getHeight() const { return height; }

    void clear(WORD attr) {
        CHAR_INFO cell;
        cell.Char.AsciiChar = ' ';
        cell.Attributes = attr;
        for (size_t i = 0; i < backBuffer.size(); ++i) {
            backBuffer[i] = cell;
        }
    }

    void writeText(SHORT x, SHORT y, const std::string& text, WORD attr) {
        if (y < 0 || y >= height) return;
        for (size_t i = 0; i < text.size(); ++i) {
            SHORT cx = x + static_cast<SHORT>(i);
            if (cx < 0) continue;
            if (cx >= width) break;
            CHAR_INFO& cell = backBuffer[static_cast<size_t>(y) * width + cx];
            cell.Char.AsciiChar = text[i];
            cell.Attributes = attr;
        }
    }

    void fillRow(SHORT y, WORD attr) {
        if (y < 0 || y >= height) return;
        for (SHORT x = 0; x < width; ++x) {
            CHAR_INFO& cell = backBuffer[static_cast<size_t>(y) * width + x];
            cell.Char.AsciiChar = ' ';
            cell.Attributes = attr;
        }
    }

    void fillRect(SHORT x, SHORT y, SHORT w, SHORT h, WORD attr) {
        for (SHORT ry = y; ry < y + h; ++ry) {
            if (ry < 0 || ry >= height) continue;
            for (SHORT rx = x; rx < x + w; ++rx) {
                if (rx < 0 || rx >= width) continue;
                CHAR_INFO& cell = backBuffer[static_cast<size_t>(ry) * width + rx];
                cell.Char.AsciiChar = ' ';
                cell.Attributes = attr;
            }
        }
    }

    void present(SHORT cursorX, SHORT cursorY, bool cursorVisible) {
        COORD bufSize = { width, height };
        COORD bufCoord = { 0, 0 };
        SMALL_RECT writeRegion = { 0, 0, static_cast<SHORT>(width - 1), static_cast<SHORT>(height - 1) };
        WriteConsoleOutputA(hOutput, &backBuffer[0], bufSize, bufCoord, &writeRegion);

        CONSOLE_CURSOR_INFO cci;
        cci.dwSize = 20;
        cci.bVisible = cursorVisible ? TRUE : FALSE;
        SetConsoleCursorInfo(hOutput, &cci);

        if (cursorVisible) {
            if (cursorX < 0) cursorX = 0;
            if (cursorX >= width) cursorX = static_cast<SHORT>(width - 1);
            if (cursorY < 0) cursorY = 0;
            if (cursorY >= height) cursorY = static_cast<SHORT>(height - 1);
            COORD pos = { cursorX, cursorY };
            SetConsoleCursorPosition(hOutput, pos);
        }
    }

    HANDLE getInputHandle() const { return hInput; }
};

struct MenuItem {
    std::string label;
    int actionId;
    char accel;
};

struct MenuDef {
    std::string title;
    SHORT xPos;
    std::vector<MenuItem> items;
};

class Editor {
private:
    enum SearchDirection {
        DIR_DOWN,
        DIR_UP
    };

    enum Mode {
        MODE_EDIT,
        MODE_MENU,
        MODE_PROMPT_OPEN,
        MODE_PROMPT_SAVEAS,
        MODE_PROMPT_FIND,
        MODE_PROMPT_REPLACE_FIND,
        MODE_PROMPT_REPLACE_WITH,
        MODE_PROMPT_REPLACE_ALL_FIND,
        MODE_PROMPT_REPLACE_ALL_WITH,
        MODE_PROMPT_GOTO,
        MODE_CONFIRM_FIND,
        MODE_CONFIRM_REPLACE
    };

    enum ActionId {
        ACT_FILE_NEW = 1,
        ACT_FILE_OPEN,
        ACT_FILE_SAVE,
        ACT_FILE_SAVEAS,
        ACT_FILE_EXIT,
        ACT_EDIT_UNDO,
        ACT_EDIT_REDO,
        ACT_EDIT_CUT,
        ACT_EDIT_COPY,
        ACT_EDIT_PASTE,
        ACT_EDIT_DELETE,
        ACT_EDIT_SELECT_ALL,
        ACT_EDIT_INDENT,
        ACT_EDIT_UNINDENT,
        ACT_SEARCH_GOTO,
        ACT_SEARCH_FIND,
        ACT_SEARCH_NEXT,
        ACT_SEARCH_PREV,
        ACT_SEARCH_REPLACE,
        ACT_SEARCH_REPLACE_ALL
    };

    Buffer buffer;
    ConsoleScreen screen;
    Mode mode;
    size_t cursorRow;
    size_t cursorCol;
    size_t rowOffset;
    size_t colOffset;
    std::string promptText;
    std::string statusMessage;
    std::string lastSearch;
    std::string lastReplace;
    SearchDirection findDirection;
    SearchDirection replaceDirection;
    size_t replaceMatchRow;
    size_t replaceMatchCol;
    size_t replaceCount;
    bool replaceInSelection;
    size_t replaceSelR1;
    size_t replaceSelC1;
    size_t replaceSelR2;
    size_t replaceSelC2;
    bool hasSearchMatch;
    size_t searchMatchRow;
    size_t searchMatchCol;
    size_t searchMatchLen;
    std::string clipboardText;
    bool hasClipboard;
    bool hasSelection;
    size_t selAnchorRow;
    size_t selAnchorCol;
    bool running;

    std::vector<MenuDef> menus;
    int activeMenu;
    int activeItem;
    bool dropdownOpen;
    bool altWasDown;

    void initMenus() {
        menus.clear();

        MenuDef fileMenu;
        fileMenu.title = "File";
        fileMenu.xPos = 1;
        {
            MenuItem it;
            it.label = "[N]ew";        it.actionId = ACT_FILE_NEW;    it.accel = 'N'; fileMenu.items.push_back(it);
            it.label = "[O]pen...";    it.actionId = ACT_FILE_OPEN;   it.accel = 'O'; fileMenu.items.push_back(it);
            it.label = "[S]ave";       it.actionId = ACT_FILE_SAVE;   it.accel = 'S'; fileMenu.items.push_back(it);
            it.label = "Save [A]s..."; it.actionId = ACT_FILE_SAVEAS; it.accel = 'A'; fileMenu.items.push_back(it);
            it.label = "E[x]it";       it.actionId = ACT_FILE_EXIT;   it.accel = 'X'; fileMenu.items.push_back(it);
        }
        menus.push_back(fileMenu);

        MenuDef editMenu;
        editMenu.title = "Edit";
        editMenu.xPos = 9;
        {
            MenuItem it;
            it.label = "[U]ndo";       it.actionId = ACT_EDIT_UNDO;       it.accel = 'U'; editMenu.items.push_back(it);
            it.label = "[R]edo";       it.actionId = ACT_EDIT_REDO;       it.accel = 'R'; editMenu.items.push_back(it);
            it.label = "Cu[t]";        it.actionId = ACT_EDIT_CUT;        it.accel = 'T'; editMenu.items.push_back(it);
            it.label = "[C]opy";       it.actionId = ACT_EDIT_COPY;       it.accel = 'C'; editMenu.items.push_back(it);
            it.label = "[P]aste";      it.actionId = ACT_EDIT_PASTE;      it.accel = 'P'; editMenu.items.push_back(it);
            it.label = "[D]el Line";   it.actionId = ACT_EDIT_DELETE;     it.accel = 'D'; editMenu.items.push_back(it);
            it.label = "Select A[l]l"; it.actionId = ACT_EDIT_SELECT_ALL; it.accel = 'L'; editMenu.items.push_back(it);
            it.label = "[I]ndent";     it.actionId = ACT_EDIT_INDENT;     it.accel = 'I'; editMenu.items.push_back(it);
            it.label = "Unin[d]ent";   it.actionId = ACT_EDIT_UNINDENT;   it.accel = 'D'; editMenu.items.push_back(it);
        }
        menus.push_back(editMenu);

        MenuDef searchMenu;
        searchMenu.title = "Search";
        searchMenu.xPos = 17;
        {
            MenuItem it;
            it.label = "[G]o To Line..."; it.actionId = ACT_SEARCH_GOTO; it.accel = 'G'; searchMenu.items.push_back(it);
            it.label = "[F]ind...";      it.actionId = ACT_SEARCH_FIND; it.accel = 'F'; searchMenu.items.push_back(it);
            it.label = "[R]eplace...";   it.actionId = ACT_SEARCH_REPLACE;     it.accel = 'R'; searchMenu.items.push_back(it);
        }
        menus.push_back(searchMenu);
    }

    void clearSelection() {
        hasSelection = false;
    }

    void setSearchMatch(size_t row, size_t col, size_t len) {
        if (len == 0) {
            hasSearchMatch = false;
            return;
        }
        hasSearchMatch = true;
        searchMatchRow = row;
        searchMatchCol = col;
        searchMatchLen = len;
    }

    void clearSearchMatch() {
        hasSearchMatch = false;
        searchMatchLen = 0;
    }

    bool isCellSearchMatched(size_t row, size_t col) const {
        if (!hasSearchMatch || searchMatchLen == 0) return false;
        if (row != searchMatchRow) return false;
        return col >= searchMatchCol && col < searchMatchCol + searchMatchLen;
    }

    void startSelectionIfNeeded() {
        if (!hasSelection) {
            hasSelection = true;
            selAnchorRow = cursorRow;
            selAnchorCol = cursorCol;
        }
    }

    void getNormalizedSelection(size_t& r1, size_t& c1, size_t& r2, size_t& c2) const {
        r1 = selAnchorRow; c1 = selAnchorCol;
        r2 = cursorRow; c2 = cursorCol;
        if (r1 > r2 || (r1 == r2 && c1 > c2)) {
            std::swap(r1, r2);
            std::swap(c1, c2);
        }
    }

    bool isCellSelected(size_t row, size_t col) const {
        if (!hasSelection) return false;
        size_t r1, c1, r2, c2;
        getNormalizedSelection(r1, c1, r2, c2);
        if (r1 == r2 && c1 == c2) return false;
        if (row < r1 || row > r2) return false;
        if (r1 == r2) return col >= c1 && col < c2;
        if (row == r1) return col >= c1;
        if (row == r2) return col < c2;
        return true;
    }

    void indentSelectionOrLine() {
        size_t r1 = cursorRow, c1 = cursorCol, r2 = cursorRow, c2 = cursorCol;
        bool multi = false;
        if (hasSelection) {
            getNormalizedSelection(r1, c1, r2, c2);
            if (r1 != r2 || c1 != c2) {
                multi = true;
                if (c2 == 0 && r2 > r1) r2--;
            }
        }
        buffer.indentLines(r1, r2, cursorRow, cursorCol, 4);
        if (multi) {
            hasSelection = true;
            selAnchorRow = r1;
            selAnchorCol = 0;
            cursorRow = r2;
            cursorCol = buffer.getLine(r2).size();
            setStatus("Indented selection.");
        } else {
            setStatus("Indented line.");
        }
    }

    void unindentSelectionOrLine() {
        size_t r1 = cursorRow, c1 = cursorCol, r2 = cursorRow, c2 = cursorCol;
        bool multi = false;
        if (hasSelection) {
            getNormalizedSelection(r1, c1, r2, c2);
            if (r1 != r2 || c1 != c2) {
                multi = true;
                if (c2 == 0 && r2 > r1) r2--;
            }
        }
        size_t changed = buffer.unindentLines(r1, r2, cursorRow, cursorCol, 4);
        if (multi) {
            hasSelection = true;
            selAnchorRow = r1;
            selAnchorCol = 0;
            cursorRow = r2;
            cursorCol = buffer.getLine(r2).size();
            setStatus(changed > 0 ? "Unindented selection." : "Nothing to unindent.");
        } else {
            setStatus(changed > 0 ? "Unindented line." : "Nothing to unindent.");
        }
    }

    void deleteSelectionIfAny() {
        if (!hasSelection) return;
        size_t r1, c1, r2, c2;
        getNormalizedSelection(r1, c1, r2, c2);
        if (r1 != r2 || c1 != c2) {
            buffer.deleteRange(r1, c1, r2, c2, cursorRow, cursorCol);
        }
        hasSelection = false;
    }

    void setStatus(const std::string& msg) {
        statusMessage = msg;
    }

    void ensureCursorVisible() {
        SHORT w = screen.getWidth();
        SHORT h = screen.getHeight();
        SHORT gutter = 6;
        SHORT textWidth = (w > gutter + 1) ? (w - gutter) : 1;
        SHORT textHeight = (h > 3) ? (h - 3) : 1;

        if (cursorRow < rowOffset) {
            rowOffset = cursorRow;
        } else if (cursorRow >= rowOffset + static_cast<size_t>(textHeight)) {
            rowOffset = cursorRow - static_cast<size_t>(textHeight) + 1;
        }

        if (cursorCol < colOffset) {
            colOffset = cursorCol;
        } else if (cursorCol >= colOffset + static_cast<size_t>(textWidth)) {
            colOffset = cursorCol - static_cast<size_t>(textWidth) + 1;
        }
    }

    void executeAction(int actionId) {
        switch (actionId) {
            case ACT_FILE_NEW:
                buffer.clearNew();
                cursorRow = 0;
                cursorCol = 0;
                rowOffset = 0;
                colOffset = 0;
                clearSelection();
                clearSearchMatch();
                setStatus("New buffer.");
                break;
            case ACT_FILE_OPEN:
                mode = MODE_PROMPT_OPEN;
                promptText = buffer.getFilename();
                break;
            case ACT_FILE_SAVE:
                if (buffer.saveToFile("")) {
                    setStatus("Saved file.");
                } else {
                    mode = MODE_PROMPT_SAVEAS;
                    promptText.clear();
                }
                break;
            case ACT_FILE_SAVEAS:
                mode = MODE_PROMPT_SAVEAS;
                promptText = buffer.getFilename();
                break;
            case ACT_FILE_EXIT:
                running = false;
                break;
            case ACT_EDIT_UNDO:
                if (buffer.undo(cursorRow, cursorCol)) {
                    clearSelection();
                    setStatus("Undid last change.");
                } else {
                    setStatus("Nothing to undo.");
                }
                break;
            case ACT_EDIT_REDO:
                if (buffer.redo(cursorRow, cursorCol)) {
                    clearSelection();
                    setStatus("Redid change.");
                } else {
                    setStatus("Nothing to redo.");
                }
                break;
            case ACT_EDIT_CUT:
                if (hasSelection) {
                    size_t r1, c1, r2, c2;
                    getNormalizedSelection(r1, c1, r2, c2);
                    if (r1 != r2 || c1 != c2) {
                        clipboardText = buffer.getRangeText(r1, c1, r2, c2);
                        hasClipboard = true;
                        buffer.deleteRange(r1, c1, r2, c2, cursorRow, cursorCol);
                        hasSelection = false;
                        setStatus("Cut selection.");
                        break;
                    }
                }
                clipboardText = buffer.getLine(cursorRow) + "\n";
                hasClipboard = true;
                buffer.deleteLine(cursorRow, cursorCol);
                hasSelection = false;
                setStatus("Cut line.");
                break;
            case ACT_EDIT_COPY:
                if (hasSelection) {
                    size_t r1, c1, r2, c2;
                    getNormalizedSelection(r1, c1, r2, c2);
                    if (r1 != r2 || c1 != c2) {
                        clipboardText = buffer.getRangeText(r1, c1, r2, c2);
                        hasClipboard = true;
                        setStatus("Copied selection.");
                        break;
                    }
                }
                clipboardText = buffer.getLine(cursorRow) + "\n";
                hasClipboard = true;
                setStatus("Copied line.");
                break;
            case ACT_EDIT_PASTE:
                if (hasClipboard && !clipboardText.empty()) {
                    deleteSelectionIfAny();
                    buffer.insertText(cursorRow, cursorCol, clipboardText);
                    setStatus("Pasted.");
                } else {
                    setStatus("Clipboard empty.");
                }
                break;
            case ACT_EDIT_DELETE:
                if (hasSelection) {
                    deleteSelectionIfAny();
                    setStatus("Deleted selection.");
                } else {
                    buffer.deleteLine(cursorRow, cursorCol);
                    setStatus("Deleted line.");
                }
                break;
            case ACT_EDIT_SELECT_ALL:
                if (buffer.lineCount() > 0) {
                    hasSelection = true;
                    selAnchorRow = 0;
                    selAnchorCol = 0;
                    cursorRow = buffer.lineCount() - 1;
                    cursorCol = buffer.getLine(cursorRow).size();
                    setStatus("Selected all.");
                }
                break;
            case ACT_EDIT_INDENT:
                indentSelectionOrLine();
                break;
            case ACT_EDIT_UNINDENT:
                unindentSelectionOrLine();
                break;
            case ACT_SEARCH_GOTO:
                mode = MODE_PROMPT_GOTO;
                promptText.clear();
                break;
            case ACT_SEARCH_FIND:
                findDirection = DIR_DOWN;
                mode = MODE_PROMPT_FIND;
                promptText = lastSearch;
                break;
            case ACT_SEARCH_NEXT:
                if (lastSearch.empty()) {
                    mode = MODE_PROMPT_FIND;
                    promptText.clear();
                } else {
                    size_t r = cursorRow;
                    size_t c = cursorCol;
                    if (buffer.findNext(lastSearch, r, c)) {
                        cursorRow = r;
                        cursorCol = c;
                        setSearchMatch(r, c, lastSearch.size());
                        setStatus("Found: " + lastSearch);
                    } else {
                        clearSearchMatch();
                        setStatus("Not found: " + lastSearch);
                    }
                }
                break;
            case ACT_SEARCH_PREV:
                if (lastSearch.empty()) {
                    mode = MODE_PROMPT_FIND;
                    promptText.clear();
                } else {
                    size_t r = cursorRow;
                    size_t c = cursorCol;
                    if (buffer.findPrev(lastSearch, r, c)) {
                        cursorRow = r;
                        cursorCol = c;
                        setSearchMatch(r, c, lastSearch.size());
                        setStatus("Found: " + lastSearch);
                    } else {
                        clearSearchMatch();
                        setStatus("Not found: " + lastSearch);
                    }
                }
                break;
            case ACT_SEARCH_REPLACE:
                replaceInSelection = false;
                if (hasSelection) {
                    size_t r1, c1, r2, c2;
                    getNormalizedSelection(r1, c1, r2, c2);
                    if (r1 != r2 || c1 != c2) {
                        replaceInSelection = true;
                        replaceSelR1 = r1; replaceSelC1 = c1;
                        replaceSelR2 = r2; replaceSelC2 = c2;
                    }
                }
                replaceDirection = DIR_DOWN;
                mode = MODE_PROMPT_REPLACE_FIND;
                promptText = lastSearch;
                break;
            case ACT_SEARCH_REPLACE_ALL:
                replaceInSelection = false;
                if (hasSelection) {
                    size_t r1, c1, r2, c2;
                    getNormalizedSelection(r1, c1, r2, c2);
                    if (r1 != r2 || c1 != c2) {
                        replaceInSelection = true;
                        replaceSelR1 = r1; replaceSelC1 = c1;
                        replaceSelR2 = r2; replaceSelC2 = c2;
                    }
                }
                mode = MODE_PROMPT_REPLACE_ALL_FIND;
                promptText = lastSearch;
                break;
        }
    }

    void renderDropdown(WORD attrBox, WORD attrItem, WORD attrSelected) {
        if (mode != MODE_MENU || !dropdownOpen) return;
        const MenuDef& menu = menus[activeMenu];
        size_t maxLen = 0;
        for (size_t i = 0; i < menu.items.size(); ++i) {
            if (menu.items[i].label.size() > maxLen) {
                maxLen = menu.items[i].label.size();
            }
        }
        SHORT boxW = static_cast<SHORT>(maxLen + 4);
        SHORT boxH = static_cast<SHORT>(menu.items.size() + 2);
        SHORT boxX = menu.xPos;
        if (boxX + boxW > screen.getWidth()) {
            boxX = screen.getWidth() - boxW;
            if (boxX < 0) boxX = 0;
        }
        SHORT boxY = 1;

        screen.fillRect(boxX, boxY, boxW, boxH, attrBox);
        std::string topBorder = "+" + std::string(static_cast<size_t>(boxW - 2), '-') + "+";
        std::string botBorder = topBorder;
        screen.writeText(boxX, boxY, topBorder, attrBox);
        screen.writeText(boxX, boxY + boxH - 1, botBorder, attrBox);

        for (size_t i = 0; i < menu.items.size(); ++i) {
            SHORT rowY = boxY + 1 + static_cast<SHORT>(i);
            WORD attr = (static_cast<int>(i) == activeItem) ? attrSelected : attrItem;
            screen.writeText(boxX, rowY, "|", attrBox);
            screen.writeText(boxX + boxW - 1, rowY, "|", attrBox);
            std::string padded = " " + menu.items[i].label;
            if (padded.size() < static_cast<size_t>(boxW - 2)) {
                padded.append(static_cast<size_t>(boxW - 2) - padded.size(), ' ');
            } else if (padded.size() > static_cast<size_t>(boxW - 2)) {
                padded.resize(static_cast<size_t>(boxW - 2));
            }
            screen.writeText(boxX + 1, rowY, padded, attr);
        }
    }

    void render() {
        screen.refreshSize();
        ensureCursorVisible();

        SHORT w = screen.getWidth();
        SHORT h = screen.getHeight();
        SHORT gutter = 6;
        SHORT textHeight = (h > 3) ? (h - 3) : 1;

        const WORD ATTR_MENU = BACKGROUND_RED | BACKGROUND_GREEN | BACKGROUND_BLUE | FOREGROUND_INTENSITY;
        const WORD ATTR_MENU_SEL = FOREGROUND_RED | FOREGROUND_GREEN | FOREGROUND_BLUE | FOREGROUND_INTENSITY;
        const WORD ATTR_TITLE = BACKGROUND_BLUE | FOREGROUND_RED | FOREGROUND_GREEN | FOREGROUND_BLUE | FOREGROUND_INTENSITY;
        const WORD ATTR_TEXT = FOREGROUND_RED | FOREGROUND_GREEN | FOREGROUND_BLUE;
        const WORD ATTR_GUTTER = FOREGROUND_GREEN | FOREGROUND_INTENSITY;
        const WORD ATTR_STATUS = BACKGROUND_BLUE | FOREGROUND_GREEN | FOREGROUND_BLUE | FOREGROUND_INTENSITY;
        const WORD ATTR_CMD = BACKGROUND_RED | BACKGROUND_GREEN | BACKGROUND_BLUE;
        const WORD ATTR_DROP_BOX = BACKGROUND_RED | BACKGROUND_GREEN | BACKGROUND_BLUE;
        const WORD ATTR_DROP_ITEM = BACKGROUND_RED | BACKGROUND_GREEN | BACKGROUND_BLUE;
        const WORD ATTR_DROP_SEL = FOREGROUND_RED | FOREGROUND_GREEN | FOREGROUND_BLUE | FOREGROUND_INTENSITY;

        screen.clear(ATTR_TEXT);

        screen.fillRow(0, ATTR_MENU);
        for (size_t i = 0; i < menus.size(); ++i) {
            WORD attr = (mode == MODE_MENU && static_cast<int>(i) == activeMenu) ? ATTR_MENU_SEL : ATTR_MENU;
            screen.writeText(menus[i].xPos, 0, " " + menus[i].title + " ", attr);
        }
        std::string hint = "Alt:Menu";
        if (w > static_cast<SHORT>(hint.size() + 2)) {
            screen.writeText(w - static_cast<SHORT>(hint.size()) - 1, 0, hint, ATTR_MENU);
        }

        screen.fillRow(1, ATTR_TITLE);
        std::string title = " BTE Text Editor - ";
        title += buffer.getFilename().empty() ? "[No Name]" : buffer.getFilename();
        if (buffer.isDirty()) title += " *";
        screen.writeText(0, 1, title, ATTR_TITLE);

        for (SHORT y = 0; y < textHeight; ++y) {
            size_t fileRow = rowOffset + static_cast<size_t>(y);
            SHORT screenY = y + 2;
            if (fileRow < buffer.lineCount()) {
                char numBuf[16];
                std::sprintf(numBuf, "%4lu ", static_cast<unsigned long>(fileRow + 1));
                screen.writeText(0, screenY, numBuf, ATTR_GUTTER);

                const std::string& line = buffer.getLine(fileRow);
                const WORD ATTR_SEL = BACKGROUND_BLUE | FOREGROUND_RED | FOREGROUND_GREEN | FOREGROUND_INTENSITY;
                const WORD ATTR_MATCH = BACKGROUND_RED | BACKGROUND_GREEN | FOREGROUND_INTENSITY;
                const WORD ATTR_REPLACE_MATCH = BACKGROUND_GREEN | FOREGROUND_RED | FOREGROUND_GREEN | FOREGROUND_INTENSITY;
                SHORT textWidth = (w > gutter) ? (w - gutter) : 0;
                for (SHORT vx = 0; vx < textWidth; ++vx) {
                    size_t col = colOffset + static_cast<size_t>(vx);
                    if (col < line.size()) {
                        WORD attr = ATTR_TEXT;
                        if ((mode == MODE_CONFIRM_REPLACE || mode == MODE_CONFIRM_FIND) &&
                            fileRow == replaceMatchRow &&
                            col >= replaceMatchCol &&
                            col < replaceMatchCol + lastSearch.size()) {
                            attr = ATTR_REPLACE_MATCH;
                        } else if (isCellSelected(fileRow, col)) {
                            attr = ATTR_SEL;
                        } else if (isCellSearchMatched(fileRow, col)) {
                            attr = ATTR_MATCH;
                        }
                        std::string chStr(1, line[col]);
                        screen.writeText(gutter + vx, screenY, chStr, attr);
                    } else if (isCellSelected(fileRow, col)) {
                        screen.writeText(gutter + vx, screenY, " ", ATTR_SEL);
                        break;
                    } else {
                        break;
                    }
                }
            } else {
                screen.writeText(0, screenY, "   ~ ", ATTR_GUTTER);
            }
        }

        SHORT bottomY = h - 1;
        if (mode == MODE_CONFIRM_FIND) {
            std::string dirStr = (findDirection == DIR_UP) ? "Up" : "Down";
            std::string msg = "Find '" + lastSearch + "' [Dir:" + dirStr + "]? Find [N]ext, Find [P]rev, [ESC] Done";
            screen.fillRow(bottomY, ATTR_CMD);
            screen.writeText(0, bottomY, msg, ATTR_CMD);
            screen.present(replaceMatchCol, bottomY, false);
        } else if (mode == MODE_CONFIRM_REPLACE) {
            std::string dirStr = (replaceDirection == DIR_UP) ? "Up" : "Down";
            std::string msg = "Replace '" + lastSearch + "' with '" + lastReplace + "'";
            if (replaceInSelection) msg += " [selection]";
            msg += " [Dir:" + dirStr + "]? Find [P]rev, Find [N]ext, [R]eplace, Replace [A]ll, [ESC] Cancel";
            screen.fillRow(bottomY, ATTR_CMD);
            screen.writeText(0, bottomY, msg, ATTR_CMD);
            screen.present(replaceMatchCol, bottomY, false);
        } else if (mode == MODE_PROMPT_OPEN || mode == MODE_PROMPT_SAVEAS || mode == MODE_PROMPT_FIND ||
            mode == MODE_PROMPT_REPLACE_FIND || mode == MODE_PROMPT_REPLACE_WITH ||
            mode == MODE_PROMPT_REPLACE_ALL_FIND || mode == MODE_PROMPT_REPLACE_ALL_WITH ||
            mode == MODE_PROMPT_GOTO) {
            std::string prefix = (mode == MODE_PROMPT_OPEN) ? "Open file: "
                               : (mode == MODE_PROMPT_SAVEAS) ? "Save as: "
                               : (mode == MODE_PROMPT_FIND) ? "Find: "
                               : (mode == MODE_PROMPT_REPLACE_FIND) ? "Replace find: "
                               : (mode == MODE_PROMPT_REPLACE_WITH) ? "Replace with: "
                               : (mode == MODE_PROMPT_REPLACE_ALL_FIND) ? "Replace all find: "
                               : (mode == MODE_PROMPT_REPLACE_ALL_WITH) ? "Replace all with: "
                               : "Go to line: ";
            screen.fillRow(bottomY, ATTR_CMD);
            screen.writeText(0, bottomY, prefix + promptText, ATTR_CMD);
            screen.present(static_cast<SHORT>(prefix.size() + promptText.size()), bottomY, true);
        } else if (mode == MODE_MENU) {
            screen.fillRow(bottomY, ATTR_STATUS);
            screen.writeText(0, bottomY, " Left/Right:Menu  Up/Down:Item  [Key]:Run  Enter:Select  Esc:Close", ATTR_STATUS);
            renderDropdown(ATTR_DROP_BOX, ATTR_DROP_ITEM, ATTR_DROP_SEL);
            screen.present(menus[activeMenu].xPos, 0, false);
        } else {
            screen.fillRow(bottomY, ATTR_STATUS);
            char posBuf[96];
            std::sprintf(posBuf, "Ln %lu, Col %lu | U:%c R:%c | Alt:Menu  Alt+F:File  Alt+E:Edit  Alt+S:Search",
                         static_cast<unsigned long>(cursorRow + 1),
                         static_cast<unsigned long>(cursorCol + 1),
                         buffer.canUndo() ? 'Y' : '-',
                         buffer.canRedo() ? 'Y' : '-');
            screen.writeText(0, bottomY, statusMessage.empty() ? std::string(posBuf) : statusMessage, ATTR_STATUS);

            SHORT curX = gutter + static_cast<SHORT>(cursorCol - colOffset);
            SHORT curY = 2 + static_cast<SHORT>(cursorRow - rowOffset);
            screen.present(curX, curY, true);
        }
    }

    void handleMenuKey(WORD vk, char ch) {
        if (vk == VK_ESCAPE) {
            mode = MODE_EDIT;
            dropdownOpen = false;
            return;
        }
        if (vk == VK_LEFT) {
            activeMenu = (activeMenu - 1 + static_cast<int>(menus.size())) % static_cast<int>(menus.size());
            activeItem = 0;
            return;
        }
        if (vk == VK_RIGHT) {
            activeMenu = (activeMenu + 1) % static_cast<int>(menus.size());
            activeItem = 0;
            return;
        }
        if (vk == VK_DOWN) {
            dropdownOpen = true;
            activeItem = (activeItem + 1) % static_cast<int>(menus[activeMenu].items.size());
            return;
        }
        if (vk == VK_UP) {
            dropdownOpen = true;
            int n = static_cast<int>(menus[activeMenu].items.size());
            activeItem = (activeItem - 1 + n) % n;
            return;
        }
        if (vk == VK_RETURN) {
            int actionId = menus[activeMenu].items[activeItem].actionId;
            mode = MODE_EDIT;
            dropdownOpen = false;
            executeAction(actionId);
            return;
        }
        if (ch >= 'a' && ch <= 'z') ch = static_cast<char>(ch - 'a' + 'A');
        if (ch >= 'A' && ch <= 'Z') {
            const std::vector<MenuItem>& items = menus[activeMenu].items;
            for (size_t i = 0; i < items.size(); ++i) {
                if (items[i].accel == ch) {
                    int actionId = items[i].actionId;
                    mode = MODE_EDIT;
                    dropdownOpen = false;
                    executeAction(actionId);
                    return;
                }
            }
        }
    }

    void handleKeyEvent(const KEY_EVENT_RECORD& ke) {
        DWORD ctrl = ke.dwControlKeyState;
        bool altDown = (ctrl & (LEFT_ALT_PRESSED | RIGHT_ALT_PRESSED)) != 0;
        bool ctrlPressed = (ctrl & (LEFT_CTRL_PRESSED | RIGHT_CTRL_PRESSED)) != 0;
        bool shiftPressed = (ctrl & SHIFT_PRESSED) != 0;

        if (!ke.bKeyDown) {
            if (altWasDown && !altDown && ke.wVirtualKeyCode == VK_MENU && mode == MODE_EDIT) {
                mode = MODE_MENU;
                dropdownOpen = true;
                activeItem = 0;
            }
            altWasDown = altDown;
            return;
        }
        altWasDown = altDown;

        WORD vk = ke.wVirtualKeyCode;
        char ch = ke.uChar.AsciiChar;

        if (mode == MODE_MENU) {
            handleMenuKey(vk, ch);
            return;
        }

        if (mode == MODE_CONFIRM_FIND) {
            char up = (ch >= 'a' && ch <= 'z') ? static_cast<char>(ch - 'a' + 'A') : ch;
            if (vk == VK_ESCAPE) {
                mode = MODE_EDIT;
                clearSearchMatch();
                setStatus("Find finished.");
            } else if (up == 'N') {
                findDirection = DIR_DOWN;
                size_t nextR = replaceMatchRow, nextC = replaceMatchCol + 1;
                if (buffer.findNext(lastSearch, nextR, nextC)) {
                    replaceMatchRow = nextR;
                    replaceMatchCol = nextC;
                    cursorRow = nextR;
                    cursorCol = nextC;
                    setSearchMatch(nextR, nextC, lastSearch.size());
                } else {
                    setStatus("Search direction: Down (no next match).");
                }
            } else if (up == 'P') {
                findDirection = DIR_UP;
                size_t prevR = replaceMatchRow, prevC = replaceMatchCol;
                if (buffer.findPrev(lastSearch, prevR, prevC)) {
                    replaceMatchRow = prevR;
                    replaceMatchCol = prevC;
                    cursorRow = prevR;
                    cursorCol = prevC;
                    setSearchMatch(prevR, prevC, lastSearch.size());
                } else {
                    setStatus("Search direction: Up (no previous match).");
                }
            }
            return;
        }

        if (mode == MODE_CONFIRM_REPLACE) {
            char up = (ch >= 'a' && ch <= 'z') ? static_cast<char>(ch - 'a' + 'A') : ch;
            if (vk == VK_ESCAPE) {
                mode = MODE_EDIT;
                replaceInSelection = false;
                clearSelection();
                char msgBuf[96];
                std::sprintf(msgBuf, "Replace cancelled (%lu replaced).", static_cast<unsigned long>(replaceCount));
                setStatus(msgBuf);
            } else if (up == 'P') {
                replaceDirection = DIR_UP;
                if (replaceInSelection) {
                    size_t prevR = replaceMatchRow, prevC = replaceMatchCol;
                    bool foundPrev = false;
                    size_t curR = replaceSelR1, curC = replaceSelC1;
                    size_t mr = 0, mc = 0;
                    while (buffer.findInRange(lastSearch, replaceSelR1, replaceSelC1, replaceSelR2, replaceSelC2, curR, curC, mr, mc)) {
                        if (mr > replaceMatchRow || (mr == replaceMatchRow && mc >= replaceMatchCol)) break;
                        prevR = mr;
                        prevC = mc;
                        foundPrev = true;
                        curR = mr;
                        curC = mc + 1;
                    }
                    if (foundPrev) {
                        replaceMatchRow = prevR;
                        replaceMatchCol = prevC;
                    } else {
                        setStatus("Search direction: Up (no previous match in selection).");
                    }
                } else {
                    size_t prevR = replaceMatchRow, prevC = replaceMatchCol;
                    if (buffer.findPrev(lastSearch, prevR, prevC)) {
                        replaceMatchRow = prevR;
                        replaceMatchCol = prevC;
                        cursorRow = prevR;
                        cursorCol = prevC;
                    } else {
                        setStatus("Search direction: Up (no previous match).");
                    }
                }
            } else if (up == 'N') {
                replaceDirection = DIR_DOWN;
                size_t nextR = replaceMatchRow, nextC = replaceMatchCol + 1;
                bool foundNext = replaceInSelection
                    ? buffer.findInRange(lastSearch, replaceSelR1, replaceSelC1, replaceSelR2, replaceSelC2, nextR, nextC, nextR, nextC)
                    : buffer.findNext(lastSearch, nextR, nextC);
                if (foundNext) {
                    replaceMatchRow = nextR;
                    replaceMatchCol = nextC;
                    if (!replaceInSelection) {
                        cursorRow = nextR;
                        cursorCol = nextC;
                    }
                } else {
                    setStatus(replaceInSelection ? "Search direction: Down (no next match in selection)." : "Search direction: Down (no next match).");
                }
            } else if (up == 'R') {
                size_t dummyR = cursorRow, dummyC = cursorCol;
                if (buffer.replaceAt(replaceMatchRow, replaceMatchCol, lastSearch, lastReplace, dummyR, dummyC)) {
                    replaceCount++;
                    if (replaceInSelection) {
                        long delta = static_cast<long>(lastReplace.size()) - static_cast<long>(lastSearch.size());
                        if (replaceMatchRow == replaceSelR2) {
                            long nc = static_cast<long>(replaceSelC2) + delta;
                            replaceSelC2 = (nc > 0) ? static_cast<size_t>(nc) : 0;
                        }
                        if (replaceMatchRow == replaceSelR1 && replaceMatchCol < replaceSelC1) {
                            long nc = static_cast<long>(replaceSelC1) + delta;
                            replaceSelC1 = (nc > 0) ? static_cast<size_t>(nc) : 0;
                        }
                        hasSelection = true;
                        selAnchorRow = replaceSelR1;
                        selAnchorCol = replaceSelC1;
                        cursorRow = replaceSelR2;
                        cursorCol = replaceSelC2;
                    } else {
                        cursorRow = dummyR;
                        cursorCol = dummyC;
                    }
                    clearSearchMatch();
                }
                bool foundNext = false;
                size_t nextR = replaceMatchRow, nextC = replaceMatchCol;
                if (replaceDirection == DIR_UP) {
                    if (replaceInSelection) {
                        bool foundPrev = false;
                        size_t curR = replaceSelR1, curC = replaceSelC1;
                        size_t mr = 0, mc = 0;
                        while (buffer.findInRange(lastSearch, replaceSelR1, replaceSelC1, replaceSelR2, replaceSelC2, curR, curC, mr, mc)) {
                            if (mr > replaceMatchRow || (mr == replaceMatchRow && mc >= replaceMatchCol)) break;
                            nextR = mr;
                            nextC = mc;
                            foundPrev = true;
                            curR = mr;
                            curC = mc + 1;
                        }
                        foundNext = foundPrev;
                    } else {
                        nextR = replaceMatchRow;
                        nextC = replaceMatchCol;
                        foundNext = buffer.findPrev(lastSearch, nextR, nextC);
                    }
                } else {
                    foundNext = replaceInSelection
                        ? buffer.findInRange(lastSearch, replaceSelR1, replaceSelC1, replaceSelR2, replaceSelC2, replaceMatchRow, replaceMatchCol + lastReplace.size(), nextR, nextC)
                        : buffer.findAtOrAfter(lastSearch, cursorRow, cursorCol, nextR, nextC);
                }
                if (foundNext) {
                    replaceMatchRow = nextR;
                    replaceMatchCol = nextC;
                    if (!replaceInSelection) {
                        cursorRow = nextR;
                        cursorCol = nextC;
                    }
                } else {
                    mode = MODE_EDIT;
                    replaceInSelection = false;
                    clearSelection();
                    clearSearchMatch();
                    char msgBuf[96];
                    std::sprintf(msgBuf, "Replaced %lu occurrence(s) [Search Direction: %s].",
                                 static_cast<unsigned long>(replaceCount),
                                 (replaceDirection == DIR_UP) ? "Up" : "Down");
                    setStatus(msgBuf);
                }
            } else if (up == 'A') {
                size_t remaining = 0;
                if (replaceInSelection) {
                    size_t r2 = replaceSelR2;
                    size_t c2 = replaceSelC2;
                    if (replaceCount == 0) {
                        remaining = buffer.replaceRangeAll(
                            lastSearch, lastReplace,
                            replaceSelR1, replaceSelC1, replaceSelR2, replaceSelC2,
                            cursorRow, cursorCol);
                    } else {
                        size_t sr = replaceMatchRow, sc = replaceMatchCol;
                        size_t mr2 = 0, mc2 = 0;
                        while (buffer.findInRange(lastSearch, replaceSelR1, replaceSelC1, r2, c2, sr, sc, mr2, mc2)) {
                            size_t dummyR = cursorRow, dummyC = cursorCol;
                            if (!buffer.replaceAt(mr2, mc2, lastSearch, lastReplace, dummyR, dummyC)) break;
                            remaining++;
                            if (mr2 == r2) {
                                if (lastReplace.size() >= lastSearch.size()) {
                                    c2 += (lastReplace.size() - lastSearch.size());
                                } else {
                                    size_t diff = lastSearch.size() - lastReplace.size();
                                    c2 = (c2 >= diff) ? (c2 - diff) : 0;
                                }
                            }
                            sr = mr2;
                            sc = mc2 + lastReplace.size();
                            cursorRow = mr2;
                            cursorCol = sc;
                        }
                    }
                    replaceInSelection = false;
                } else {
                    size_t sr = replaceMatchRow, sc = replaceMatchCol;
                    size_t mr2 = 0, mc2 = 0;
                    while (buffer.findAtOrAfter(lastSearch, sr, sc, mr2, mc2)) {
                        if (mr2 < replaceMatchRow || (mr2 == replaceMatchRow && mc2 < replaceMatchCol)) break;
                        size_t dummyR = cursorRow, dummyC = cursorCol;
                        if (!buffer.replaceAt(mr2, mc2, lastSearch, lastReplace, dummyR, dummyC)) break;
                        remaining++;
                        sr = mr2;
                        sc = mc2 + lastReplace.size();
                        cursorRow = mr2;
                        cursorCol = sc;
                    }
                }
                replaceCount += remaining;
                mode = MODE_EDIT;
                clearSelection();
                clearSearchMatch();
                char msgBuf[96];
                std::sprintf(msgBuf, "Replaced %lu occurrence(s).", static_cast<unsigned long>(replaceCount));
                setStatus(msgBuf);
            }
            return;
        }

        if (mode == MODE_PROMPT_OPEN || mode == MODE_PROMPT_SAVEAS || mode == MODE_PROMPT_FIND ||
            mode == MODE_PROMPT_REPLACE_FIND || mode == MODE_PROMPT_REPLACE_WITH ||
            mode == MODE_PROMPT_REPLACE_ALL_FIND || mode == MODE_PROMPT_REPLACE_ALL_WITH ||
            mode == MODE_PROMPT_GOTO) {
            if (vk == VK_ESCAPE) {
                mode = MODE_EDIT;
                replaceInSelection = false;
                promptText.clear();
                setStatus("Cancelled.");
            } else if (vk == VK_RETURN) {
                Mode prev = mode;
                std::string value = promptText;
                promptText.clear();
                mode = MODE_EDIT;
                if (prev == MODE_PROMPT_OPEN) {
                    if (buffer.loadFromFile(value)) {
                        cursorRow = 0; cursorCol = 0; rowOffset = 0; colOffset = 0;
                        setStatus("Opened " + value);
                    } else {
                        setStatus("Could not open " + value);
                    }
                } else if (prev == MODE_PROMPT_SAVEAS) {
                    if (buffer.saveToFile(value)) {
                        setStatus("Saved " + value);
                    } else {
                        setStatus("Failed to save " + value);
                    }
                } else if (prev == MODE_PROMPT_FIND) {
                    if (value.empty()) {
                        setStatus("Find cancelled.");
                    } else {
                        lastSearch = value;
                        findDirection = DIR_DOWN;
                        size_t r = cursorRow, c = cursorCol;
                        if (buffer.findAtOrAfter(lastSearch, cursorRow, cursorCol, r, c)) {
                            replaceMatchRow = r;
                            replaceMatchCol = c;
                            cursorRow = r;
                            cursorCol = c;
                            setSearchMatch(r, c, lastSearch.size());
                            mode = MODE_CONFIRM_FIND;
                        } else {
                            clearSearchMatch();
                            setStatus("Not found: " + lastSearch);
                        }
                    }
                } else if (prev == MODE_PROMPT_REPLACE_FIND) {
                    if (value.empty()) {
                        replaceInSelection = false;
                        setStatus("Replace cancelled.");
                    } else {
                        lastSearch = value;
                        promptText = lastReplace;
                        mode = MODE_PROMPT_REPLACE_WITH;
                    }
                } else if (prev == MODE_PROMPT_REPLACE_WITH) {
                    lastReplace = value;
                    replaceCount = 0;
                    size_t matchR = cursorRow, matchC = cursorCol;
                    bool found = replaceInSelection
                        ? buffer.findInRange(lastSearch, replaceSelR1, replaceSelC1, replaceSelR2, replaceSelC2, replaceSelR1, replaceSelC1, matchR, matchC)
                        : buffer.findAtOrAfter(lastSearch, cursorRow, cursorCol, matchR, matchC);
                    if (found) {
                        clearSearchMatch();
                        replaceMatchRow = matchR;
                        replaceMatchCol = matchC;
                        if (!replaceInSelection) {
                            cursorRow = matchR;
                            cursorCol = matchC;
                        }
                        mode = MODE_CONFIRM_REPLACE;
                    } else {
                        replaceInSelection = false;
                        setStatus(replaceInSelection ? "Not found in selection: " + lastSearch : "Not found: " + lastSearch);
                    }
                } else if (prev == MODE_PROMPT_REPLACE_ALL_FIND) {
                    if (value.empty()) {
                        replaceInSelection = false;
                        setStatus("Replace All cancelled.");
                    } else {
                        lastSearch = value;
                        promptText = lastReplace;
                        mode = MODE_PROMPT_REPLACE_ALL_WITH;
                    }
                } else if (prev == MODE_PROMPT_REPLACE_ALL_WITH) {
                    lastReplace = value;
                    size_t count = 0;
                    if (replaceInSelection) {
                        count = buffer.replaceRangeAll(
                            lastSearch, lastReplace,
                            replaceSelR1, replaceSelC1, replaceSelR2, replaceSelC2,
                            cursorRow, cursorCol);
                        replaceInSelection = false;
                    } else {
                        count = buffer.replaceAll(lastSearch, lastReplace, cursorRow, cursorCol);
                    }
                    if (count > 0) {
                        clearSelection();
                        clearSearchMatch();
                        char msgBuf[96];
                        std::sprintf(msgBuf, "Replaced %lu occurrence(s).", static_cast<unsigned long>(count));
                        setStatus(msgBuf);
                    } else {
                        clearSearchMatch();
                        setStatus("Not found: " + lastSearch);
                    }
                } else if (prev == MODE_PROMPT_GOTO) {
                    unsigned long lineNum = std::strtoul(value.c_str(), NULL, 10);
                    if (lineNum == 0) {
                        setStatus("Invalid line number.");
                    } else {
                        size_t targetRow = static_cast<size_t>(lineNum - 1);
                        if (targetRow >= buffer.lineCount()) {
                            targetRow = buffer.lineCount() - 1;
                        }
                        cursorRow = targetRow;
                        cursorCol = 0;
                        clearSelection();
                        char msgBuf[96];
                        std::sprintf(msgBuf, "Moved to line %lu.", static_cast<unsigned long>(cursorRow + 1));
                        setStatus(msgBuf);
                    }
                }
            } else if (vk == VK_BACK) {
                if (!promptText.empty()) promptText.erase(promptText.size() - 1);
            } else if (ch >= 32 && ch < 127) {
                promptText.push_back(ch);
            }
            return;
        }

        statusMessage.clear();

        if (altDown && !ctrlPressed) {
            if (vk == 'F') { activeMenu = 0; activeItem = 0; mode = MODE_MENU; dropdownOpen = true; return; }
            if (vk == 'E') { activeMenu = 1; activeItem = 0; mode = MODE_MENU; dropdownOpen = true; return; }
            if (vk == 'S') { activeMenu = 2; activeItem = 0; mode = MODE_MENU; dropdownOpen = true; return; }
        }

        switch (vk) {
            case VK_ESCAPE:
                clearSelection();
                break;
            case VK_UP:
                if (shiftPressed) startSelectionIfNeeded(); else clearSelection();
                if (cursorRow > 0) {
                    cursorRow--;
                    if (cursorCol > buffer.getLine(cursorRow).size()) cursorCol = buffer.getLine(cursorRow).size();
                }
                break;
            case VK_DOWN:
                if (shiftPressed) startSelectionIfNeeded(); else clearSelection();
                if (cursorRow + 1 < buffer.lineCount()) {
                    cursorRow++;
                    if (cursorCol > buffer.getLine(cursorRow).size()) cursorCol = buffer.getLine(cursorRow).size();
                }
                break;
            case VK_LEFT:
                if (shiftPressed) startSelectionIfNeeded(); else clearSelection();
                if (cursorCol > 0) cursorCol--;
                else if (cursorRow > 0) { cursorRow--; cursorCol = buffer.getLine(cursorRow).size(); }
                break;
            case VK_RIGHT:
                if (shiftPressed) startSelectionIfNeeded(); else clearSelection();
                if (cursorCol < buffer.getLine(cursorRow).size()) cursorCol++;
                else if (cursorRow + 1 < buffer.lineCount()) { cursorRow++; cursorCol = 0; }
                break;
            case VK_HOME:
                if (shiftPressed) startSelectionIfNeeded(); else clearSelection();
                cursorCol = 0;
                break;
            case VK_END:
                if (shiftPressed) startSelectionIfNeeded(); else clearSelection();
                cursorCol = buffer.getLine(cursorRow).size();
                break;
            case VK_PRIOR: {
                if (shiftPressed) startSelectionIfNeeded(); else clearSelection();
                SHORT h = screen.getHeight();
                size_t step = (h > 3) ? static_cast<size_t>(h - 3) : 1;
                cursorRow = (cursorRow > step) ? (cursorRow - step) : 0;
                if (cursorCol > buffer.getLine(cursorRow).size()) cursorCol = buffer.getLine(cursorRow).size();
                break;
            }
            case VK_NEXT: {
                if (shiftPressed) startSelectionIfNeeded(); else clearSelection();
                SHORT h = screen.getHeight();
                size_t step = (h > 3) ? static_cast<size_t>(h - 3) : 1;
                cursorRow += step;
                if (cursorRow >= buffer.lineCount()) cursorRow = buffer.lineCount() - 1;
                if (cursorCol > buffer.getLine(cursorRow).size()) cursorCol = buffer.getLine(cursorRow).size();
                break;
            }
            case VK_BACK:
                if (hasSelection) deleteSelectionIfAny();
                else buffer.backspace(cursorRow, cursorCol);
                break;
            case VK_DELETE:
                if (hasSelection) deleteSelectionIfAny();
                else buffer.deleteChar(cursorRow, cursorCol);
                break;
            case VK_RETURN:
                deleteSelectionIfAny();
                buffer.insertNewline(cursorRow, cursorCol);
                break;
            case VK_TAB:
                if (shiftPressed) {
                    unindentSelectionOrLine();
                } else if (hasSelection) {
                    size_t r1, c1, r2, c2;
                    getNormalizedSelection(r1, c1, r2, c2);
                    if (r1 != r2 || c1 != c2) {
                        indentSelectionOrLine();
                    } else {
                        deleteSelectionIfAny();
                        for (int i = 0; i < 4; ++i) {
                            buffer.insertChar(cursorRow, cursorCol, ' ');
                            cursorCol++;
                        }
                    }
                } else {
                    for (int i = 0; i < 4; ++i) {
                        buffer.insertChar(cursorRow, cursorCol, ' ');
                        cursorCol++;
                    }
                }
                break;
            default:
                if (!ctrlPressed && !altDown && ch >= 32 && ch < 127) {
                    deleteSelectionIfAny();
                    buffer.insertChar(cursorRow, cursorCol, ch);
                    cursorCol++;
                }
                break;
        }
    }

public:
    Editor()
        : mode(MODE_EDIT),
          cursorRow(0),
          cursorCol(0),
          rowOffset(0),
          colOffset(0),
          findDirection(DIR_DOWN),
          replaceDirection(DIR_DOWN),
          replaceMatchRow(0),
          replaceMatchCol(0),
          replaceCount(0),
          replaceInSelection(false),
          replaceSelR1(0),
          replaceSelC1(0),
          replaceSelR2(0),
          replaceSelC2(0),
          hasSearchMatch(false),
          searchMatchRow(0),
          searchMatchCol(0),
          searchMatchLen(0),
          hasClipboard(false),
          hasSelection(false),
          selAnchorRow(0),
          selAnchorCol(0),
          running(true),
          activeMenu(0),
          activeItem(0),
          dropdownOpen(false),
          altWasDown(false) {
        initMenus();
    }

    int run(int argc, char* argv[]) {
        if (argc >= 2) {
            if (!buffer.loadFromFile(argv[1])) {
                setStatus("New file: " + std::string(argv[1]));
            }
        }

        if (!screen.init()) {
            std::fprintf(stderr, "Failed to initialize Win32 Console.\n");
            return 1;
        }

        while (running) {
            render();

            INPUT_RECORD ir;
            DWORD readCount = 0;
            if (!ReadConsoleInputA(screen.getInputHandle(), &ir, 1, &readCount) || readCount == 0) {
                continue;
            }

            if (ir.EventType == KEY_EVENT) {
                handleKeyEvent(ir.Event.KeyEvent);
            } else if (ir.EventType == WINDOW_BUFFER_SIZE_EVENT) {
                screen.refreshSize();
            }
        }

        screen.restore();
        return 0;
    }
};


static std::string getExePath() {
    char buf[MAX_PATH] = { 0 };
    DWORD len = GetModuleFileNameA(NULL, buf, MAX_PATH);
    return (len > 0) ? std::string(buf, len) : std::string();
}

static bool writeRegString(HKEY root, const char* subKey, const char* valueName, const std::string& data) {
    HKEY hKey = NULL;
    if (RegCreateKeyExA(root, subKey, 0, NULL, REG_OPTION_NON_VOLATILE, KEY_WRITE, NULL, &hKey, NULL) != ERROR_SUCCESS) {
        return false;
    }
    LONG rc = RegSetValueExA(hKey, valueName, 0, REG_SZ,
                             reinterpret_cast<const BYTE*>(data.c_str()),
                             static_cast<DWORD>(data.size() + 1));
    RegCloseKey(hKey);
    return rc == ERROR_SUCCESS;
}

static bool deleteKeyRecursive(HKEY root, const char* subKey) {
    HKEY hKey = NULL;
    if (RegOpenKeyExA(root, subKey, 0, KEY_READ | KEY_WRITE, &hKey) != ERROR_SUCCESS) {
        return false;
    }

    char childName[256];
    DWORD childLen = 0;
    while (true) {
        childLen = sizeof(childName);
        LONG rc = RegEnumKeyExA(hKey, 0, childName, &childLen, NULL, NULL, NULL, NULL);
        if (rc == ERROR_NO_MORE_ITEMS) {
            break;
        }
        if (rc != ERROR_SUCCESS) {
            RegCloseKey(hKey);
            return false;
        }
        std::string childPath = std::string(subKey) + "\\" + childName;
        if (!deleteKeyRecursive(root, childPath.c_str())) {
            RegCloseKey(hKey);
            return false;
        }
    }

    RegCloseKey(hKey);
    return RegDeleteKeyA(root, subKey) == ERROR_SUCCESS;
}

static void deleteValueIfPresent(HKEY root, const char* subKey, const char* valueName) {
    HKEY hKey = NULL;
    if (RegOpenKeyExA(root, subKey, 0, KEY_SET_VALUE, &hKey) == ERROR_SUCCESS) {
        RegDeleteValueA(hKey, valueName);
        RegCloseKey(hKey);
    }
}

static bool registerBteApp(const std::vector<std::string>& exts) {
    std::string exePath = getExePath();
    if (exePath.empty()) return false;

    const char* progId = "BTE.TextEditor";
    std::string openCmd = "\"" + exePath + "\" \"%1\"";

    writeRegString(HKEY_CURRENT_USER, "Software\\Classes\\BTE.TextEditor", NULL, "BTE Text Editor");
    writeRegString(HKEY_CURRENT_USER, "Software\\Classes\\BTE.TextEditor\\DefaultIcon", NULL, exePath + ",0");
    writeRegString(HKEY_CURRENT_USER, "Software\\Classes\\BTE.TextEditor\\shell\\open\\command", NULL, openCmd);

    writeRegString(HKEY_CURRENT_USER, "Software\\Microsoft\\Windows\\CurrentVersion\\App Paths\\bte.exe", NULL, exePath);

    writeRegString(HKEY_CURRENT_USER, "Software\\RegisteredApplications", "BTE", "Software\\BTE\\Capabilities");
    writeRegString(HKEY_CURRENT_USER, "Software\\BTE\\Capabilities", "ApplicationName", "BTE Text Editor");
    writeRegString(HKEY_CURRENT_USER, "Software\\BTE\\Capabilities", "ApplicationDescription", "Console text editor");

    for (size_t i = 0; i < exts.size(); ++i) {
        const std::string& ext = exts[i];
        if (ext.empty() || ext[0] != '.') continue;
        writeRegString(HKEY_CURRENT_USER, "Software\\BTE\\Capabilities\\FileAssociations", ext.c_str(), progId);
        std::string openWithKey = "Software\\Classes\\" + ext + "\\OpenWithProgids";
        writeRegString(HKEY_CURRENT_USER, openWithKey.c_str(), progId, "");
    }
    return true;
}

static bool unregisterBteApp(const std::vector<std::string>& exts) {
    const char* progId = "BTE.TextEditor";

    deleteKeyRecursive(HKEY_CURRENT_USER, "Software\\Classes\\BTE.TextEditor");
    deleteKeyRecursive(HKEY_CURRENT_USER, "Software\\BTE");
    deleteKeyRecursive(HKEY_CURRENT_USER, "Software\\Microsoft\\Windows\\CurrentVersion\\App Paths\\bte.exe");

    deleteValueIfPresent(HKEY_CURRENT_USER, "Software\\RegisteredApplications", "BTE");

    for (size_t i = 0; i < exts.size(); ++i) {
        const std::string& ext = exts[i];
        if (ext.empty() || ext[0] != '.') continue;
        std::string openWithKey = "Software\\Classes\\" + ext + "\\OpenWithProgids";
        deleteValueIfPresent(HKEY_CURRENT_USER, openWithKey.c_str(), progId);
    }
    return true;
}

int main(int argc, char* argv[]) {
    if (argc >= 2 && std::strcmp(argv[1], "--register") == 0) {
        std::vector<std::string> exts;
        if (argc == 2) {
            exts.push_back(".txt");
            exts.push_back(".log");
            exts.push_back(".cpp");
            exts.push_back(".c");
            exts.push_back(".h");
        } else {
            for (int i = 2; i < argc; ++i) exts.push_back(argv[i]);
        }
        bool ok = registerBteApp(exts);
        std::printf("%s\n", ok ? "Registered BTE Text Editor." : "Registration failed.");
        return ok ? 0 : 1;
    }
    if (argc >= 2 && std::strcmp(argv[1], "--unregister") == 0) {
        std::vector<std::string> exts;
        if (argc == 2) {
            exts.push_back(".txt");
            exts.push_back(".log");
            exts.push_back(".cpp");
            exts.push_back(".c");
            exts.push_back(".h");
        } else {
            for (int i = 2; i < argc; ++i) exts.push_back(argv[i]);
        }
        bool ok = unregisterBteApp(exts);
        std::printf("%s\n", ok ? "Unregistered BTE Text Editor." : "Unregister completed with warnings.");
        return ok ? 0 : 1;
    }
    Editor editor;
    return editor.run(argc, argv);
}
