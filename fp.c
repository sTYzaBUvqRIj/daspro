#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <Windows.h>
#include <conio.h>
#else
#include <termios.h>
#include <unistd.h>
#include <sys/select.h>
#endif

#include <assert.h>
#include <ctype.h>
#include <stdint.h>
#include <stdio.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>

#pragma region Helper stuff

int clamp(int val, const int min, const int max)
{ return val < min ? min : val > max ? max : val; }
int rollingclamp(int val, const int min, const int max)
{
    if (min == max)
        return min;
    const int len = max - min + 1;
    if (val < min)
        return max - ((min - val - 1) % len);
    if (val > max)
        return min + ((val - max - 1) % len);
    return val;
}

#pragma endregion
#pragma region Console stuff

typedef enum _consoleattr
{
	cattr_reset = 0, cattr_bold, cattr_dim, cattr_italic, cattr_underline, cattr_blink, cattr_invert, cattr_hide,
	cattr_black = 30, cattr_red, cattr_green, cattr_yellow, cattr_blue, cattr_magenta, cattr_cyan, cattr_gray,
	cattr_dark_gray = 90, cattr_light_red, cattr_light_green, cattr_light_yellow, cattr_light_blue, cattr_light_magenta, cattr_light_cyan, cattr_white,
	cattr_bg_black = 40, cattr_bg_red, cattr_bg_green, cattr_bg_yellow, cattr_bg_blue, cattr_bg_magenta, cattr_bg_cyan, cattr_bg_gray,
	cattr_bg_dark_gray = 100, cattr_bg_light_red, cattr_bg_light_green, cattr_bg_light_yellow, cattr_bg_light_blue, cattr_bg_light_magenta, cattr_bg_light_cyan, cattr_bg_white,
} consoleattr;

void enableAnsi()
{
#if defined(_WIN32)
    HANDLE handle = GetStdHandle(STD_OUTPUT_HANDLE);
    DWORD mode = 0;
    if (GetConsoleMode(handle, &mode))
        SetConsoleMode(handle, mode | ENABLE_VIRTUAL_TERMINAL_PROCESSING);
#endif
}

void clearConsole()
{ fprintf(stdout, "\033[2J\033[H"); }

void setConsoleAttrs(const consoleattr* attrs)
{
	fprintf(stdout, "\033[");
	for (size_t i = 0; attrs[i] != cattr_reset; ++i) {
		if (i) fprintf(stdout, ";");
		fprintf(stdout, "%d", attrs[i]);
	}
	fprintf(stdout, "m");
}

void setConsoleAttr(const consoleattr attr)
{ fprintf(stdout, "\033[%dm", attr); }

void printAttrs(const consoleattr* attrs, const char* fmt, ...)
{
    setConsoleAttrs(attrs);
    va_list ap;
    va_start(ap, fmt); vfprintf(stdout, fmt, ap); va_end(ap);
    setConsoleAttr(cattr_reset);
}

void printAttr(const consoleattr attr, const char* fmt, ...)
{
    setConsoleAttr(attr);
    va_list ap;
    va_start(ap, fmt); vfprintf(stdout, fmt, ap); va_end(ap);
    setConsoleAttr(cattr_reset);
}

typedef enum _virtualkey
{
    vkey_enter = 13,
    vkey_esc = 27,
    vkey_left = 1000,
    vkey_up = 1001,
    vkey_right = 1002,
    vkey_down = 1003
} virtualkey;

void readLine(char* buf, const size_t size)
{
    fflush(stdout);
    if (!fgets(buf, (int)size, stdin)) {
        buf[0] = 0;
        return;
    }
    size_t len = strlen(buf);
    if (len > 0 && buf[len - 1] == '\n') {
        buf[len - 1] = 0;
        if (len > 1 && buf[len - 2] == '\r')
            buf[len - 2] = 0;
    } else {
        int ch;
        while ((ch = getchar()) != '\n' && ch != EOF);
    }
    for (char* k = buf; *k != 0; ++k)
        if (*k == '|') *k = '-';
}

int parseInt(const char* str, long long int* out)
{
    if (!str || str[0] == 0)
        return 0;
    char* end = NULL;
    long long val = strtoll(str, &end, 10);
    if (end == str || *end != 0 || val < 0)
        return 0;
    *out = val;
    return 1;
}

