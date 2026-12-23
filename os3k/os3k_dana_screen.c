#include "os3k.h"

/* Longest line that OS3K Dana lays out, and list widths in character cells. */
#define DANA_LINE       90
#define DANA_LIST_CELLS 62
#define NEO_ROWS        4
#define NEO_LIST_CELLS  40
#define LIST_MARGIN     4

static uint8_t Length(const char* text) {
    uint8_t n = 0;
    while(n < UINT8_MAX && text[n]) ++n;
    return n;
}

static uint8_t PutAt(uint8_t row, uint8_t col, const char* text) {
    SetCursor(row, col, CURSOR_MODE_HIDE);
    PutString(text);
    return col + Length(text);
}

static uint8_t LastRow(void) {
    return DanaIsPresent() ? DANA_SCREEN_ROWS : NEO_ROWS;
}

static Key_e NextKey(void) {
    KeyMod_e key;
    do {
        ScanKeyboard();
        while(!IsKeyReady()) ScanKeyboard();
        key = GetKey(false);
    } while(key & KEY_MOD_KEY_UP);
    return key & 0xFF;
}

void DanaScreenBegin(const char* title) {
    ClearScreen();
    DanaScreenSet(DANA_SCREEN_STANDARD);
    PutAt(1, 1, title);
}

static void DrawBody(const char* title, const char* line1, const char* line2) {
    bool dana = DanaIsPresent();
    uint8_t row = dana ? 4 : 2;
    uint8_t length = Length(line1);

    DanaScreenBegin(title);
    PutAt(row, 1, line1);
    if(!line2) return;
    if(dana && length && line1[length - 1] == '.' && length + 1 + Length(line2) <= DANA_LINE) {
        PutAt(row, length + 2, line2);
    } else {
        PutAt(row + 1, 1, line2);
    }
}

void DanaScreenProgress(const char* title, const char* line1, const char* line2) {
    DrawBody(title, line1, line2);
    DanaScreenSet(DANA_SCREEN_SHOW);
}

void DanaScreenMessage(const char* title, const char* line1, const char* line2) {
    Key_e key;
    DrawBody(title, line1, line2);
    PutAt(LastRow(), 1, "(Press enter to continue)");
    do {
        key = NextKey();
    } while(key != KEY_ENTER && key != KEY_ESC);
}

static bool Ask(const char* title, const char* line1, const char* line2,
                const char* verb, Key_e yes) {
    Key_e key;
    uint8_t row = LastRow(), col;
    bool dana = row == DANA_SCREEN_ROWS;

    DrawBody(title, line1, line2);
    if(dana) {
        col = PutAt(row, 1, yes == KEY_ENTER ? "(Press enter to " : "(Press S to ");
        col = PutAt(row, col, verb);
        PutAt(row, col, ")(Press esc to cancel)");
    } else {
        col = PutAt(row, 1, yes == KEY_ENTER ? "enter=" : "S=");
        col = PutAt(row, col, verb);
        PutAt(row, col, ", esc=cancel");
    }
    do {
        key = NextKey();
    } while(key != yes && key != KEY_ESC);
    return key == yes;
}

bool DanaScreenConfirm(const char* title, const char* line1, const char* line2,
                       const char* verb) {
    return Ask(title, line1, line2, verb, KEY_ENTER);
}

bool DanaScreenConfirmErase(const char* title, const char* line1, const char* line2,
                            const char* verb) {
    return Ask(title, line1, line2, verb, KEY_S);
}

int DanaScreenMenu(const char* title, const char* const* items, int count, int choice) {
    uint8_t last = LastRow();
    bool dana = last == DANA_SCREEN_ROWS;
    uint8_t cells = dana ? DANA_LIST_CELLS : NEO_LIST_CELLS;
    Key_e key;

    if(count < 1) return -1;
    if(choice < 0 || choice >= count) choice = 0;
    DanaScreenBegin(title);
    PutAt(last, 1, "(Press esc key to exit)");
    /* OS3K Dana keeps the hint's row out of a list that ends on the last one. */
    DialogInit(true, 2, dana ? last : last - 1, cells);
    DialogAddExitKey(KEY_ENTER);
    DialogAddExitKey(KEY_ESC);
    for(int i = 0; i < count; ++i) {
        uint8_t length = Length(items[i]);
        if(length > cells - LIST_MARGIN) length = cells - LIST_MARGIN;
        DialogAddItem(items[i], length, ' ', i, KEY_NONE, (size_t)-1);
    }
    DialogSetChoice(choice + 1);
    DialogDraw();
    key = DialogRun() & 0xFF;
    return key == KEY_ENTER ? DialogGetChoiceId() : -1;
}
