#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include "bool_calc_lib.h"

// ============================================================
//  ТАБЛИЦА ИСТИННОСТИ
// ============================================================
static void truth_table(const char *src) {
    Node *root = parse(src);
    if (!root) return;

    int used[26] = {0};
    collect_vars(root, used);
    char varlist[26]; int nv = 0;
    for (int i = 0; i < 26; i++)
        if (used[i]) varlist[nv++] = 'A' + i;

    if (nv == 0) { printf("Нет переменных.\n\n"); free_node(root); return; }

    if (nv > 26) {
        printf("Слишком много переменных (макс 26)\n\n");
        free_node(root); return;
    }
    if (nv > 20)
        fprintf(stderr, "Предупреждение: %d переменных → %llu строк в таблице\n",
                nv, 1ULL << nv);

    int expr_w = (int)strlen(src);
    if (expr_w < 6) expr_w = 6;

    for (int i = 0; i < nv; i++) printf(" %c |", varlist[i]);
    printf(" %-*s\n", expr_w, src);
    for (int i = 0; i < nv * 4 + 1 + expr_w + 1; i++) putchar('-');
    putchar('\n');

    unsigned long long total = 1ULL << nv;
    int vars[26] = {0};
    for (unsigned long long mask = 0; mask < total; mask++) {
        for (int i = 0; i < nv; i++)
            vars[varlist[i]-'A'] = (int)((mask >> (nv-1-i)) & 1);
        for (int i = 0; i < nv; i++)
            printf(" %d |", vars[varlist[i]-'A']);
        printf(" %d\n", eval(root, vars));
    }

    printf("\nРазобранная: ");
    print_node(root);
    printf("\n\n");
    free_node(root);
}

// ============================================================
//  ПРОВЕРКА ЗАКОНА
// ============================================================
static void check_law(const char *e1, const char *e2) {
    Node *n1 = parse(e1); if (!n1) return;
    Node *n2 = parse(e2); if (!n2) { free_node(n1); return; }

    int used[26] = {0};
    collect_vars(n1, used);
    collect_vars(n2, used);
    char varlist[26]; int nv = 0;
    for (int i = 0; i < 26; i++)
        if (used[i]) varlist[nv++] = 'A' + i;

    int vars[26] = {0}, ok = 1;
    unsigned long long total = nv > 0 ? (1ULL << nv) : 1;
    for (unsigned long long mask = 0; mask < total && ok; mask++) {
        for (int i = 0; i < nv; i++)
            vars[varlist[i]-'A'] = (int)((mask >> (nv-1-i)) & 1);
        if (eval(n1, vars) != eval(n2, vars)) ok = 0;
    }

    printf("  [%s]  %s  [%s]\n\n", e1, ok ? "==" : "!=", e2);
    free_node(n1); free_node(n2);
}

// ============================================================
//  ТАВТОЛОГИЯ / ПРОТИВОРЕЧИЕ
// ============================================================
static void check_tautology(const char *src) {
    Node *root = parse(src); if (!root) return;

    int used[26] = {0};
    collect_vars(root, used);
    char varlist[26]; int nv = 0;
    for (int i = 0; i < 26; i++)
        if (used[i]) varlist[nv++] = 'A' + i;

    int vars[26] = {0}, all_true = 1, all_false = 1;
    unsigned long long total = nv > 0 ? (1ULL << nv) : 1;
    for (unsigned long long mask = 0; mask < total; mask++) {
        for (int i = 0; i < nv; i++)
            vars[varlist[i]-'A'] = (int)((mask >> (nv-1-i)) & 1);
        int r = eval(root, vars);
        if (r == 0) all_true  = 0;
        if (r == 1) all_false = 0;
    }
    free_node(root);

    if (all_true)       printf("  ТАВТОЛОГИЯ    — истинна при любых значениях\n\n");
    else if (all_false) printf("  ПРОТИВОРЕЧИЕ  — ложна при любых значениях\n\n");
    else                printf("  ВЫПОЛНИМА     — истинна при некоторых значениях\n\n");
}

// ============================================================
//  УПРОЩЕНИЕ: Куайн-МакКласки + метод Петрика
// ============================================================
typedef struct { unsigned val; unsigned dc; int used; } Impl;