int readKey()
{
    fflush(stdout);
#if defined(_WIN32)
    int c = _getch();
    if (c == 0 || c == 224) {
        int code = _getch();
        if (code == 75) return vkey_left;
        if (code == 72) return vkey_up;
        if (code == 77) return vkey_right;
        if (code == 80) return vkey_down;
    }
    return isalnum(c) ? tolower(c) : c;
#else
    struct termios saved, raw;
    if (tcgetattr(STDIN_FILENO, &saved) != 0) return -1;
    raw = saved;
    raw.c_lflag &= ~(ICANON | ECHO);
    raw.c_cc[VMIN] = 1;
    raw.c_cc[VTIME] = 0;
    tcsetattr(STDIN_FILENO, TCSANOW, &raw);
    unsigned char c;
    int result = -1;
    if (read(STDIN_FILENO, &c, 1) == 1) {
        if (c == 0x1B) {
            fd_set fds; FD_ZERO(&fds); FD_SET(STDIN_FILENO, &fds);
            struct timeval tv = {0, 50000};
            unsigned char c2, c3;
            if (select(STDIN_FILENO + 1, &fds, NULL, NULL, &tv) > 0 &&
                read(STDIN_FILENO, &c2, 1) == 1 &&
                (c2 == '[' || c2 == 'O') &&
                read(STDIN_FILENO, &c3, 1) == 1) {
                switch (c3) {
                    case 'A': result = vkey_up;    break;
                    case 'B': result = vkey_down;  break;
                    case 'C': result = vkey_right; break;
                    case 'D': result = vkey_left;  break;
                }
            } else {
                result = 0x1B;
            }
        } else {
            if (c == '\n' || c == '\r')
                result = vkey_enter;
            else
                result = isalnum(c) ? tolower(c) : c;
        }
    }
    tcsetattr(STDIN_FILENO, TCSANOW, &saved);
    return result;
#endif
}

#pragma endregion
#pragma region Data stuff

typedef enum _itemtype
{
    itype_unknown = -1,
    itype_semen = 0,
    itype_cat,
    itype_keramik,
    itype_sanitasi,
    itype_elektronik,
    itype_count,
} itemtype;

const char* itemtypeToString(const itemtype it)
{
    switch (it) {
    case itype_semen: return "Semen";
    case itype_cat: return "Cat";
    case itype_keramik: return "Keramik";
    case itype_sanitasi: return "Sanitasi";
    case itype_elektronik: return "Elektronik";
    default: return "???";
    }
}

typedef struct _Item
{
    itemtype type;
    const char* nama;
    const char* deskripsi;
    long long int harga;
} Item;

typedef struct _ItemVector
{
    Item** item;
    size_t size;
    size_t capacity;
} ItemVector;

void reserveItemVector(ItemVector* vec, size_t newcap)
{
    if (!vec || newcap <= vec->capacity)
        return;
    if (!vec->item) {
        vec->item = (Item**)malloc(newcap * sizeof(Item*));
        vec->size = 0;
        vec->capacity = newcap;
    }
    else {
        const size_t oldcap = vec->capacity;
        Item** oldblock = vec->item;
        Item** newblock = (Item**)realloc(oldblock, newcap * sizeof(Item*));
        if (!newblock) {
            newblock = (Item**)malloc(newcap * sizeof(Item*));
            memcpy(newblock, oldblock, oldcap * sizeof(Item*));
            free(oldblock);
        }
        vec->item = newblock;
        vec->capacity = newcap;
    }
}

void pushItem(ItemVector* vec, Item* item)
{
    if (!vec)
        return;
    if (vec->size >= vec->capacity)
        reserveItemVector(vec, vec->capacity << 1);
    vec->item[vec->size++] = item;
}

void removeItem(ItemVector* vec, Item* item)
{
    if (!vec)
        return;
    for (size_t i = 0; i < vec->size; ++i) {
        if (vec->item[i] == item) {
            vec->item[i] = vec->item[--vec->size];
            break;
        }
    }
}

ItemVector* createItemVector()
{
    ItemVector* result = (ItemVector*)malloc(sizeof(ItemVector));
    if (!result)
        return NULL;
    result->item = NULL;
    result->size = 0;
    result->capacity = 0;
    reserveItemVector(result, 32);
    return result;
}

void destroyItemVector(ItemVector* vec)
{
    if (!vec)
        return;
    if (vec->item)
        free(vec->item);
    vec->item = NULL;
    vec->size = vec->capacity = 0;
    free(vec);
}


