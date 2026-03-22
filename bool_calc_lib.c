#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <setjmp.h>
#include "bool_calc_lib.h"

// ============================================================
//  КОНТЕКСТ ПАРСЕРА  (локальный в parse(), не глобальный)
//
//  Передаётся через Lexer во все внутренние функции.
//  Это делает parse() реентерабельной: два независимых вызова
//  parse() из разных потоков используют разные ParseCtx.
// ============================================================
typedef struct RegEntry { Node *node; struct RegEntry *next; } RegEntry;

typedef struct {
    jmp_buf   jmp;   /* точка возврата при ошибке              */
    RegEntry *list;  /* список выделенных узлов для очистки    */
} ParseCtx;

static void ctx_reg_add(ParseCtx *ctx, Node *n) {
    RegEntry *e = malloc(sizeof(RegEntry));
    if (!e) { fprintf(stderr, "Out of memory\n"); exit(1); }
    e->node = n;
    e->next = ctx->list;
    ctx->list = e;
}

/* Освобождает все зарегистрированные узлы (путь ошибки). */
static void ctx_free_all(ParseCtx *ctx) {
    RegEntry *e = ctx->list;
    while (e) {
        RegEntry *next = e->next;
        free(e->node);
        free(e);
        e = next;
    }
    ctx->list = NULL;
}

/* Снимает регистрацию после успешного разбора
   (узлы переходят во владение вызывающего). */
static void ctx_clear(ParseCtx *ctx) {
    RegEntry *e = ctx->list;
    while (e) { RegEntry *next = e->next; free(e); e = next; }
    ctx->list = NULL;
}

// ============================================================
//  ЛЕКСЕР
//  Содержит указатель на ParseCtx — он протаскивается
//  через все функции парсера.
// ============================================================
typedef struct {
    const char *input;
    int         pos;
    Token       current;
    ParseCtx   *ctx;    /* ← контекст парсера, не глобальный */
} Lexer;

static void parse_error(Lexer *l, const char *msg) {
    fprintf(stderr, "Ошибка: %s\n", msg);
    ctx_free_all(l->ctx);
    longjmp(l->ctx->jmp, 1);
}

static Token next_token(Lexer *l) {
    while (isspace((unsigned char)l->input[l->pos])) l->pos++;
    char c = l->input[l->pos];
    if (c == '\0') return (Token){TOK_EOF,    0};
    if (c == '(')  { l->pos++; return (Token){TOK_LPAREN, 0}; }
    if (c == ')')  { l->pos++; return (Token){TOK_RPAREN, 0}; }
    if (c == '&')  { l->pos++; return (Token){TOK_AND,    0}; }
    if (c == '|')  { l->pos++; return (Token){TOK_OR,     0}; }
    if (c == '^')  { l->pos++; return (Token){TOK_XOR,    0}; }
    if (c == '!')  { l->pos++; return (Token){TOK_NOT,    0}; }
    if (c == '0' || c == '1') { l->pos++; return (Token){TOK_CONST, c - '0'}; }
    if (isalpha((unsigned char)c)) {
        char buf[16] = {0}; int i = 0;
        while (isalpha((unsigned char)l->input[l->pos]) && i < 15)
            buf[i++] = toupper((unsigned char)l->input[l->pos++]);
        if (!strcmp(buf, "AND")) return (Token){TOK_AND, 0};
        if (!strcmp(buf, "OR"))  return (Token){TOK_OR,  0};
        if (!strcmp(buf, "XOR")) return (Token){TOK_XOR, 0};
        if (!strcmp(buf, "NOT")) return (Token){TOK_NOT, 0};
        if (strlen(buf) == 1)   return (Token){TOK_VAR, buf[0]};
        char msg[64];
        snprintf(msg, sizeof(msg), "неизвестный токен: %s", buf);
        parse_error(l, msg);
    }
    char msg[64];
    snprintf(msg, sizeof(msg), "неожиданный символ: '%c'", c);
    parse_error(l, msg);
    return (Token){TOK_EOF, 0}; /* недостижимо */
}

static void  lexer_init(Lexer *l, const char *s, ParseCtx *ctx) {
    l->input = s; l->pos = 0; l->ctx = ctx; l->current = next_token(l);
}
static Token lpeek(Lexer *l)    { return l->current; }
static Token lconsume(Lexer *l) { Token t = l->current; l->current = next_token(l); return t; }

// ============================================================
//  ПАРСЕР (рекурсивный спуск)
//  expr     = xor_expr (OR  xor_expr)*
//  xor_expr = term     (XOR term)*
//  term     = factor   (AND factor)*
//  factor   = NOT factor | '(' expr ')' | VAR | CONST
// ============================================================
static Node *new_node(Lexer *l, NodeType t, char v, Node *left, Node *right) {
    Node *n = malloc(sizeof(Node));
    if (!n) parse_error(l, "нет памяти");
    n->type  = t;
    n->var   = v;
    n->left  = left;
    n->right = right;
    ctx_reg_add(l->ctx, n);
    return n;
}

