#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <math.h>

#define TITLE_LEN       64
#define AUTHOR_LEN      48
#define NAME_LEN        48
#define INPUT_LEN       128
#define MAX_BORROW      3          /* max books one borrower may hold at once */
#define GENRE_COUNT     5
#define MIN_YEAR        1450
#define MAX_YEAR        2026
#define BOOKS_FILE      "books.txt"
#define BORROWERS_FILE  "borrowers.txt"

/* ---------- Enums ---------- */
enum Genre { FICTION, SCIENCE, HISTORY, TECHNOLOGY, OTHER };
enum BookStatus { AVAILABLE, BORROWED };
enum SortKey { SORT_TITLE = 1, SORT_AUTHOR, SORT_YEAR, SORT_ID };

static const char *genreNames[GENRE_COUNT] = {
    "Fiction", "Science", "History", "Technology", "Other"
};

/* ---------- Structs ---------- */
struct Book {
    int id;
    char title[TITLE_LEN];
    char author[AUTHOR_LEN];
    enum Genre genre;
    int year;
    enum BookStatus status;
    int borrowerId;             /* 0 = not borrowed */
    int timesBorrowed;
};

struct Borrower {
    int id;
    char name[NAME_LEN];
    int booksHeld;
};

struct Library {
    struct Book *books;          /* dynamic array (DMA) */
    int bookCount;
    int bookCap;
    struct Borrower *borrowers;  /* dynamic array (DMA) */
    int borrowerCount;
    int borrowerCap;
};

/* ======================================================================
 *  INPUT HELPERS
 * ====================================================================== */

/* Reads one line with fgets, strips newline and trims leading/trailing spaces. */
static void readLine(char *buf, int size)
{
    int len, start = 0, end, i;

    if (fgets(buf, size, stdin) == NULL) {
        printf("\nInput closed. Exiting.\n");
        exit(0);
    }
    len = (int)strlen(buf);
    while (len > 0 && (buf[len - 1] == '\n' || buf[len - 1] == '\r'))
        buf[--len] = '\0';

    while (buf[start] == ' ')            /* manual trim: left side */
        start++;
    end = len;
    while (end > start && buf[end - 1] == ' ')   /* manual trim: right side */
        end--;
    buf[end] = '\0';
    for (i = 0; i <= end - start; i++)   /* shift text to the front */
        buf[i] = buf[i + start];
}

/* Keeps asking until the user types a whole number between min and max. */
static int readInt(const char *prompt, int min, int max)
{
    char line[INPUT_LEN];
    int value = 0, ok;

    do {
        printf("%s [%d-%d]: ", prompt, min, max);
        readLine(line, sizeof line);
        ok = (sscanf(line, "%d", &value) == 1);
        if (!ok) {
            printf("  Please enter a whole number.\n");
        } else if (value < min || value > max) {
            printf("  Out of range.\n");
            ok = 0;
        }
    } while (!ok);
    return value;
}

/* Keeps asking until the text is non-empty and has no ';' (used as file separator). */
static void readText(const char *prompt, char *buf, int size)
{
    do {
        printf("%s: ", prompt);
        readLine(buf, size);
        if (strlen(buf) == 0) {
            printf("  This cannot be empty.\n");
        } else if (strchr(buf, ';') != NULL) {
            printf("  Please do not use the ';' character.\n");
            buf[0] = '\0';
        }
    } while (buf[0] == '\0');
}

/* ======================================================================
 *  STRING HELPERS
 * ====================================================================== */

static void toTitleCase(char *s)
{
    int i, startOfWord = 1;
    for (i = 0; s[i] != '\0'; i++) {
        if (isspace((unsigned char)s[i])) {
            startOfWord = 1;
        } else {
            s[i] = (char)(startOfWord ? toupper((unsigned char)s[i])
                                      : tolower((unsigned char)s[i]));
            startOfWord = 0;
        }
    }
}