Item* createItem(const itemtype ty, const char* name, const char* desc, long long int harga)
{
    Item* i = (Item*)malloc(sizeof(Item));
    if (!i)
        return NULL;
    i->type = ty;
    i->nama = strdup(name);
    i->deskripsi = strdup(desc);
    i->harga = harga;
    return i;
}

void destroyItem(Item* i)
{
    if (i) {
        free((void*)i->nama);
        free((void*)i->deskripsi);
        free(i);
    }
}

ItemVector* items;
ItemVector* categorized[itype_count];

void tryLoad(const char* filepath)
{
    if (!items)
        return;
    
    FILE* file = fopen(filepath, "r");
    if (!file) {

        return;
    }

    char line[512];
    char kel[32];
    char nama[32];
    char desc[64];
    long long int harga;
    uint32_t hashed[itype_count];
    for (int i = 0; i < itype_count; ++i) {
        const char* dname = itemtypeToString(i);
        uint32_t hash = 0xDADADADAU;
        for (; *dname != 0; ++dname)
            hash = (hash ^ (uint8_t)tolower(*dname)) * 0x10001ED1;
        hashed[i] = hash;
    }
    while (fgets(line, sizeof(line), file)) {
        line[strcspn(line, "\r\n")] = '\0';
        if (strlen(line) == 0)
            continue;
        if (sscanf(line, "%31[^|]|%31[^|]|%63[^|]|%lld", kel, nama, desc, &harga) == 4) {
            const char* dname = kel;
            uint32_t hash = 0xDADADADAU;
            for (; *dname != 0; ++dname)
                hash = (hash ^ (uint8_t)tolower(*dname)) * 0x10001ED1;
            for (int i = 0; i < itype_count; ++i) {
                if (hashed[i] == hash) {
                    Item* item = createItem(i, nama, desc, harga);
                    pushItem(items, item);
                    pushItem(categorized[i], item);
                    break;
                }
            }    
        }
    }
    fclose(file);
}

void trySave(const char* filepath)
{
    FILE* file = fopen(filepath, "w");
    if (!file) {
        return;
    }
    for (size_t i = 0; i < items->size; ++i) {
        Item* data = items->item[i];
        fprintf(file, "%s|%s|%s|%lld\n", itemtypeToString(data->type), data->nama, data->deskripsi, data->harga);
    }
    fclose(file);
}


#pragma endregion
#pragma region Menu stuff 

typedef enum _menustate
{
    mstate_invalid = -1,
    mstate_selector = 0,
    mstate_insert,
    mstate_modify,
    mstate_delete,
    mstate_display,
    mstate_quit
} menustate;

int menuState = mstate_selector;
int lastKey = -1;