#define QM_CAP 4096

static int qm_combine(Impl a, Impl b, Impl *out) {
    if (a.dc != b.dc) return 0;
    unsigned diff = (a.val ^ b.val) & ~a.dc;
    if (!diff || (diff & (diff - 1))) return 0;
    out->val = a.val & ~diff; out->dc = a.dc | diff; out->used = 0;
    return 1;
}

static int qm_covers(Impl imp, int minterm) {
    return ((unsigned)minterm & ~imp.dc) == (imp.val & ~imp.dc);
}

static void print_impl(Impl imp, const char *varlist, int nv) {
    int first = 1;
    for (int i = 0; i < nv; i++) {
        unsigned bit = 1u << (nv - 1 - i);
        if (imp.dc & bit) continue;
        if (!first) printf(" & ");
        if (!(imp.val & bit)) printf("!");
        printf("%c", varlist[i]);
        first = 0;
    }
    if (first) printf("1");
}

/* --- Метод Петрика (фикс #2) ---
   terms[] — список допустимых наборов прайм-импликантов (бitmask u64).
   Возвращает bitmask минимального набора.
   При np > 64 или взрыве таблицы: откат к жадному. */
typedef unsigned long long u64;

static int popcount64(u64 x) { int c=0; while(x){c++;x&=x-1;} return c; }

/* Компаратор для сортировки по popcount (по возрастанию). */
static int cmp_u64_pop(const void *a, const void *b) {
    return popcount64(*(const u64 *)a) - popcount64(*(const u64 *)b);
}

/* Поглощение: убирает доминируемые члены (A⊃B → убрать A).
   После сортировки по popcount меньшие элементы идут раньше —
   как только t[j] ⊆ t[i] (j < i), t[i] доминирован: ранний выход. */
static int absorb(u64 *t, int n) {
    qsort(t, n, sizeof(u64), cmp_u64_pop);
    int out = 0;
    for (int i = 0; i < n; i++) {
        int dominated = 0;
        for (int j = 0; j < i; j++) {          /* j < i, значит pop(j) ≤ pop(i) */
            if ((t[j] & t[i]) == t[j]) {        /* t[j] ⊆ t[i] */
                if (t[j] != t[i]) { dominated = 1; break; }
            }
        }
        if (!dominated) t[out++] = t[i];
    }
    return out;
}

#define MAX_SOP 8192

static u64 petrick(Impl *primes, int np,
                   int *minterms, int nm, int *covered) {
    if (np > 63) return 0; /* откат к жадному */

    /* Собираем непокрытые минтермы */
    int unc[256]; int nu = 0;
    for (int m = 0; m < nm; m++)
        if (!covered[m]) unc[nu++] = m;
    if (nu == 0) return 0;

    u64 *sop = malloc(sizeof(u64) * MAX_SOP);
    if (!sop) return 0;
    int sn = 0;

    /* Инициализируем из первого непокрытого минтерма */
    for (int p = 0; p < np; p++)
        if (qm_covers(primes[p], minterms[unc[0]]))
            if (sn < MAX_SOP) sop[sn++] = (1ULL << p);

    /* Умножаем на каждый следующий sum */
    for (int i = 1; i < nu; i++) {
        u64 sum = 0;
        for (int p = 0; p < np; p++)
            if (qm_covers(primes[p], minterms[unc[i]])) sum |= (1ULL << p);

        u64 *ns = malloc(sizeof(u64) * MAX_SOP);
        if (!ns) { free(sop); return 0; }
        int nn = 0;

        for (int t = 0; t < sn && nn < MAX_SOP - np; t++)
            for (int p = 0; p < np; p++)
                if (sum & (1ULL << p))
                    ns[nn++] = sop[t] | (1ULL << p);

        free(sop); sop = ns;
        sn = absorb(sop, nn);

        if (sn >= MAX_SOP) { /* взрыв → жадный */
            u64 best = sop[0]; int bc = popcount64(sop[0]);
            for (int k = 1; k < sn; k++) {
                int c = popcount64(sop[k]);
                if (c < bc) { bc = c; best = sop[k]; }
            }
            free(sop); return best;
        }
    }

    u64 best = sop[0]; int bc = popcount64(sop[0]);
    for (int k = 1; k < sn; k++) {
        int c = popcount64(sop[k]);
        if (c < bc) { bc = c; best = sop[k]; }
    }
    free(sop);
    return best;
}