/* Case-insensitive "does hay contain needle?" */
static int containsIgnoreCase(const char *hay, const char *needle)
{
    size_t h = strlen(hay), n = strlen(needle), i, j;
    if (n == 0)
        return 1;
    for (i = 0; i + n <= h; i++) {
        for (j = 0; j < n; j++) {
            if (toupper((unsigned char)hay[i + j]) != toupper((unsigned char)needle[j]))
                break;
        }
        if (j == n)
            return 1;
    }
    return 0;
}

/* Builds "Title by Author" using strcpy and strcat. */
static void makeLabel(const struct Book *b, char *out)
{
    strcpy(out, b->title);
    strcat(out, " by ");
    strcat(out, b->author);
}

/* ======================================================================
 *  DYNAMIC MEMORY & LOOKUPS
 * ====================================================================== */

static int growBooks(struct Library *lib)
{
    int newCap = lib->bookCap * 2;
    struct Book *tmp = realloc(lib->books, (size_t)newCap * sizeof *tmp);
    if (tmp == NULL)
        return 0;
    lib->books = tmp;
    lib->bookCap = newCap;
    return 1;
}

static int growBorrowers(struct Library *lib)
{
    int newCap = lib->borrowerCap * 2;
    struct Borrower *tmp = realloc(lib->borrowers, (size_t)newCap * sizeof *tmp);
    if (tmp == NULL)
        return 0;
    lib->borrowers = tmp;
    lib->borrowerCap = newCap;
    return 1;
}

static int findBookIndex(const struct Library *lib, int id)
{
    int i;
    for (i = 0; i < lib->bookCount; i++)
        if (lib->books[i].id == id)
            return i;
    return -1;
}

static int findBorrowerIndex(const struct Library *lib, int id)
{
    int i;
    for (i = 0; i < lib->borrowerCount; i++)
        if (lib->borrowers[i].id == id)
            return i;
    return -1;
}

/* Uses pointer arithmetic to walk the array and find the largest ID. */
static int nextBookId(const struct Library *lib)
{
    int maxId = 0;
    const struct Book *p;
    for (p = lib->books; p < lib->books + lib->bookCount; p++)
        if (p->id > maxId)
            maxId = p->id;
    return maxId + 1;
}

/* Linear search: stores matching indexes in hits[], returns how many matched. */
static int searchBooks(const struct Book *books, int n, const char *key, int hits[])
{
    int i, count = 0;
    for (i = 0; i < n; i++) {
        if (containsIgnoreCase(books[i].title, key) || containsIgnoreCase(books[i].author, key))
            hits[count++] = i;
    }
    return count;
}

/* ======================================================================
 *  SORTING (pointer-to-function comparators)
 * ====================================================================== */

static int cmpTitle(const struct Book *a, const struct Book *b)  { return strcmp(a->title, b->title); }
static int cmpAuthor(const struct Book *a, const struct Book *b) { return strcmp(a->author, b->author); }
static int cmpYear(const struct Book *a, const struct Book *b)   { return a->year - b->year; }
static int cmpId(const struct Book *a, const struct Book *b)     { return a->id - b->id; }

/* Bubble sort; the comparator is passed as a function pointer. */
static void sortBooks(struct Book *books, int n,
                      int (*cmp)(const struct Book *, const struct Book *))
{
    int i, j, swapped;
    struct Book tmp;

    for (i = 0; i < n - 1; i++) {
        swapped = 0;
        for (j = 0; j < n - 1 - i; j++) {
            if (cmp(&books[j], &books[j + 1]) > 0) {
                tmp = books[j];
                books[j] = books[j + 1];
                books[j + 1] = tmp;
                swapped = 1;
            }
        }
        if (!swapped)
            break;
    }
}

/* ======================================================================
 *  DISPLAY
 * ====================================================================== */

static void printBookHeader(void)
{
    printf("\n%-4s %-28s %-20s %-11s %-6s %-10s %s\n",
           "ID", "Title", "Author", "Genre", "Year", "Status", "Borrower");
    printf("%-4s %-28s %-20s %-11s %-6s %-10s %s\n",
           "----", "----------------------------", "--------------------",
           "-----------", "------", "----------", "--------");
}

