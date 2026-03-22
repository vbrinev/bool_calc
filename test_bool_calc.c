#include <stdio.h>
#include <string.h>
#include "bool_calc_lib.h"

static int passed = 0, failed = 0;

/* Проверяет что упрощённая формула эквивалентна оригиналу на всех значениях. */
static void test_simp_equiv(const char *original, const char *simplified) {
    Node *n1 = parse(original);
    Node *n2 = parse(simplified);
    if (!n1 || !n2) {
        printf("  [FAIL] PARSE ERROR: %s  =>  %s\n", original, simplified);
        free_node(n1); free_node(n2); failed++; return;
    }

    int used[26] = {0};
    collect_vars(n1, used); collect_vars(n2, used);
    char vl[26]; int nv = 0;
    for (int i = 0; i < 26; i++) if (used[i]) vl[nv++] = 'A' + i;

    int vars[26] = {0}, ok = 1;
    int total = nv > 0 ? (1 << nv) : 1;
    for (int mask = 0; mask < total && ok; mask++) {
        for (int i = 0; i < nv; i++) vars[vl[i]-'A'] = (mask >> (nv-1-i)) & 1;
        if (eval(n1, vars) != eval(n2, vars)) ok = 0;
    }
    free_node(n1); free_node(n2);

    if (ok) { printf("  [OK]  simp %-28s  =>  %s\n", original, simplified); passed++; }
    else    { printf("  [FAIL] simp %-28s  =>  %s  (не эквивалентно!)\n", original, simplified); failed++; }
}

static void test_eval(const char *expr, int a, int b, int c, int expected) {
    Node *root = parse(expr);
    if (!root) { printf("  [FAIL] PARSE ERROR: %s\n", expr); failed++; return; }

    int vars[26] = {0};
    vars['A'-'A'] = a; vars['B'-'A'] = b; vars['C'-'A'] = c;
    int result = eval(root, vars);
    free_node(root);

    if (result == expected) {
        printf("  [OK]  %-32s A=%d B=%d C=%d => %d\n", expr, a, b, c, result);
        passed++;
    } else {
        printf("  [FAIL] %-32s A=%d B=%d C=%d => %d (ожидалось %d)\n",
               expr, a, b, c, result, expected);
        failed++;
    }
}

static void test_law(const char *name, const char *e1, const char *e2) {
    Node *n1 = parse(e1); if (!n1) { printf("  [FAIL] PARSE: %s\n", e1); failed++; return; }
    Node *n2 = parse(e2); if (!n2) { free_node(n1); printf("  [FAIL] PARSE: %s\n", e2); failed++; return; }

    int used[26] = {0};
    collect_vars(n1, used); collect_vars(n2, used);
    char vl[26]; int nv = 0;
    for (int i = 0; i < 26; i++) if (used[i]) vl[nv++] = 'A' + i;

    int vars[26] = {0}, ok = 1;
    for (int mask = 0; mask < (1 << nv) && ok; mask++) {
        for (int i = 0; i < nv; i++) vars[vl[i]-'A'] = (mask >> (nv-1-i)) & 1;
        if (eval(n1, vars) != eval(n2, vars)) ok = 0;
    }
    free_node(n1); free_node(n2);

    if (ok) { printf("  [OK]  %s\n", name); passed++; }
    else    { printf("  [FAIL] %s\n", name); failed++; }
}

static void test_parse_error(const char *expr) {
    Node *root = parse(expr);
    if (!root) { printf("  [OK]  Ошибка поймана: \"%s\"\n", expr); passed++; }
    else       { printf("  [FAIL] Ожидалась ошибка для: \"%s\"\n", expr); free_node(root); failed++; }
}