static void simplify_formula(const char *src) {
    Node *root = parse(src); if (!root) return;

    int used[26] = {0};
    collect_vars(root, used);
    char varlist[26]; int nv = 0;
    for (int i = 0; i < 26; i++)
        if (used[i]) varlist[nv++] = 'A' + i;

    if (nv == 0) {
        int v[26] = {0};
        printf("Результат: %d\n\n", eval(root, v));
        free_node(root); return;
    }
    if (nv > 8) {
        printf("Слишком много переменных (макс 8)\n\n");
        free_node(root); return;
    }

    int total = 1 << nv, vars[26] = {0};
    int minterms[256]; int nm = 0;
    for (int mask = 0; mask < total; mask++) {
        for (int i = 0; i < nv; i++)
            vars[varlist[i]-'A'] = (mask >> (nv-1-i)) & 1;
        if (eval(root, vars)) minterms[nm++] = mask;
    }
    free_node(root);

    if (nm == 0)     { printf("Результат: 0  (противоречие)\n\n"); return; }
    if (nm == total) { printf("Результат: 1  (тавтология)\n\n");   return; }

    /* Строим простые импликанты (Q-M) — массивы на куче */
    Impl *cur    = calloc(QM_CAP, sizeof(Impl));
    Impl *nxt    = calloc(QM_CAP, sizeof(Impl));
    Impl *primes = calloc(QM_CAP, sizeof(Impl));
    int  *selected = calloc(QM_CAP, sizeof(int));
    if (!cur || !nxt || !primes || !selected) {
        printf("Нет памяти\n\n");
        free(cur); free(nxt); free(primes); free(selected);
        return;
    }

    int nc = 0, np = 0;
    for (int i = 0; i < nm; i++)
        cur[nc++] = (Impl){(unsigned)minterms[i], 0, 0};

    while (nc > 0) {
        int nn = 0;
        for (int i = 0; i < nc; i++) cur[i].used = 0;

        for (int i = 0; i < nc; i++)
            for (int j = i + 1; j < nc; j++) {
                Impl out;
                if (!qm_combine(cur[i], cur[j], &out)) continue;
                cur[i].used = cur[j].used = 1;
                int dup = 0;
                for (int k = 0; k < nn; k++)
                    if (nxt[k].val == out.val && nxt[k].dc == out.dc) { dup=1; break; }
                if (!dup && nn < QM_CAP) nxt[nn++] = out;
            }

        for (int i = 0; i < nc; i++) {
            if (cur[i].used) continue;
            int dup = 0;
            for (int k = 0; k < np; k++)
                if (primes[k].val == cur[i].val && primes[k].dc == cur[i].dc) { dup=1; break; }
            if (!dup && np < QM_CAP) primes[np++] = cur[i];
        }
        memcpy(cur, nxt, nn * sizeof(Impl));
        nc = nn;
    }
    free(cur); free(nxt);

    /* Существенные импликанты */
    int covered[256] = {0};

    for (int m = 0; m < nm; m++) {
        int cnt = 0, last = -1;
        for (int p = 0; p < np; p++)
            if (qm_covers(primes[p], minterms[m])) { cnt++; last = p; }
        if (cnt == 1) selected[last] = 1;
    }
    for (int p = 0; p < np; p++) {
        if (!selected[p]) continue;
        for (int m = 0; m < nm; m++)
            if (qm_covers(primes[p], minterms[m])) covered[m] = 1;
    }

    /* Метод Петрика для оставшихся */
    u64 petrick_mask = petrick(primes, np, minterms, nm, covered);
    for (int p = 0; p < np && p < 63; p++)
        if (petrick_mask & (1ULL << p)) selected[p] = 1;

    /* Обновляем covered[] после Петрика, чтобы жадный откат
       не тратил время на уже покрытые минтермы */
    for (int p = 0; p < np; p++)
        if (selected[p])
            for (int m = 0; m < nm; m++)
                if (qm_covers(primes[p], minterms[m])) covered[m] = 1;

    /* Жадный откат (если Петрика не хватило) */
    for (;;) {
        int all = 1;
        for (int m = 0; m < nm; m++) if (!covered[m]) { all=0; break; }
        if (all) break;

        int best = -1, best_cnt = 0;
        for (int p = 0; p < np; p++) {
            if (selected[p]) continue;
            int cnt = 0;
            for (int m = 0; m < nm; m++)
                if (!covered[m] && qm_covers(primes[p], minterms[m])) cnt++;
            if (cnt > best_cnt) { best_cnt = cnt; best = p; }
        }
        if (best < 0) break;
        selected[best] = 1;
        for (int m = 0; m < nm; m++)
            if (qm_covers(primes[best], minterms[m])) covered[m] = 1;
    }

    /* Вывод */
    printf("Исходная:   %s\n", src);
    printf("Упрощённая: ");
    int first = 1;
    for (int p = 0; p < np; p++) {
        if (!selected[p]) continue;
        if (!first) printf(" | ");
        print_impl(primes[p], varlist, nv);
        first = 0;
    }
    printf("\n\n");

    free(primes); free(selected);
}