static void printBookRow(const struct Book *p)
{
    char who[12] = "-";
    if (p->borrowerId != 0)
        snprintf(who, sizeof who, "#%d", p->borrowerId);
    printf("%-4d %-28.28s %-20.20s %-11s %-6d %-10s %s\n",
           p->id, p->title, p->author, genreNames[p->genre], p->year,
           p->status == AVAILABLE ? "Available" : "Borrowed", who);
}

/* Pointer walk over the whole array. */
static void displayBooks(const struct Book *books, int n)
{
    const struct Book *p;
    if (n == 0) {
        printf("No books in the library yet.\n");
        return;
    }
    printBookHeader();
    for (p = books; p < books + n; p++)
        printBookRow(p);
    printf("Total: %d book(s)\n", n);
}

static void listBorrowers(const struct Library *lib)
{
    int i;
    if (lib->borrowerCount == 0) {
        printf("No borrowers registered yet.\n");
        return;
    }
    printf("\n%-6s %-30s %s\n", "ID", "Name", "Books held");
    for (i = 0; i < lib->borrowerCount; i++)
        printf("%-6d %-30s %d\n", lib->borrowers[i].id,
               lib->borrowers[i].name, lib->borrowers[i].booksHeld);
}

/* ======================================================================
 *  MAIN FEATURES
 * ====================================================================== */

static void addBook(struct Library *lib)
{
    struct Book *b;
    int i, g;

    if (lib->bookCount == lib->bookCap && !growBooks(lib)) {
        printf("Out of memory - cannot add more books.\n");
        return;
    }
    b = &lib->books[lib->bookCount];
    b->id = nextBookId(lib);

    readText("Book title", b->title, TITLE_LEN);
    toTitleCase(b->title);
    readText("Author name", b->author, AUTHOR_LEN);
    toTitleCase(b->author);

    printf("Genres:\n");
    for (i = 0; i < GENRE_COUNT; i++)
        printf("  %d. %s\n", i + 1, genreNames[i]);
    g = readInt("Choose genre", 1, GENRE_COUNT);
    b->genre = (enum Genre)(g - 1);

    b->year = readInt("Publication year", MIN_YEAR, MAX_YEAR);
    b->status = AVAILABLE;
    b->borrowerId = 0;
    b->timesBorrowed = 0;
    lib->bookCount++;
    printf("Book added with ID %d.\n", b->id);
}

static void searchMenu(const struct Library *lib)
{
    char key[INPUT_LEN];
    int *hits, found, i;

    if (lib->bookCount == 0) {
        printf("No books yet.\n");
        return;
    }
    readText("Search by title or author", key, INPUT_LEN);

    hits = malloc(sizeof *hits * (size_t)lib->bookCount);   /* DMA for results */
    if (hits == NULL) {
        printf("Out of memory.\n");
        return;
    }
    found = searchBooks(lib->books, lib->bookCount, key, hits);
    if (found == 0) {
        printf("No matches for \"%s\".\n", key);
    } else {
        printBookHeader();
        for (i = 0; i < found; i++)
            printBookRow(&lib->books[hits[i]]);
        printf("%d match(es) found.\n", found);
    }
    free(hits);
}

static void sortMenu(struct Library *lib)
{
    int (*cmp)(const struct Book *, const struct Book *) = NULL;
    int choice;

    if (lib->bookCount == 0) {
        printf("No books to sort.\n");
        return;
    }
    printf("Sort by: 1. Title   2. Author   3. Year   4. ID\n");
    choice = readInt("Choose", 1, 4);

    switch ((enum SortKey)choice) {
    case SORT_TITLE:  cmp = cmpTitle;  break;
    case SORT_AUTHOR: cmp = cmpAuthor; break;
    case SORT_YEAR:   cmp = cmpYear;   break;
    case SORT_ID:     cmp = cmpId;     break;
    }
    sortBooks(lib->books, lib->bookCount, cmp);
    printf("Books sorted.\n");
    displayBooks(lib->books, lib->bookCount);
}