void showMenu()
{
    clearConsole();
    
    static const char* error = NULL;
    static const char* success = NULL;

    printAttr(cattr_bold, "=== Inventaris Toko Bangunan V1 ===\n");
    if (error) { printAttrs((consoleattr[]){ cattr_red, cattr_bold, cattr_reset }, "error: %s\n", error); error = NULL; }
    if (success) { printAttrs((consoleattr[]){ cattr_green, cattr_bold, cattr_reset }, "success: %s\n", success); success = NULL; }

    switch (menuState) {
    case mstate_selector: {
        static int selected = 0;
        
        static const char* menus[] = { "Tambah Data", "Ubah Data", "Hapus Data", "Tampilkan Data", "Keluar" };
        static const char menualias[] = { 't', 'u', 'h', 'l', 'k' };
        static const menustate menustates[] = { mstate_insert, mstate_modify, mstate_delete, mstate_display, mstate_quit };

        static_assert((sizeof(menus) / sizeof(menus[0])) == (sizeof(menualias) / sizeof(menualias[0])), "alias size mismatch");
        static_assert((sizeof(menus) / sizeof(menus[0])) == (sizeof(menustates) / sizeof(menustates[0])), "state size mismatch");
        
        const int menusize = (int)(sizeof(menus) / sizeof(menus[0]));
        
        selected = rollingclamp(selected, 0, menusize - 1);
        
        for (int i = 0; i < menusize; ++i)
            printAttrs((consoleattr[]){ i == selected ? cattr_green : cattr_white, cattr_bold, cattr_reset }, "[%c][ %s ]\n", toupper(menualias[i]), menus[i]);
        
        printAttr(cattr_bold, "\nW/Up S/Down untuk navigasi\n");
        printAttr(cattr_bold, "D/ENTER/Right untuk memilih kategori\n");
        printAttr(cattr_bold, "Q untuk quit\n");

        lastKey = readKey();
        if (lastKey == 'w' || lastKey == vkey_up)
            --selected;
        else if (lastKey == 's' || lastKey == vkey_down)
            ++selected;
        else if (lastKey == vkey_enter || lastKey == 'd' || lastKey == vkey_right)
            menuState = menustates[selected];
        else if (lastKey == 'q')
            menuState = mstate_invalid;
        else {
            for (int i = 0; i < menusize; ++i) {
                if (lastKey == menualias[i]) {
                    selected = i;
                    menuState = menustates[i];
                    break;
                }
            }
        }
    } break;
    case mstate_insert: {
        static int insertPage = 0;

        static int inputType = 0;
        static char inputNamaItem[32];
        static char inputDeskripsi[64];
        static char inputHarga_str[32];
        static long long int inputHarga = 0;
        
        printAttr(cattr_bold, "=== TAMBAH DATA ===\n");
        if (insertPage >= 1) printAttrs((consoleattr[]){ cattr_light_green, cattr_bold, cattr_reset }, "> Kategori: %s\n", itemtypeToString(inputType));
        if (insertPage >= 2) printAttrs((consoleattr[]){ cattr_light_green, cattr_bold, cattr_reset }, "> Nama: %s\n", inputNamaItem);
        if (insertPage >= 3) printAttrs((consoleattr[]){ cattr_light_green, cattr_bold, cattr_reset }, "> Deskripsi: %s\n", inputDeskripsi);
        if (insertPage >= 4) printAttrs((consoleattr[]){ cattr_light_green, cattr_bold, cattr_reset }, "> Harga: Rp. %lld\n", inputHarga);
        
        switch (insertPage) {
        case 0: {
            printAttr(cattr_bold, "Pilih kategori data:\n");
            
            inputType = rollingclamp(inputType, 0, itype_count - 1);
            for (int i = 0; i < itype_count; ++i)
                printAttrs((consoleattr[]){ i == inputType ? cattr_green : cattr_white, cattr_bold, cattr_reset }, "[ %s (%zu) ]\n", itemtypeToString(i), categorized[i]->size);
            
            printAttr(cattr_bold, "\nW/Up S/Down untuk navigasi\n");
            printAttr(cattr_bold, "D/ENTER/Right untuk memilih kategori\n");
            printAttr(cattr_bold, "A/ESC/Left untuk kembali\n");

            lastKey = readKey();
            if (lastKey == 'w' || lastKey == vkey_up)
                --inputType;
            else if (lastKey == 's' || lastKey == vkey_down)
                ++inputType;
            else if (lastKey == 'd' || lastKey == vkey_right || lastKey == vkey_enter)
                ++insertPage;
            else if (lastKey == vkey_esc || lastKey == 'a' || lastKey == vkey_left)
                menuState = mstate_selector;
        } break;
        case 1: {
            printAttr(cattr_bold, "Masukkan nama item: (tidak boleh kosong)\n");
            memset(inputNamaItem, 0, sizeof(inputNamaItem));
            
            readLine(inputNamaItem, 32);
            if (inputNamaItem[0] == 0) {
                error = "Nama item tidak boleh kosong!";
                insertPage = 0;
            }
            else {
                for (char* k = inputNamaItem; *k != 0; ++k)
                    if (*k == '|') *k = '-';
                ++insertPage;
            }
        } break;
        case 2: {
            printAttr(cattr_bold, "Masukkan deskripsi item:\n");
            memset(inputDeskripsi, 0, sizeof(inputDeskripsi));
            readLine(inputDeskripsi, 64);
            for (char* k = inputDeskripsi; *k != 0; ++k)
                if (*k == '|') *k = '-';
            ++insertPage;
        } break;
        case 3: {
            printAttr(cattr_bold, "Masukkan harga item:\n");
            memset(inputHarga_str, 0, sizeof(inputHarga_str));
            inputHarga = 0;
            
            readLine(inputHarga_str, 64);
            if (parseInt(inputHarga_str, &inputHarga) && inputHarga >= 0) {
                if (inputHarga_str[0] != 0 && !isdigit(inputHarga_str[0])) {
                    error = "Harga harus berupa bilangan positif!";
                    insertPage = 0;
                }
                else
                    ++insertPage;
            }
            else
                error = "Harga invalid!";
        } break;
        case 4: {
            printAttr(cattr_bold, "Finalisasi? [Y/N]\n");
            lastKey = readKey();
            if (lastKey == 'y' || lastKey == vkey_enter) {
                Item* item = createItem(inputType, inputNamaItem, inputDeskripsi, inputHarga);
                if (item) {
                    pushItem(items, item);
                    pushItem(categorized[inputType], item);
                    success = "Item berhasil ditambahkan!";
                }
                else
                    error = "Item gagal ditambahkan!";
            }
            insertPage = 0;
        } break;
        }
    } break;
    case mstate_modify:
    case mstate_delete:
    case mstate_display: {
        static int currentPage = 0;
        static int innerItem = 0;
        static int inputType = 0;
        static int modifyIndex = 0;
        static char inputNamaItem[32];
        static char inputDeskripsi[64];
        static char inputHarga_str[32];
        static long long int inputHarga = 0;

        printAttr(cattr_bold,
            menuState == mstate_modify ? "=== UBAH DATA ===\n"
                : menuState == mstate_display ? "=== TAMPILKAN DATA ===\n"
                : "=== HAPUS DATA ===\n");
        
        switch (currentPage) {
        case 0: {
            printAttr(cattr_bold, "Pilih kategori data:\n");

            inputType = rollingclamp(inputType, 0, itype_count);
            for (int i = 0; i < itype_count; ++i)
                printAttrs((consoleattr[]){ i == inputType ? cattr_green : cattr_white, cattr_bold, cattr_reset }, "[ %s (%zu) ]\n", itemtypeToString(i), categorized[i]->size);
            printAttrs((consoleattr[]){ itype_count == inputType ? cattr_green : cattr_white, cattr_bold, cattr_reset }, "[ Tampilkan semua data (%zu) ]\n", items->size);

            printAttr(cattr_bold, "\nW/Up S/Down untuk navigasi\n");
            printAttr(cattr_bold, "A/ESC/Left untuk kembali\n");
            printAttr(cattr_bold, "D/ENTER/Right untuk memilih kategori\n");

            lastKey = readKey();
            if (lastKey == 'w' || lastKey == vkey_up)
                --inputType;
            else if (lastKey == 's' || lastKey == vkey_down)
                ++inputType;
            else if (lastKey == 'd' || lastKey == vkey_right || lastKey == vkey_enter) {
                if (menuState == mstate_display)
                    currentPage = 4;
                else
                    ++currentPage;
            }
            else if (lastKey == vkey_esc || lastKey == 'a' || lastKey == vkey_left)
                menuState = mstate_selector;

        } break;
        case 1: {
            ItemVector* vec = inputType == itype_count ? items : categorized[inputType];
            const int pageCapacity = 30;
            if (vec->size == 0) {
                error = "Data kosong!";
                currentPage = 0;
                break;
            }

            const size_t pageSize = (vec->size + pageCapacity - 1) / pageCapacity;
            innerItem = clamp(innerItem, 0, vec->size - 1);
            const int innerPage = innerItem / pageCapacity;

            for (int i = 0; i < pageCapacity; ++i) {
                const int index = pageCapacity * innerPage + i;
                if (index >= vec->size)
                    break;
                Item* data = vec->item[index];
                printAttrs((consoleattr[]){ index == innerItem ? cattr_green : cattr_white, cattr_bold, cattr_reset }, "[%d][%s] %s (Rp. %lld)\n", index + 1, itemtypeToString(data->type), data->nama, data->harga);
            }

            printAttr(cattr_bold, "\nMenampilkan [%s] halaman [%d/%zu]\n", inputType == itype_count ? "Semua data" : itemtypeToString(inputType), innerPage + 1, pageSize);
            
            printAttr(cattr_bold, "W/Up S/Down untuk navigasi\n");
            printAttr(cattr_bold, "A/Left D/Right untuk berpindah halaman\n");
            
            printAttr(cattr_bold, "ESC untuk kembali\n");
            printAttr(cattr_bold, "ENTER untuk %s item\n", menuState == mstate_delete ? "menghapus" : "modifikasi");

            lastKey = readKey();
            if (lastKey == 'w' || lastKey == vkey_up)
                innerItem = rollingclamp(innerItem - 1, 0, vec->size - 1);
            else if (lastKey == 's' || lastKey == vkey_down)
                innerItem = rollingclamp(innerItem + 1, 0, vec->size - 1);
            else if (lastKey == 'd' || lastKey == vkey_right)
                innerItem += pageCapacity;
            else if (lastKey == 'a' || lastKey == vkey_left)
                innerItem -= pageCapacity;
            else if (lastKey == vkey_esc)
                currentPage = 0;
            else if (lastKey == vkey_enter) {
                if (menuState == mstate_delete) {
                    Item* data = vec->item[innerItem];
                    removeItem(items, data);
                    removeItem(categorized[data->type], data);
                    destroyItem(data);
                    success = "Item berhasil dihapus!";
                }
                else
                    ++currentPage;
            }

        } break;
        case 2: {
            ItemVector* vec = inputType == itype_count ? items : categorized[inputType];
            if (vec->size == 0) {
                currentPage = 0;
                break;
            }
            innerItem = clamp(innerItem, 0, vec->size - 1);
            Item* data = vec->item[innerItem];

            modifyIndex = rollingclamp(modifyIndex, 0, 2);

            printAttrs((consoleattr[]){ modifyIndex == 0 ? cattr_green : cattr_white, cattr_bold, cattr_reset }, "Ubah nama [ ");
            printAttr(cattr_bold, "%s", data->nama);
            printAttrs((consoleattr[]){ modifyIndex == 0 ? cattr_green : cattr_white, cattr_bold, cattr_reset }, " ]\n");

            printAttrs((consoleattr[]){ modifyIndex == 1 ? cattr_green : cattr_white, cattr_bold, cattr_reset }, "Ubah deskripsi [ ");
            printAttr(cattr_bold, "%s", data->deskripsi);
            printAttrs((consoleattr[]){ modifyIndex == 1 ? cattr_green : cattr_white, cattr_bold, cattr_reset }, " ]\n");
            
            printAttrs((consoleattr[]){ modifyIndex == 2 ? cattr_green : cattr_white, cattr_bold, cattr_reset }, "Ubah harga [ ");
            printAttr(cattr_bold, "Rp. %lld", data->harga);
            printAttrs((consoleattr[]){ modifyIndex == 2 ? cattr_green : cattr_white, cattr_bold, cattr_reset }, " ]\n");
            
            printAttr(cattr_bold, "\nW/Up S/Down untuk navigasi\n");
            printAttr(cattr_bold, "D/ENTER/Right untuk memilih\n");
            printAttr(cattr_bold, "A/ESC/Left untuk kembali\n");

            lastKey = readKey();
            if (lastKey == 'w' || lastKey == vkey_up)
                --modifyIndex;
            else if (lastKey == 's' || lastKey == vkey_down)
                ++modifyIndex;
            else if (lastKey == 'd' || lastKey == vkey_right || lastKey == vkey_enter)
                ++currentPage;
            else if (lastKey == vkey_esc || lastKey == 'a' || lastKey == vkey_left)
                --currentPage;
        } break;
        case 3: {
            ItemVector* vec = inputType == itype_count ? items : categorized[inputType];
            if (vec->size == 0) {
                currentPage = 0;
                break;
            }
            innerItem = clamp(innerItem, 0, vec->size - 1);
            Item* data = vec->item[innerItem];
            switch (modifyIndex) {
            case 0: {
                printAttr(cattr_bold, "nama item baru:\n");
                memset(inputNamaItem, 0, sizeof(inputNamaItem));
                
                fflush(stdout);
                fflush(stdin);
                scanf("%31[^\n]", inputNamaItem);
                
                if (inputNamaItem[0] == 0)
                    error = "Nama item tidak boleh kosong!";
                else {
                    for (char* k = inputNamaItem; *k != 0; ++k)
                        if (*k == '|') *k = '-';
                    if (data->nama)
                        free((void*)data->nama);
                    data->nama = strdup(inputNamaItem);
                    success = "Nama item berhasil diubah!";
                }
            } break;
            case 1: {
                printAttr(cattr_bold, "Deskripsi lama: %s\nDeskripsi baru:\n", data->deskripsi);
                memset(inputDeskripsi, 0, sizeof(inputDeskripsi));
                
                fflush(stdout);
                fflush(stdin);
                scanf("%63[^\n]", inputDeskripsi);
                
                for (char* k = inputDeskripsi; *k != 0; ++k)
                    if (*k == '|') *k = '-';
                if (data->deskripsi)
                    free((void*)data->deskripsi);
                data->deskripsi = strdup(inputDeskripsi);
                success = "Deskripsi berhasil diubah!";
            } break;
            case 2: {
                printAttr(cattr_bold, "Harga lama: Rp. %lld\nMasukkan harga item baru:\n", data->harga);
                memset(inputHarga_str, 0, sizeof(inputHarga_str));
                inputHarga = 0;
                fflush(stdout);
                fflush(stdin);
                scanf("%31[^\n]", inputHarga_str);

                inputHarga = strtoull(inputHarga_str, NULL, 10);
                if (inputHarga >= 0) {
                    if (inputHarga_str[0] != 0 && !isdigit(inputHarga_str[0]))
                        error = "Harga harus berupa bilangan bulat positif!";
                    else {
                        data->harga = inputHarga;
                        success = "Harga item berhasil diubah!";
                    }
                }
                else
                    error = "Harga tidak boleh bernilai negatif!";
            } break;
            }
            --currentPage;
        } break;
        case 4: {
            ItemVector* vec = inputType == itype_count ? items : categorized[inputType];
            const int pageCapacity = 30;
            if (vec->size == 0) {
                error = "Data kosong!";
                currentPage = 0;
                break;
            }
            
            const size_t pageSize = (vec->size + pageCapacity - 1) / pageCapacity;
            innerItem = clamp(innerItem, 0, vec->size - 1);
            const int innerPage = innerItem / pageCapacity;

            
            printAttrs((consoleattr[]){ cattr_black, cattr_bg_white, cattr_bold, cattr_reset }, "%-8.8s | %-10.10s | %-32.32s | %-64.64s | %-16.16s\n", "No", "Kategori", "Nama", "Deskripsi", "Harga");
            for (int i = 0; i < pageCapacity; ++i) {
                const int index = pageCapacity * innerPage + i;
                if (index >= vec->size)
                    break;
                Item* data = vec->item[index];
                printAttr(cattr_bold, "%-8d | %-10.10s | %-32.32s | %-64.64s | Rp. %lld\n", index + 1, itemtypeToString(data->type), data->nama, data->deskripsi, data->harga);
            }

            printAttr(cattr_bold, "\nMenampilkan [%s] halaman [%d/%zu]\n", inputType == itype_count ? "Semua data" : itemtypeToString(inputType), innerPage + 1, pageSize);

            printAttr(cattr_bold, "W/Up S/Down untuk berpindah halaman\n");
            printAttr(cattr_bold, "D/Right untuk ke halaman awal/akhir\n");
            printAttr(cattr_bold, "A/ESC/Left untuk kembali\n");

            lastKey = readKey();
            if (lastKey == 'w' || lastKey == vkey_up)
                innerItem -= pageCapacity;
            else if (lastKey == 's' || lastKey == vkey_down)
                innerItem += pageCapacity;
            else if (lastKey == 'd' || lastKey == vkey_right) {
                innerItem = vec->size - 1;
                if (innerPage >= (pageSize + 1) / 2)
                    innerItem = 0;
                else
                    innerItem = vec->size - 1;
            }
            else if (lastKey == vkey_esc || lastKey == 'a' || lastKey == vkey_left)
                currentPage = 0;
        } break;
        }
    } break;
    case mstate_quit: {
        menuState = mstate_invalid;
    } break;
    default: {

    } break;
    }

    if (lastKey == 3 || lastKey == 4)
        menuState = mstate_invalid;
}

#pragma endregion
#pragma region Entry point
char outbuf[1024 * 1024];
signed main(const int argc, const char* argv[])
{
    {
        setvbuf(stdout, outbuf, _IOFBF, sizeof(outbuf));
        enableAnsi();
        items = createItemVector();
        for (int i = 0; i < itype_count; ++i)
            categorized[i] = createItemVector();
        tryLoad("data.txt");
    }

    while (menuState != mstate_invalid)
        showMenu();
    
    {
        clearConsole();
        for (int i = 0; i < itype_count; ++i)
            destroyItemVector(categorized[i]);
        trySave("data.txt");
        for (int i = 0; i < items->size; ++i)
            destroyItem(items->item[i]);
        destroyItemVector(items);
    }

    return 0;
}
#pragma endregion