int main(void) {
    printf("=== Тесты bool_calc ===\n\n");

    printf("-- AND --\n");
    test_eval("A & B",       0,0,0, 0);
    test_eval("A & B",       0,1,0, 0);
    test_eval("A & B",       1,0,0, 0);
    test_eval("A & B",       1,1,0, 1);
    test_eval("A AND B",     1,1,0, 1);

    printf("\n-- OR --\n");
    test_eval("A | B",       0,0,0, 0);
    test_eval("A | B",       0,1,0, 1);
    test_eval("A | B",       1,0,0, 1);
    test_eval("A OR B",      1,1,0, 1);

    printf("\n-- NOT --\n");
    test_eval("!A",          0,0,0, 1);
    test_eval("!A",          1,0,0, 0);
    test_eval("NOT A",       0,0,0, 1);
    test_eval("!!A",         0,0,0, 0);
    test_eval("!!A",         1,0,0, 1);

    printf("\n-- XOR --\n");
    test_eval("A ^ B",       0,0,0, 0);
    test_eval("A ^ B",       0,1,0, 1);
    test_eval("A ^ B",       1,0,0, 1);
    test_eval("A ^ B",       1,1,0, 0);
    test_eval("A XOR B",     0,1,0, 1);
    test_eval("A ^ B ^ B",   1,1,0, 1); /* A^B^B = A */

    printf("\n-- Константы 0 и 1 --\n");
    test_eval("A & 0",       1,0,0, 0);
    test_eval("A & 1",       1,0,0, 1);
    test_eval("A | 0",       0,0,0, 0);
    test_eval("A | 1",       0,0,0, 1);
    test_eval("A ^ 1",       0,0,0, 1);
    test_eval("A ^ 1",       1,0,0, 0);
    test_eval("!1",          0,0,0, 0);
    test_eval("!0",          0,0,0, 1);

    printf("\n-- Приоритет и скобки --\n");
    test_eval("A & B | C",   1,0,1, 1);  /* (A&B)|C */
    test_eval("A & B | C",   1,0,0, 0);
    test_eval("A & (B | C)", 1,0,1, 1);
    test_eval("A & (B | C)", 1,0,0, 0);
    test_eval("A ^ B | A",   1,0,0, 1);  /* (A^B)|A */
    test_eval("!(A & B)",    1,1,0, 0);
    test_eval("!(A & B)",    1,0,0, 1);

    printf("\n-- Законы булевой алгебры --\n");
    test_law("Идемпотентность AND",  "A & A",         "A");
    test_law("Идемпотентность OR",   "A | A",         "A");
    test_law("Де Морган AND",        "!(A & B)",      "!A | !B");
    test_law("Де Морган OR",         "!(A | B)",      "!A & !B");
    test_law("Коммутативность AND",  "A & B",         "B & A");
    test_law("Коммутативность OR",   "A | B",         "B | A");
    test_law("Коммутативность XOR",  "A ^ B",         "B ^ A");
    test_law("Дистрибутивность",     "A & (B | C)",   "(A & B) | (A & C)");
    test_law("Ассоциативность AND",  "(A & B) & C",   "A & (B & C)");
    test_law("Ассоциативность OR",   "(A | B) | C",   "A | (B | C)");
    test_law("Двойное отрицание",    "!!A",           "A");
    test_law("XOR через OR/AND",     "A ^ B",         "(A | B) & !(A & B)");
    test_law("XOR инволюция",        "A ^ B ^ B",     "A");

    printf("\n-- Упрощение simp (проверка эквивалентности) --\n");
    test_simp_equiv("A & A",                    "A");
    test_simp_equiv("A | A",                    "A");
    test_simp_equiv("A & (A | B)",              "A");
    test_simp_equiv("(A & B) | (A & !B)",       "A");
    test_simp_equiv("(A & B) | (!A & B)",       "B");
    test_simp_equiv("!(A & B)",                 "!A | !B");
    test_simp_equiv("!(A | B)",                 "!A & !B");
    test_simp_equiv("A & (B | C)",              "(A & B) | (A & C)");
    test_simp_equiv("A | !A",                   "1");
    test_simp_equiv("A & !A",                   "0");
    test_simp_equiv("(A&B)|(A&!B)|(A&C)",       "A");
    test_simp_equiv("A ^ B",                    "(A & !B) | (!A & B)");

    printf("\n-- Обработка ошибок парсера (утечек не должно быть) --\n");
    test_parse_error("A &");
    test_parse_error("(A & B");
    test_parse_error("A $ B");
    test_parse_error("UNKNOWN");

    printf("\n=== Итог: %d OK, %d FAIL ===\n", passed, failed);
    return failed > 0 ? 1 : 0;
}