static void registerBorrower(struct Library *lib)
{
    struct Borrower *w;
    int i, maxId = 0;

    if (lib->borrowerCount == lib->borrowerCap && !growBorrowers(lib)) {
        printf("Out of memory - cannot register more borrowers.\n");
        return;
    }
    for (i = 0; i < lib->borrowerCount; i++)
        if (lib->borrowers[i].id > maxId)
            maxId = lib->borrowers[i].id;

    w = &lib->borrowers[lib->borrowerCount];
    w->id = maxId + 1;
    readText("Borrower name", w->name, NAME_LEN);
    toTitleCase(w->name);
    w->booksHeld = 0;
    lib->borrowerCount++;
    printf("Borrower registered with ID %d.\n", w->id);
}

static void borrowBook(struct Library *lib)
{
    struct Book *b;
    struct Borrower *w;
    char label[TITLE_LEN + AUTHOR_LEN + 8];
    int bi, wi, bookId, borrowerId;

    if (lib->bookCount == 0 || lib->borrowerCount == 0) {
        printf("You need at least one book and one registered borrower.\n");
        return;
    }
    bookId = readInt("Book ID", 1, 100000);
    bi = findBookIndex(lib, bookId);

    if (bi < 0) {
        printf("No book found with ID %d.\n", bookId);
    } else if (lib->books[bi].status == BORROWED) {
        printf("Sorry, this book is already borrowed (borrower #%d).\n",
               lib->books[bi].borrowerId);
    } else {
        borrowerId = readInt("Borrower ID", 1, 100000);
        wi = findBorrowerIndex(lib, borrowerId);
        if (wi < 0) {
            printf("Borrower not found. Register the borrower first.\n");
        } else if (lib->borrowers[wi].booksHeld >= MAX_BORROW) {
            printf("Borrowing limit reached (%d books per borrower).\n", MAX_BORROW);
        } else {
            b = &lib->books[bi];
            w = &lib->borrowers[wi];
            b->status = BORROWED;
            b->borrowerId = w->id;
            b->timesBorrowed++;
            w->booksHeld++;
            makeLabel(b, label);
            printf("'%s' borrowed by %s.\n", label, w->name);
        }
    }
}

static void returnBook(struct Library *lib)
{
    struct Book *b;
    int bi, wi, bookId;

    if (lib->bookCount == 0) {
        printf("No books yet.\n");
        return;
    }
    bookId = readInt("Book ID to return", 1, 100000);
    bi = findBookIndex(lib, bookId);

    if (bi < 0) {
        printf("No book found with ID %d.\n", bookId);
    } else if (lib->books[bi].status == AVAILABLE) {
        printf("This book is not currently borrowed.\n");
    } else {
        b = &lib->books[bi];
        wi = findBorrowerIndex(lib, b->borrowerId);
        if (wi >= 0 && lib->borrowers[wi].booksHeld > 0)
            lib->borrowers[wi].booksHeld--;
        printf("'%s' has been returned.\n", b->title);
        b->status = AVAILABLE;
        b->borrowerId = 0;
    }
}

/* ======================================================================
 *  REPORTS: 1D array, 2D array, arrays passed to functions
 * ====================================================================== */

/* Fills counts[] (1D) with books per genre; returns how many genres are used. */
static int countGenres(const struct Book *books, int n, int counts[GENRE_COUNT])
{
    int i, distinct = 0;
    for (i = 0; i < GENRE_COUNT; i++)
        counts[i] = 0;
    for (i = 0; i < n; i++)
        counts[books[i].genre]++;
    for (i = 0; i < GENRE_COUNT; i++)
        if (counts[i] > 0)
            distinct++;
    return distinct;
}