// ============================================================
//  СПРАВКА И ЗАКОНЫ
// ============================================================
static void print_help(void) {
    printf(
        "Команды:\n"
        "  <формула>           — таблица истинности\n"
        "  check <f1> == <f2>  — проверить равенство двух формул\n"
        "  taut  <формула>     — тавтология / противоречие / выполнима\n"
        "  simp  <формула>     — упрощение (Куайн-МакКласки + Петрик)\n"
        "  laws                — встроенные законы булевой алгебры\n"
        "  help                — эта справка\n"
        "  exit                — выход\n\n"
        "Синтаксис:\n"
        "  Переменные: одиночные буквы A B C ...\n"
        "  Операции:   NOT/!   AND/&   OR/|   XOR/^\n"
        "  Константы:  0  1\n"
        "  Скобки:     ( )\n"
        "  Приоритет:  ! > & > ^ > |\n\n"
        "Примеры:\n"
        "  A & B | C\n"
        "  !(A & B)\n"
        "  A ^ B\n"
        "  check !(A & B) == !A | !B\n"
        "  simp A & (A | B)\n\n"
    );
}

static void print_laws(void) {
    typedef struct { const char *name, *l, *r; } Law;
    Law laws[] = {
        {"Идемпотентность AND",   "A & A",          "A"},
        {"Идемпотентность OR",    "A | A",          "A"},
        {"Де Морган AND",         "!(A & B)",       "!A | !B"},
        {"Де Морган OR",          "!(A | B)",       "!A & !B"},
        {"Коммутативность AND",   "A & B",          "B & A"},
        {"Коммутативность OR",    "A | B",          "B | A"},
        {"Коммутативность XOR",   "A ^ B",          "B ^ A"},
        {"Дистрибутивность",      "A & (B | C)",    "(A & B) | (A & C)"},
        {"Ассоциативность AND",   "(A & B) & C",    "A & (B & C)"},
        {"Ассоциативность OR",    "(A | B) | C",    "A | (B | C)"},
        {"Двойное отрицание",     "!!A",            "A"},
        {"XOR через OR/AND",      "A ^ B",          "(A | B) & !(A & B)"},
    };
    int n = sizeof(laws) / sizeof(laws[0]);
    printf("Законы булевой алгебры:\n\n");
    for (int i = 0; i < n; i++) {
        printf("  %-24s  ", laws[i].name);
        check_law(laws[i].l, laws[i].r);
    }
}

// ============================================================
//  POSIX --help / --version
// ============================================================
#ifndef BC_VERSION
#  define BC_VERSION "dev"   /* fallback при сборке без Makefile */
#endif