static Node *parse_expr(Lexer *l);

static Node *parse_factor(Lexer *l) {
    Token t = lpeek(l);
    if (t.type == TOK_NOT) {
        lconsume(l);
        return new_node(l, NODE_NOT, 0, parse_factor(l), NULL);
    }
    if (t.type == TOK_LPAREN) {
        lconsume(l);
        Node *n = parse_expr(l);
        if (lpeek(l).type != TOK_RPAREN) parse_error(l, "ожидалась ')'");
        lconsume(l);
        return n;
    }
    if (t.type == TOK_VAR)   { lconsume(l); return new_node(l, NODE_VAR,   t.var, NULL, NULL); }
    if (t.type == TOK_CONST) { lconsume(l); return new_node(l, NODE_CONST, t.var, NULL, NULL); }
    parse_error(l, "ожидалась переменная, константа или '('");
    return NULL;
}

static Node *parse_term(Lexer *l) {
    Node *left = parse_factor(l);
    while (lpeek(l).type == TOK_AND) {
        lconsume(l);
        left = new_node(l, NODE_AND, 0, left, parse_factor(l));
    }
    return left;
}

static Node *parse_xor_expr(Lexer *l) {
    Node *left = parse_term(l);
    while (lpeek(l).type == TOK_XOR) {
        lconsume(l);
        left = new_node(l, NODE_XOR, 0, left, parse_term(l));
    }
    return left;
}

static Node *parse_expr(Lexer *l) {
    Node *left = parse_xor_expr(l);
    while (lpeek(l).type == TOK_OR) {
        lconsume(l);
        left = new_node(l, NODE_OR, 0, left, parse_xor_expr(l));
    }
    return left;
}

// ============================================================
//  parse()  — единственная публичная точка входа
//  Создаёт ParseCtx на стеке: никакого глобального состояния.
// ============================================================
Node *parse(const char *src) {
    ParseCtx ctx = {0};                          /* локальный контекст */
    if (setjmp(ctx.jmp) != 0) return NULL;       /* путь ошибки        */

    Lexer l;
    lexer_init(&l, src, &ctx);
    Node *root = parse_expr(&l);
    if (lpeek(&l).type != TOK_EOF)
        parse_error(&l, "лишние символы в конце");

    ctx_clear(&ctx);   /* передаём владение вызывающему */
    return root;
}

// ============================================================
//  free_node
// ============================================================
void free_node(Node *n) {
    if (!n) return;
    free_node(n->left);
    free_node(n->right);
    free(n);
}

// ============================================================
//  eval
// ============================================================
int eval(const Node *n, int vars[26]) {
    switch (n->type) {
        case NODE_VAR:   return vars[n->var - 'A'];
        case NODE_CONST: return n->var;
        case NODE_AND:   return eval(n->left, vars) && eval(n->right, vars);
        case NODE_OR:    return eval(n->left, vars) || eval(n->right, vars);
        case NODE_XOR:   return eval(n->left, vars) ^  eval(n->right, vars);
        case NODE_NOT:   return !eval(n->left, vars);
    }
    return 0;
}

// ============================================================
//  collect_vars
// ============================================================
void collect_vars(const Node *n, int used[26]) {
    if (!n) return;
    if (n->type == NODE_VAR) used[n->var - 'A'] = 1;
    collect_vars(n->left,  used);
    collect_vars(n->right, used);
}

// ============================================================
//  print_node
// ============================================================
void print_node(const Node *n) {
    if (!n) return;
    switch (n->type) {
        case NODE_VAR:   printf("%c", n->var); break;
        case NODE_CONST: printf("%d", n->var); break;
        case NODE_NOT:
            printf("!");
            if (n->left->type != NODE_VAR && n->left->type != NODE_CONST)
                { printf("("); print_node(n->left); printf(")"); }
            else print_node(n->left);
            break;
        case NODE_AND:
            if (n->left->type  == NODE_OR || n->left->type  == NODE_XOR)
                { printf("("); print_node(n->left);  printf(")"); }
            else print_node(n->left);
            printf(" & ");
            if (n->right->type == NODE_OR || n->right->type == NODE_XOR)
                { printf("("); print_node(n->right); printf(")"); }
            else print_node(n->right);
            break;
        case NODE_XOR:
            if (n->left->type  == NODE_OR) { printf("("); print_node(n->left);  printf(")"); }
            else print_node(n->left);
            printf(" ^ ");
            if (n->right->type == NODE_OR) { printf("("); print_node(n->right); printf(")"); }
            else print_node(n->right);
            break;
        case NODE_OR:
            print_node(n->left);
            printf(" | ");
            print_node(n->right);
            break;
    }
}