/* Fills matrix[genre][0] = available, matrix[genre][1] = borrowed (2D array). */
static void genreStatusMatrix(const struct Book *books, int n, int matrix[GENRE_COUNT][2])
{
    int i, g;
    for (g = 0; g < GENRE_COUNT; g++) {
        matrix[g][0] = 0;
        matrix[g][1] = 0;
    }
    for (i = 0; i < n; i++) {
        g = books[i].genre;
        if (books[i].status == AVAILABLE)
            matrix[g][0]++;
        else
            matrix[g][1]++;
    }
}

static void inventoryReport(const struct Library *lib)
{
    int genreCounts[GENRE_COUNT];   /* 1D array */
    int matrix[GENRE_COUNT][2];     /* 2D array */
    int colTotals[2] = {0, 0};
    int i, j, distinct;

    if (lib->bookCount == 0) {
        printf("No books yet.\n");
        return;
    }
    distinct = countGenres(lib->books, lib->bookCount, genreCounts);
    genreStatusMatrix(lib->books, lib->bookCount, matrix);

    printf("\n%-12s %6s %10s %10s\n", "Genre", "Total", "Available", "Borrowed");
    for (i = 0; i < GENRE_COUNT; i++) {
        printf("%-12s %6d %10d %10d\n", genreNames[i], genreCounts[i],
               matrix[i][0], matrix[i][1]);
        for (j = 0; j < 2; j++)             /* nested loop over the 2D array */
            colTotals[j] += matrix[i][j];
    }
    printf("%-12s %6d %10d %10d\n", "TOTAL", colTotals[0] + colTotals[1],
           colTotals[0], colTotals[1]);
    printf("Genres in use: %d of %d\n", distinct, GENRE_COUNT);
}

/* Mean and standard deviation of publication years (math.h). Results via pointers. */
static void yearStats(const struct Book *books, int n, double *mean, double *stdDev)
{
    double sum = 0.0, sqSum = 0.0, diff;
    int i;

    for (i = 0; i < n; i++)
        sum += books[i].year;
    *mean = sum / n;
    for (i = 0; i < n; i++) {
        diff = books[i].year - *mean;
        sqSum += diff * diff;
    }
    *stdDev = sqrt(sqSum / n);
}

/* Prints the year statistics report. */
static void yearStatsReport(const struct Library *lib)
{
    double mean = 0.0, sd = 0.0;

    if (lib->bookCount == 0) {
        printf("No books yet.\n");
        return;
    }
    yearStats(lib->books, lib->bookCount, &mean, &sd);
    printf("Average publication year : %.1f\n", mean);
    printf("Spread of years (std dev): %.2f years\n", sd);
}

/* ======================================================================
 *  FILE HANDLING (fopen, fprintf, fscanf, fclose)
 * ====================================================================== */

static int saveBooks(const struct Library *lib)
{
    FILE *fp = fopen(BOOKS_FILE, "w");
    int i;

    if (fp == NULL) {
        perror(BOOKS_FILE);
        return 0;
    }
    for (i = 0; i < lib->bookCount; i++) {
        const struct Book *b = &lib->books[i];
        fprintf(fp, "%d;%s;%s;%d;%d;%d;%d;%d\n", b->id, b->title, b->author,
                (int)b->genre, b->year, (int)b->status, b->borrowerId,
                b->timesBorrowed);
    }
    fclose(fp);
    return 1;
}

static int loadBooks(struct Library *lib)
{
    FILE *fp = fopen(BOOKS_FILE, "r");
    struct Book b;
    int g, s, count = 0;

    if (fp == NULL)
        return 0;
    while (fscanf(fp, "%d;%63[^;];%47[^;];%d;%d;%d;%d;%d\n",
                  &b.id, b.title, b.author, &g, &b.year, &s,
                  &b.borrowerId, &b.timesBorrowed) == 8) {
        b.genre = (enum Genre)g;
        b.status = (enum BookStatus)s;
        if (lib->bookCount == lib->bookCap && !growBooks(lib))
            break;
        lib->books[lib->bookCount++] = b;
        count++;
    }
    fclose(fp);
    return count;
}