static void usage(const char *prog) {
    fprintf(stderr,
        "Использование: %s [ОПЦИИ] [ФОРМУЛА]\n"
        "\n"
        "Если ФОРМУЛА указана — выводит таблицу истинности и завершается.\n"
        "Без ФОРМУЛЫ запускается в интерактивном режиме.\n"
        "\n"
        "Опции:\n"
        "  -s, --simp   ФОРМУЛА    упростить формулу (Куайн-МакКласки)\n"
        "  -t, --taut   ФОРМУЛА    проверить тавтологию/противоречие\n"
        "  -c, --check  F1 == F2   проверить равенство двух формул\n"
        "  -l, --laws              показать законы булевой алгебры\n"
        "  -h, --help              показать эту справку и выйти\n"
        "  -V, --version           показать версию и выйти\n"
        "\n"
        "Синтаксис формул:\n"
        "  Переменные: одиночные буквы  A B C ...\n"
        "  Операции:   NOT/!   AND/&   OR/|   XOR/^\n"
        "  Константы:  0  1\n"
        "  Скобки:     ( )\n"
        "  Приоритет:  ! > & > ^ > |\n"
        "\n"
        "Примеры:\n"
        "  %s \"A & B\"\n"
        "  %s --simp \"A & (A | B)\"\n"
        "  %s --taut \"A | !A\"\n"
        "  %s --check \"!(A & B)\" == \"!A | !B\"\n"
        "  %s --laws\n",
        prog, prog, prog, prog, prog, prog);
}

// ============================================================
//  MAIN
// ============================================================
int main(int argc, char *argv[]) {
    /* --- разбор аргументов командной строки --- */
    for (int i = 1; i < argc; i++) {
        const char *a = argv[i];

        if (!strcmp(a, "-h") || !strcmp(a, "--help")) {
            usage(argv[0]); return 0;
        }
        if (!strcmp(a, "-V") || !strcmp(a, "--version")) {
            printf("bool_calc %s\n", BC_VERSION); return 0;
        }
        if (!strcmp(a, "-l") || !strcmp(a, "--laws")) {
            print_laws(); return 0;
        }
        if ((!strcmp(a, "-s") || !strcmp(a, "--simp")) && i + 1 < argc) {
            simplify_formula(argv[++i]); return 0;
        }
        if ((!strcmp(a, "-t") || !strcmp(a, "--taut")) && i + 1 < argc) {
            check_tautology(argv[++i]); return 0;
        }
        if ((!strcmp(a, "-c") || !strcmp(a, "--check")) && i + 3 < argc) {
            /* --check F1 == F2 */
            const char *f1 = argv[++i];
            if (strcmp(argv[++i], "==") != 0) {
                fprintf(stderr, "Ожидалось '==' между формулами\n"); return 1;
            }
            check_law(f1, argv[++i]); return 0;
        }
        /* нераспознанный флаг */
        if (a[0] == '-') {
            fprintf(stderr, "%s: неизвестная опция '%s'\n"
                            "Попробуйте '%s --help'\n", argv[0], a, argv[0]);
            return 1;
        }
        /* позиционный аргумент — формула */
        truth_table(a); return 0;
    }

    /* --- интерактивный режим --- */
    char line[512];
    printf("bool_calc %s  (введите 'help' для справки)\n\n", BC_VERSION);

    while (1) {
        printf("> ");
        fflush(stdout);
        if (!fgets(line, sizeof(line), stdin)) break;
        line[strcspn(line, "\n")] = 0;

        if (!strlen(line))         continue;
        if (!strcmp(line, "exit")) break;
        if (!strcmp(line, "help")) { print_help();  continue; }
        if (!strcmp(line, "laws")) { print_laws();  continue; }

        if (!strncmp(line, "simp ", 5))  { simplify_formula(line + 5);  continue; }
        if (!strncmp(line, "taut ", 5))  { check_tautology(line + 5);   continue; }

        if (!strncmp(line, "check ", 6)) {
            char *eq = strstr(line + 6, "==");
            if (!eq) { printf("Синтаксис: check <f1> == <f2>\n\n"); continue; }
            *eq = '\0';
            char *f1 = line + 6;
            char *f2 = eq + 2;
            char *end = f1 + strlen(f1) - 1;
            while (end >= f1 && isspace((unsigned char)*end)) *end-- = '\0';
            while (isspace((unsigned char)*f2)) f2++;
            check_law(f1, f2);
            continue;
        }

        truth_table(line);
    }

    return 0;
}