static int saveBorrowers(const struct Library *lib)
{
    FILE *fp = fopen(BORROWERS_FILE, "w");
    int i;

    if (fp == NULL) {
        perror(BORROWERS_FILE);
        return 0;
    }
    for (i = 0; i < lib->borrowerCount; i++)
        fprintf(fp, "%d;%s;%d\n", lib->borrowers[i].id,
                lib->borrowers[i].name, lib->borrowers[i].booksHeld);
    fclose(fp);
    return 1;
}

static int loadBorrowers(struct Library *lib)
{
    FILE *fp = fopen(BORROWERS_FILE, "r");
    struct Borrower w;
    int count = 0;

    if (fp == NULL)
        return 0;
    while (fscanf(fp, "%d;%47[^;];%d\n", &w.id, w.name, &w.booksHeld) == 3) {
        if (lib->borrowerCount == lib->borrowerCap && !growBorrowers(lib))
            break;
        lib->borrowers[lib->borrowerCount++] = w;
        count++;
    }
    fclose(fp);
    return count;
}

static void saveAll(const struct Library *lib)
{
    if (saveBooks(lib) && saveBorrowers(lib))
        printf("Saved to %s and %s.\n", BOOKS_FILE, BORROWERS_FILE);
    else
        printf("Save failed!\n");
}

/* ======================================================================
 *  MENU & MAIN
 * ====================================================================== */

static void printMenu(void)
{
    printf("\n========== LIBRARY MANAGEMENT SYSTEM ==========\n");
    printf(" 1. Add a book\n");
    printf(" 2. Search books (title / author)\n");
    printf(" 3. Display all books\n");
    printf(" 4. Sort books\n");
    printf(" 5. Register a borrower\n");
    printf(" 6. Borrow a book\n");
    printf(" 7. Return a book\n");
    printf(" 8. List borrowers\n");
    printf(" 9. Inventory report (genre x status)\n");
    printf("10. Publication year statistics (math.h)\n");
    printf("11. Save to file\n");
    printf(" 0. Save and exit\n");
    printf("===============================================\n");
}

int main(void)
{
    struct Library lib;
    int initialCap, choice, loaded;

    printf("=== Library Management System ===\n");
    initialCap = readInt("Initial book capacity (sets the dynamic array size)", 1, 1000);

    lib.books = calloc((size_t)initialCap, sizeof *lib.books);   /* DMA */
    lib.borrowers = calloc(10, sizeof *lib.borrowers);           /* DMA */
    if (lib.books == NULL || lib.borrowers == NULL) {
        fprintf(stderr, "Memory allocation failed.\n");
        free(lib.books);
        free(lib.borrowers);
        return EXIT_FAILURE;
    }
    lib.bookCap = initialCap;
    lib.bookCount = 0;
    lib.borrowerCap = 10;
    lib.borrowerCount = 0;

    loaded = loadBooks(&lib);
    loadBorrowers(&lib);
    printf("Loaded %d book(s) and %d borrower(s) from file.\n",
           loaded, lib.borrowerCount);

    do {
        printMenu();
        choice = readInt("Choose an option", 0, 11);

        switch (choice) {
        case 1:  addBook(&lib);           break;
        case 2:  searchMenu(&lib);        break;
        case 3:  displayBooks(lib.books, lib.bookCount); break;
        case 4:  sortMenu(&lib);          break;
        case 5:  registerBorrower(&lib);  break;
        case 6:  borrowBook(&lib);        break;
        case 7:  returnBook(&lib);        break;
        case 8:  listBorrowers(&lib);     break;
        case 9:  inventoryReport(&lib);   break;
        case 10: yearStatsReport(&lib);   break;
        case 11: saveAll(&lib);           break;
        case 0:  saveAll(&lib);
                 printf("Thank you, CTUnian! Goodbye!\n");
                 break;
        default:
            break;
        }
    } while (choice != 0);

    free(lib.books);
    free(lib.borrowers);
    return EXIT_SUCCESS;
}
