#include "py_service.h"
#include "kernel.h"
#include "memory.h"
#include "filesystem.h"
#include "driver/screen.h"
#include "driver/keyboard.h"

// =============================================================================
// Minimal dynamic string using kmalloc
// =============================================================================
struct Str {
    char* data;
    int len;
    int cap;

    Str() : data(nullptr), len(0), cap(0) {}
    Str(const char* s) : data(nullptr), len(0), cap(0) { assign(s); }
    Str(const Str& o) : data(nullptr), len(0), cap(0) { assign(o.data); }
    Str& operator=(const Str& o) { assign(o.data); return *this; }
    ~Str() { if (data) kfree(data); }

    void assign(const char* s) {
        int n = 0;
        while (s && s[n]) ++n;
        if (n + 1 > cap) {
            if (data) kfree(data);
            cap = n + 32;
            data = (char*)kmalloc(cap);
        }
        len = n;
        for (int i = 0; i < n; ++i) data[i] = s[i];
        data[n] = 0;
    }

    void assign(const char* s, int n) {
        if (n + 1 > cap) {
            if (data) kfree(data);
            cap = n + 32;
            data = (char*)kmalloc(cap);
        }
        len = n;
        for (int i = 0; i < n; ++i) data[i] = s[i];
        data[n] = 0;
    }

    void append(char c) {
        if (len + 2 > cap) {
            cap = cap ? cap * 2 : 32;
            char* nd = (char*)kmalloc(cap);
            for (int i = 0; i < len; ++i) nd[i] = data[i];
            if (data) kfree(data);
            data = nd;
        }
        data[len++] = c;
        data[len] = 0;
    }

    void append(const char* s) {
        while (s && *s) { append(*s); ++s; }
    }

    bool eq(const char* s) const {
        if (!data && !s) return true;
        if (!data || !s) return false;
        int i = 0;
        while (data[i] && s[i]) {
            if (data[i] != s[i]) return false;
            ++i;
        }
        return data[i] == s[i];
    }

    bool eq(const Str& o) const { return eq(o.data); }

    char at(int i) const { return (i >= 0 && i < len) ? data[i] : 0; }
};

// =============================================================================
// Minimal dynamic array (Vector-like)
// =============================================================================
template<typename T>
struct Arr {
    T* items;
    int len;
    int cap;

    Arr() : items(nullptr), len(0), cap(0) {}
    Arr(Arr&& o) : items(o.items), len(o.len), cap(o.cap) {
        o.items = nullptr; o.len = 0; o.cap = 0;
    }
    Arr& operator=(Arr&& o) {
        if (items) kfree(items);
        items = o.items; len = o.len; cap = o.cap;
        o.items = nullptr; o.len = 0; o.cap = 0;
        return *this;
    }
    Arr(const Arr&) = delete;
    Arr& operator=(const Arr&) = delete;
    ~Arr() { if (items) kfree(items); }

    void push(const T& v) {
        if (len >= cap) {
            cap = cap ? cap * 2 : 8;
            T* ni = (T*)kmalloc(cap * sizeof(T));
            for (int i = 0; i < len; ++i) ni[i] = items[i];
            if (items) kfree(items);
            items = ni;
        }
        items[len++] = v;
    }

    T pop() { return items[--len]; }
    T& operator[](int i) { return items[i]; }
    const T& operator[](int i) const { return items[i]; }
    bool empty() const { return len == 0; }
};

// =============================================================================
// Simple string->int map (open addressing)
// =============================================================================
struct MapEntry {
    char* key;
    int val;
    bool used;
};

struct Map {
    MapEntry* entries;
    int cap;
    int count;

    Map() : entries(nullptr), cap(0), count(0) {}
    ~Map() {
        if (entries) {
            for (int i = 0; i < cap; ++i)
                if (entries[i].key) kfree(entries[i].key);
            kfree(entries);
        }
    }

    static u32 hash(const char* s) {
        u32 h = 0;
        while (*s) { h = h * 31 + (u8)(*s); ++s; }
        return h;
    }

    void grow() {
        int ncap = cap ? cap * 2 : 16;
        MapEntry* ne = (MapEntry*)kmalloc(ncap * sizeof(MapEntry));
        for (int i = 0; i < ncap; ++i) { ne[i].key = nullptr; ne[i].used = false; }
        for (int i = 0; i < cap; ++i) {
            if (entries[i].used) {
                u32 h = hash(entries[i].key) % ncap;
                while (ne[h].used) h = (h + 1) % ncap;
                ne[h].key = entries[i].key;
                ne[h].val = entries[i].val;
                ne[h].used = true;
            }
        }
        if (entries) kfree(entries);
        entries = ne;
        cap = ncap;
    }

    void set(const char* k, int v) {
        if (count * 2 >= cap) grow();
        u32 h = hash(k) % cap;
        while (entries[h].used) {
            if (streq(entries[h].key, k)) { entries[h].val = v; return; }
            h = (h + 1) % cap;
        }
        int kl = 0;
        while (k[kl]) ++kl;
        entries[h].key = (char*)kmalloc(kl + 1);
        for (int i = 0; i < kl; ++i) entries[h].key[i] = k[i];
        entries[h].key[kl] = 0;
        entries[h].val = v;
        entries[h].used = true;
        ++count;
    }

    int get(const char* k, int def = -1) const {
        if (!entries) return def;
        u32 h = hash(k) % cap;
        for (int i = 0; i < cap; ++i) {
            int idx = (h + i) % cap;
            if (!entries[idx].used) return def;
            if (streq(entries[idx].key, k)) return entries[idx].val;
        }
        return def;
    }
};

// =============================================================================
// Token types
// =============================================================================
enum TT : int {
    T_INTEGER, T_FLOAT, T_STRING,
    T_IF, T_ELIF, T_ELSE, T_WHILE, T_FOR, T_IN, T_DEF, T_RETURN,
    T_AND, T_OR, T_NOT, T_TRUE, T_FALSE, T_NONE,
    T_NAME,
    T_PLUS, T_MINUS, T_STAR, T_SLASH, T_PERCENT, T_DOUBLESLASH, T_DOUBLESTAR,
    T_EQEQ, T_NE, T_LT, T_LE, T_GT, T_GE,
    T_EQUAL,
    T_PLUSEQ, T_MINEQ, T_STAREQ, T_SLASHEQ,
    T_LPAREN, T_RPAREN, T_LBRACK, T_RBRACK, T_COLON, T_COMMA, T_DOT,
    T_NEWLINE, T_INDENT, T_DEDENT, T_EOF, T_ERROR
};

struct Token {
    TT type;
    Str value;
    int line;
    int col;
};

// =============================================================================
// Keywords
// =============================================================================
struct KW { const char* word; TT type; };
static const KW KEYWORDS[] = {
    {"if", T_IF}, {"elif", T_ELIF}, {"else", T_ELSE},
    {"while", T_WHILE}, {"for", T_FOR}, {"in", T_IN},
    {"def", T_DEF}, {"return", T_RETURN},
    {"and", T_AND}, {"or", T_OR}, {"not", T_NOT},
    {"True", T_TRUE}, {"False", T_FALSE}, {"None", T_NONE},
    {nullptr, T_ERROR}
};

static TT keyword_type(const char* s) {
    for (int i = 0; KEYWORDS[i].word; ++i)
        if (streq(KEYWORDS[i].word, s)) return KEYWORDS[i].type;
    return T_NAME;
}

// =============================================================================
// Lexer
// =============================================================================
struct Lexer {
    const char* src;
    int pos;
    int line;
    int col;
    Arr<Token>* out;
    Arr<int> indent_stack;
    bool at_line_start;
    int paren_depth;
    bool error;
    Str error_msg;

    Lexer(const char* s, Arr<Token>& dst) : src(s), pos(0), line(1), col(1), at_line_start(true),
                           paren_depth(0), error(false), out(&dst) { indent_stack.push(0); }

    char cur() { return src[pos]; }
    char peek(int n = 1) { return src[pos + n]; }
    char advance() {
        char c = src[pos++];
        if (c == '\n') { ++line; col = 1; }
        else { ++col; }
        return c;
    }

    void set_error(const char* msg) {
        if (!error) { error = true; error_msg = msg; }
    }

    void tokenize() {
        while (src[pos] && !error) {
            if (at_line_start && paren_depth == 0) { handle_indent(); continue; }
            char c = cur();
            if (c == ' ' || c == '\t') { advance(); continue; }
            if (c == '\n') {
                int ln = line, cl = col;
                advance();
                if (paren_depth == 0) {
                    Token t; t.type = T_NEWLINE; t.line = ln; t.col = cl;
                    out->push(t);
                    at_line_start = true;
                }
                continue;
            }
            if (c == '\r') { advance(); continue; }
            if (c == '#') { while (cur() && cur() != '\n') advance(); continue; }
            if (c == '"' || c == '\'') { read_string(); continue; }
            if (c >= '0' && c <= '9') { read_number(); continue; }
            if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_') { read_name(); continue; }
            read_operator();
        }
        close_all_indents();
        Token t; t.type = T_EOF; t.line = line; t.col = col; out->push(t);
    }

    void handle_indent() {
        int indent = 0;
        while (cur() == ' ' || cur() == '\t') {
            if (cur() == '\t') indent = (indent / 8 + 1) * 8;
            else indent += 1;
            advance();
        }
        char c = cur();
        if (c == '\n' || c == '\r' || c == 0 || c == '#') {
            if (c == '#') while (cur() && cur() != '\n') advance();
            if (cur() == '\n') advance();
            return;
        }
        at_line_start = false;
        int current = indent_stack.items[indent_stack.len - 1];
        if (indent > current) {
            indent_stack.push(indent);
            Token t; t.type = T_INDENT; t.line = line; t.col = 1; out->push(t);
        } else if (indent < current) {
            while (indent_stack.len > 1 && indent_stack.items[indent_stack.len - 1] > indent) {
                indent_stack.pop();
                Token t; t.type = T_DEDENT; t.line = line; t.col = 1; out->push(t);
            }
            if (indent_stack.items[indent_stack.len - 1] != indent)
                set_error("indentation mismatch");
        }
    }

    void read_string() {
        int ln = line, cl = col;
        char q = advance();
        if (cur() == q && peek() == q) {
            advance(); advance();
            Str buf;
            while (true) {
                char c = cur();
                if (!c) { set_error("EOF in triple string"); return; }
                if (c == q && peek() == q && peek(2) == q) { advance(); advance(); advance(); break; }
                if (c == '\\') { advance(); char e = advance(); buf.append(escape_char(e)); }
                else buf.append(advance());
            }
            Token t; t.type = T_STRING; t.value = buf; t.line = ln; t.col = cl; out->push(t);
            return;
        }
        Str buf;
        while (true) {
            char c = cur();
            if (!c) { set_error("unterminated string"); return; }
            if (c == '\n') { set_error("EOL in string"); return; }
            if (c == q) { advance(); break; }
            if (c == '\\') { advance(); buf.append(escape_char(advance())); }
            else buf.append(advance());
        }
        Token t; t.type = T_STRING; t.value = buf; t.line = ln; t.col = cl; out->push(t);
    }

    char escape_char(char c) {
        switch (c) {
            case 'n': return '\n';
            case 't': return '\t';
            case 'r': return '\r';
            case '\\': return '\\';
            case '\'': return '\'';
            case '"': return '"';
            case '0': return '\0';
            default: return c;
        }
    }

    void read_number() {
        int ln = line, cl = col;
        Str digits;
        bool is_float = false;
        while (cur() >= '0' && cur() <= '9') digits.append(advance());
        if (cur() == '.' && peek() >= '0' && peek() <= '9') {
            is_float = true;
            digits.append(advance());
            while (cur() >= '0' && cur() <= '9') digits.append(advance());
        }
        if (cur() == 'e' || cur() == 'E') {
            is_float = true;
            digits.append(advance());
            if (cur() == '+' || cur() == '-') digits.append(advance());
            while (cur() >= '0' && cur() <= '9') digits.append(advance());
        }
        Token t; t.line = ln; t.col = cl; t.type = is_float ? T_FLOAT : T_INTEGER;
        t.value = digits;
        out->push(t);
    }

    void read_name() {
        int ln = line, cl = col;
        Str buf;
        while ((cur() >= 'a' && cur() <= 'z') || (cur() >= 'A' && cur() <= 'Z') ||
               (cur() >= '0' && cur() <= '9') || cur() == '_')
            buf.append(advance());
        TT tt = keyword_type(buf.data);
        Token t; t.type = tt; t.value = buf; t.line = ln; t.col = cl;
        out->push(t);
    }

    void read_operator() {
        int ln = line, cl = col;
        char c = advance();
        Token t; t.line = ln; t.col = cl;
        switch (c) {
            case '+':
                if (cur() == '=') { advance(); t.type = T_PLUSEQ; }
                else t.type = T_PLUS;
                break;
            case '-':
                if (cur() == '=') { advance(); t.type = T_MINEQ; }
                else t.type = T_MINUS;
                break;
            case '*':
                if (cur() == '*') { advance(); t.type = T_DOUBLESTAR; }
                else if (cur() == '=') { advance(); t.type = T_STAREQ; }
                else t.type = T_STAR;
                break;
            case '/':
                if (cur() == '/') { advance(); t.type = T_DOUBLESLASH; }
                else if (cur() == '=') { advance(); t.type = T_SLASHEQ; }
                else t.type = T_SLASH;
                break;
            case '=':
                if (cur() == '=') { advance(); t.type = T_EQEQ; }
                else t.type = T_EQUAL;
                break;
            case '!':
                if (cur() == '=') { advance(); t.type = T_NE; }
                else { set_error("expected '=' after '!'"); t.type = T_ERROR; }
                break;
            case '<':
                if (cur() == '=') { advance(); t.type = T_LE; }
                else t.type = T_LT;
                break;
            case '>':
                if (cur() == '=') { advance(); t.type = T_GE; }
                else t.type = T_GT;
                break;
            case '%': t.type = T_PERCENT; break;
            case '(': t.type = T_LPAREN; paren_depth++; break;
            case ')': t.type = T_RPAREN; if (paren_depth > 0) paren_depth--; break;
            case '[': t.type = T_LBRACK; paren_depth++; break;
            case ']': t.type = T_RBRACK; if (paren_depth > 0) paren_depth--; break;
            case ':': t.type = T_COLON; break;
            case ',': t.type = T_COMMA; break;
            case '.': t.type = T_DOT; break;
            default:
                set_error("unexpected character");
                t.type = T_ERROR;
                break;
        }
        Str sv; sv.append(c);
        t.value = sv;
        out->push(t);
    }

    void close_all_indents() {
        while (indent_stack.len > 1) {
            indent_stack.pop();
            Token t; t.type = T_DEDENT; t.line = line; t.col = col; out->push(t);
        }
    }
};

// =============================================================================
// AST node types
// =============================================================================
enum NodeType : int {
    N_PROGRAM, N_INT, N_FLOAT, N_STRING, N_BOOL, N_NONE,
    N_NAME, N_LIST, N_SUBSCR, N_BINOP, N_UNARY, N_COMPARE, N_BOOLOP, N_CALL,
    N_ASSIGN, N_AUGASSIGN, N_EXPR, N_RETURN, N_IF, N_WHILE, N_FOR, N_FUNCDEF
};

struct Node {
    NodeType type;
    int line;
    long long intVal;
    double floatVal;
    Str strVal;
    bool boolVal;
    Node* a;
    Node* b;
    Node** body;
    int bodyLen;
    Node** orelse;
    int orelseLen;
    Node** elts;
    int eltsLen;
    Str* params;
    int paramsLen;

    Node(NodeType t, int ln) : type(t), line(ln), intVal(0), floatVal(0.0), boolVal(false),
        a(nullptr), b(nullptr), body(nullptr), bodyLen(0), orelse(nullptr), orelseLen(0),
        elts(nullptr), eltsLen(0), params(nullptr), paramsLen(0) {}
};

static Node* make_node(NodeType t, int ln) {
    Node* n = new Node(t, ln);
    return n;
}

static void free_node(Node* n) {
    if (!n) return;
    if (n->body) { for (int i = 0; i < n->bodyLen; ++i) free_node(n->body[i]); kfree(n->body); }
    if (n->orelse) { for (int i = 0; i < n->orelseLen; ++i) free_node(n->orelse[i]); kfree(n->orelse); }
    if (n->elts) { for (int i = 0; i < n->eltsLen; ++i) free_node(n->elts[i]); kfree(n->elts); }
    if (n->params) { 
        for (int i = 0; i < n->paramsLen; ++i) if (n->params[i].data) kfree(n->params[i].data);
        kfree(n->params);
    }
    free_node(n->a);
    free_node(n->b);
    delete n;
}

// =============================================================================
// Parser (recursive descent)
// =============================================================================
struct Parser {
    Token* items;
    int len;
    int pos;
    bool error;
    Str error_msg;

    Parser(Arr<Token>& t) : items(t.items), len(t.len), pos(0), error(false) {}

    Token& cur() { return items[pos < len ? pos : len - 1]; }
    Token& peek(int n = 1) { int i = pos + n; return items[i < len ? i : len - 1]; }
    Token& advance() { Token& t = cur(); if (pos < len - 1) ++pos; return t; }
    bool check(TT tt) { return cur().type == tt; }
    bool match(TT tt) { if (check(tt)) { advance(); return true; } return false; }

    void set_error(const char* msg) {
        if (!error) { error = true; error_msg = msg; }
    }

    void skip_newlines() { while (check(T_NEWLINE)) advance(); }

    Node* parse() {
        Arr<Node*> stmts;
        stmt_list(stmts);
        if (!check(T_EOF)) { set_error("expected EOF"); }
        Node* prog = make_node(N_PROGRAM, 1);
        prog->body = stmts.items;
        prog->bodyLen = stmts.len;
        stmts.items = nullptr;
        return prog;
    }

    void stmt_list(Arr<Node*>& stmts) {
        while (true) {
            skip_newlines();
            if (check(T_EOF) || check(T_DEDENT)) break;
            stmts.push(stmt());
            if (error) break;
        }
    }

    Node* stmt() {
        skip_newlines();
        if (match(T_DEF)) return func_def();
        if (match(T_IF)) return if_stmt();
        if (match(T_WHILE)) return while_stmt();
        if (match(T_FOR)) return for_stmt();
        return simple_stmt();
    }

    Node* simple_stmt() {
        Node* node = nullptr;
        if (check(T_RETURN)) {
            advance();
            node = return_stmt();
        } else if (check(T_NAME) && peek(1).type == T_EQUAL) {
            node = assign_stmt();
        } else if (check(T_NAME) && (peek(1).type == T_PLUSEQ || peek(1).type == T_MINEQ ||
                                     peek(1).type == T_STAREQ || peek(1).type == T_SLASHEQ)) {
            node = aug_assign();
        } else {
            Node* e = expr();
            node = make_node(N_EXPR, e->line);
            node->a = e;
        }
        if (check(T_NEWLINE)) advance();
        else if (!check(T_EOF) && !check(T_DEDENT)) set_error("expected newline");
        return node;
    }

    Node* assign_stmt() {
        Token& t = advance();
        advance(); // =
        Node* node = make_node(N_ASSIGN, t.line);
        node->strVal = t.value;
        node->a = expr();
        return node;
    }

    Node* aug_assign() {
        Token& t = advance();
        Token& op = advance();
        Node* node = make_node(N_AUGASSIGN, t.line);
        node->strVal = t.value;
        node->params = (Str*)kmalloc(sizeof(Str));
        node->params[0] = op.value;
        node->paramsLen = 1;
        node->a = expr();
        return node;
    }

    Node* return_stmt() {
        int ln = items[pos > 0 ? pos - 1 : 0].line;
        Node* node = make_node(N_RETURN, ln);
        if (!check(T_NEWLINE) && !check(T_EOF) && !check(T_DEDENT))
            node->a = expr();
        return node;
    }

    Node* func_def() {
        int ln = items[pos > 0 ? pos - 1 : 0].line;
        if (!check(T_NAME)) { set_error("expected function name"); return make_node(N_NONE, ln); }
        Token& name = advance();
        if (!check(T_LPAREN)) { set_error("expected '('"); return make_node(N_NONE, ln); }
        advance();
        Arr<Str> params;
        if (check(T_NAME)) {
            params.push(advance().value);
            while (match(T_COMMA)) {
                if (!check(T_NAME)) { set_error("expected parameter name"); break; }
                params.push(advance().value);
            }
        }
        if (!check(T_RPAREN)) { set_error("expected ')'"); return make_node(N_NONE, ln); }
        advance();
        if (!check(T_COLON)) { set_error("expected ':'"); return make_node(N_NONE, ln); }
        advance();
        auto body = block();
        Node* node = make_node(N_FUNCDEF, ln);
        node->strVal = name.value;
        node->params = (Str*)kmalloc(params.len * sizeof(Str));
        memset(node->params, 0, params.len * sizeof(Str));
        for (int i = 0; i < params.len; ++i) node->params[i] = params[i];
        node->paramsLen = params.len;
        node->body = body.items;
        node->bodyLen = body.len;
        body.items = nullptr;
        return node;
    }

    Node* if_stmt() {
        int ln = items[pos > 0 ? pos - 1 : 0].line;
        Node* test = expr();
        if (!check(T_COLON)) { set_error("expected ':'"); return make_node(N_NONE, ln); }
        advance();
        auto body = block();
        auto orelse = elif_else();
        Node* node = make_node(N_IF, ln);
        node->a = test;
        node->body = body.items;
        node->bodyLen = body.len;
        body.items = nullptr;
        node->orelse = orelse.items;
        node->orelseLen = orelse.len;
        orelse.items = nullptr;
        return node;
    }

    Arr<Node*> elif_else() {
        skip_newlines();
        if (match(T_ELIF)) {
            int ln = items[pos > 0 ? pos - 1 : 0].line;
            Node* test = expr();
            if (!check(T_COLON)) { set_error("expected ':'"); return {}; }
            advance();
            auto body = block();
            auto orelse = elif_else();
            Node* node = make_node(N_IF, ln);
            node->a = test;
            node->body = body.items;
            node->bodyLen = body.len;
            body.items = nullptr;
            node->orelse = orelse.items;
            node->orelseLen = orelse.len;
            orelse.items = nullptr;
            Arr<Node*> res; res.push(node);
            return res;
        }
        if (match(T_ELSE)) {
            if (!check(T_COLON)) { set_error("expected ':'"); return {}; }
            advance();
            return block();
        }
        return {};
    }

    Node* while_stmt() {
        int ln = items[pos > 0 ? pos - 1 : 0].line;
        Node* test = expr();
        if (!check(T_COLON)) { set_error("expected ':'"); return make_node(N_NONE, ln); }
        advance();
        auto body = block();
        Node* node = make_node(N_WHILE, ln);
        node->a = test;
        node->body = body.items;
        node->bodyLen = body.len;
        body.items = nullptr;
        return node;
    }

    Node* for_stmt() {
        int ln = items[pos > 0 ? pos - 1 : 0].line;
        if (!check(T_NAME)) { set_error("expected loop variable"); return make_node(N_NONE, ln); }
        Token& var = advance();
        if (!check(T_IN)) { set_error("expected 'in'"); return make_node(N_NONE, ln); }
        advance();
        Node* it = expr();
        if (!check(T_COLON)) { set_error("expected ':'"); return make_node(N_NONE, ln); }
        advance();
        auto body = block();
        Node* node = make_node(N_FOR, ln);
        node->strVal = var.value;
        node->a = it;
        node->body = body.items;
        node->bodyLen = body.len;
        body.items = nullptr;
        return node;
    }

    Arr<Node*> block() {
        if (!check(T_NEWLINE)) { set_error("expected newline before block"); return {}; }
        advance();
        if (!check(T_INDENT)) { set_error("expected indented block"); return {}; }
        advance();
        Arr<Node*> stmts;
        stmt_list(stmts);
        if (!check(T_DEDENT)) { set_error("expected dedent"); }
        advance();
        return stmts;
    }

    Node* expr() { return or_expr(); }

    Node* or_expr() {
        Node* node = and_expr();
        if (check(T_OR)) {
            Arr<Node*> vals;
            vals.push(node);
            while (match(T_OR)) vals.push(and_expr());
            Node* bo = make_node(N_BOOLOP, node->line);
            bo->strVal.assign("or");
            bo->elts = vals.items; bo->eltsLen = vals.len;
            vals.items = nullptr;
            return bo;
        }
        return node;
    }

    Node* and_expr() {
        Node* node = not_expr();
        if (check(T_AND)) {
            Arr<Node*> vals;
            vals.push(node);
            while (match(T_AND)) vals.push(not_expr());
            Node* bo = make_node(N_BOOLOP, node->line);
            bo->strVal.assign("and");
            bo->elts = vals.items; bo->eltsLen = vals.len;
            vals.items = nullptr;
            return bo;
        }
        return node;
    }

    Node* not_expr() {
        if (match(T_NOT)) {
            int ln = items[pos > 0 ? pos - 1 : 0].line;
            Node* node = make_node(N_UNARY, ln);
            node->strVal.assign("not");
            node->a = not_expr();
            return node;
        }
        return comparison();
    }

    Node* comparison() {
        Node* node = sum();
        while (check(T_EQEQ) || check(T_NE) || check(T_LT) || check(T_LE) || check(T_GT) || check(T_GE)) {
            Token& op = advance();
            Node* right = sum();
            Node* cmp = make_node(N_COMPARE, node->line);
            cmp->a = node;
            cmp->strVal = op.value;
            cmp->b = right;
            node = cmp;
        }
        return node;
    }

    Node* sum() {
        Node* node = term();
        while (check(T_PLUS) || check(T_MINUS)) {
            Token& op = advance();
            Node* right = term();
            Node* bin = make_node(N_BINOP, node->line);
            bin->a = node;
            bin->strVal = op.value;
            bin->b = right;
            node = bin;
        }
        return node;
    }

    Node* term() {
        Node* node = factor();
        while (check(T_STAR) || check(T_SLASH) || check(T_DOUBLESLASH) || check(T_PERCENT)) {
            Token& op = advance();
            Node* right = factor();
            Node* bin = make_node(N_BINOP, node->line);
            bin->a = node;
            bin->strVal = op.value;
            bin->b = right;
            node = bin;
        }
        return node;
    }

    Node* factor() {
        if (check(T_PLUS) || check(T_MINUS)) {
            Token& op = advance();
            Node* node = make_node(N_UNARY, op.line);
            node->strVal = op.value;
            node->a = factor();
            return node;
        }
        return power();
    }

    Node* power() {
        Node* base = primary();
        if (match(T_DOUBLESTAR)) {
            int ln = items[pos > 0 ? pos - 1 : 0].line;
            Node* bin = make_node(N_BINOP, ln);
            bin->a = base;
            bin->strVal.assign("**");
            bin->b = factor();
            return bin;
        }
        return base;
    }

    Node* primary() {
        Node* node = atom();
        while (true) {
            if (check(T_LPAREN)) {
                advance();
                int ln = cur().line;
                Arr<Node*> args;
                if (!check(T_RPAREN)) {
                    args.push(expr());
                    while (match(T_COMMA)) {
                        if (check(T_RPAREN)) break;
                        args.push(expr());
                    }
                }
                if (!check(T_RPAREN)) { set_error("expected ')'"); return node; }
                advance();
                Node* call = make_node(N_CALL, ln);
                call->a = node;
                call->elts = args.items; call->eltsLen = args.len;
                args.items = nullptr;
                node = call;
            } else if (check(T_LBRACK)) {
                advance();
                int ln = cur().line;
                Node* idx = expr();
                if (!check(T_RBRACK)) { set_error("expected ']'"); return node; }
                advance();
                Node* sub = make_node(N_SUBSCR, ln);
                sub->a = node;
                sub->b = idx;
                node = sub;
            } else break;
        }
        return node;
    }

    Node* atom() {
        Token& tok = cur();
        if (match(T_INTEGER)) {
            Node* n = make_node(N_INT, tok.line);
            const char* d = tok.value.data;
            long long v = 0;
            int i = 0;
            if (d[0] == '-') i = 1;
            while (d[i] >= '0' && d[i] <= '9') { v = v * 10 + (d[i] - '0'); ++i; }
            if (d[0] == '-') v = -v;
            n->intVal = v;
            return n;
        }
        if (match(T_FLOAT)) {
            Node* n = make_node(N_FLOAT, tok.line);
            const char* d = tok.value.data;
            double v = 0.0;
            int sign = 1, i = 0;
            if (d[0] == '-') { sign = -1; i = 1; }
            while (d[i] >= '0' && d[i] <= '9') { v = v * 10 + (d[i] - '0'); ++i; }
            if (d[i] == '.') {
                ++i;
                double frac = 0.1;
                while (d[i] >= '0' && d[i] <= '9') { v += (d[i] - '0') * frac; frac *= 0.1; ++i; }
            }
            if (d[i] == 'e' || d[i] == 'E') {
                ++i;
                int esign = 1, exp = 0;
                if (d[i] == '+') ++i;
                else if (d[i] == '-') { esign = -1; ++i; }
                while (d[i] >= '0' && d[i] <= '9') { exp = exp * 10 + (d[i] - '0'); ++i; }
                double em = 1.0;
                for (int j = 0; j < exp; ++j) em *= 10.0;
                v = esign > 0 ? v * em : v / em;
            }
            n->floatVal = v * sign;
            return n;
        }
        if (match(T_STRING)) {
            Node* n = make_node(N_STRING, tok.line);
            n->strVal = tok.value;
            return n;
        }
        if (match(T_TRUE)) { Node* n = make_node(N_BOOL, tok.line); n->boolVal = true; return n; }
        if (match(T_FALSE)) { Node* n = make_node(N_BOOL, tok.line); n->boolVal = false; return n; }
        if (match(T_NONE)) { return make_node(N_NONE, tok.line); }
        if (match(T_NAME)) { Node* n = make_node(N_NAME, tok.line); n->strVal = tok.value; return n; }
        if (match(T_LBRACK)) {
            Arr<Node*> elts;
            if (!check(T_RBRACK)) {
                elts.push(expr());
                while (match(T_COMMA)) {
                    if (check(T_RBRACK)) break;
                    elts.push(expr());
                }
            }
            if (!check(T_RBRACK)) { set_error("expected ']'"); return make_node(N_NONE, tok.line); }
            advance();
            Node* n = make_node(N_LIST, tok.line);
            n->elts = elts.items; n->eltsLen = elts.len;
            elts.items = nullptr;
            return n;
        }
        if (match(T_LPAREN)) {
            Node* n = expr();
            if (!check(T_RPAREN)) { set_error("expected ')'"); return n; }
            advance();
            return n;
        }
        set_error("unexpected token");
        return make_node(N_NONE, tok.line);
    }
};

// =============================================================================
// Runtime values
// =============================================================================
enum VKind : int { V_NONE, V_BOOL, V_INT, V_FLOAT, V_STR, V_LIST, V_FUNC, V_BUILTIN };

struct Env;

struct Func {
    Node* node;
    Env* closure;
};

using BuiltinFn = void (*)(const class Value* args, int nargs, class Value* out);

static void value_free(Value* v);

struct Value {
    VKind kind;
    bool b;
    long long i;
    double f;
    Str s;
    Value* list_items;
    int list_len;
    int list_cap;
    Func* func;
    BuiltinFn builtin;
    Str builtinName;

    Value() : kind(V_NONE), b(false), i(0), f(0.0), list_items(nullptr),
              list_len(0), list_cap(0), func(nullptr), builtin(nullptr) {}
    Value(const Value& o) : kind(o.kind), b(o.b), i(o.i), f(o.f), s(o.s),
        list_items(nullptr), list_len(0), list_cap(0), func(o.func), builtin(o.builtin),
        builtinName(o.builtinName) {
        if (o.list_items && o.list_len > 0) {
            list_items = new Value[o.list_cap];
            list_len = o.list_len; list_cap = o.list_cap;
            for (int j = 0; j < list_len; ++j) list_items[j] = o.list_items[j];
        }
    }
    Value& operator=(const Value& o) {
        if (this == &o) return *this;
        value_free(this);
        kind = o.kind; b = o.b; i = o.i; f = o.f; s = o.s;
        builtinName = o.builtinName;
        func = o.func; builtin = o.builtin;
        list_items = nullptr; list_len = 0; list_cap = 0;
        if (o.list_items && o.list_len > 0) {
            list_items = new Value[o.list_cap];
            list_len = o.list_len; list_cap = o.list_cap;
            for (int j = 0; j < list_len; ++j) list_items[j] = o.list_items[j];
        }
        return *this;
    }
    ~Value() { value_free(this); }
};

static void value_list_push(Value* v, const Value& item);
static void value_free(Value* v);

// =============================================================================
// Environment (linked scope chain)
// =============================================================================
struct EnvEntry {
    char* key;
    Value val;
    EnvEntry* next;
    EnvEntry() : key(nullptr), val(), next(nullptr) {}
};

struct Env {
    EnvEntry* head;
    Env* parent;

    Env(Env* p = nullptr) : head(nullptr), parent(p) {}
};

static Env* env_make(Env* parent = nullptr) {
    Env* e = new Env(parent);
    return e;
}

static void env_set(Env* e, const char* name, const Value& val) {
    EnvEntry* cur = e->head;
    while (cur) {
        if (streq(cur->key, name)) {
            value_free(&cur->val);
            cur->val = val;
            return;
        }
        cur = cur->next;
    }
    EnvEntry* ent = (EnvEntry*)kmalloc(sizeof(EnvEntry));
    if (!ent) return;
    ent->key = nullptr;
    ent->val.kind = V_NONE;
    ent->val.b = false;
    ent->val.i = 0;
    ent->val.f = 0.0;
    ent->val.s.data = nullptr; ent->val.s.len = 0; ent->val.s.cap = 0;
    ent->val.list_items = nullptr; ent->val.list_len = 0; ent->val.list_cap = 0;
    ent->val.func = nullptr; ent->val.builtin = nullptr;
    ent->val.builtinName.data = nullptr; ent->val.builtinName.len = 0; ent->val.builtinName.cap = 0;
    ent->next = nullptr;
    int nl = 0; while (name[nl]) ++nl;
    ent->key = (char*)kmalloc(nl + 1);
    for (int i = 0; i < nl; ++i) ent->key[i] = name[i];
    ent->key[nl] = 0;
    ent->val = val;
    ent->next = e->head;
    e->head = ent;
}

static bool env_get(Env* e, const char* name, Value* out) {
    EnvEntry* cur = e->head;
    while (cur) {
        if (streq(cur->key, name)) { *out = cur->val; return true; }
        cur = cur->next;
    }
    if (e->parent) return env_get(e->parent, name, out);
    return false;
}

static void env_assign(Env* e, const char* name, const Value& val) {
    EnvEntry* cur = e->head;
    while (cur) {
        if (streq(cur->key, name)) {
            value_free(&cur->val);
            cur->val = val;
            return;
        }
        cur = cur->next;
    }
    if (e->parent) { env_assign(e->parent, name, val); return; }
    env_set(e, name, val);
}

static bool env_owns(Env* e, const char* name) {
    EnvEntry* cur = e->head;
    while (cur) {
        if (streq(cur->key, name)) return true;
        cur = cur->next;
    }
    if (e->parent) return env_owns(e->parent, name);
    return false;
}

// =============================================================================
// Value helpers
// =============================================================================
static void value_free(Value* v) {
    if (v->kind == V_LIST && v->list_items) {
        delete[] v->list_items;
        v->list_items = nullptr;
        v->list_len = 0;
        v->list_cap = 0;
    }
    if (v->kind == V_FUNC && v->func) delete v->func;
}

static Value val_none() { return Value(); }
static Value val_bool(bool b) { Value v; v.kind = V_BOOL; v.b = b; return v; }
static Value val_int(long long i) { Value v; v.kind = V_INT; v.i = i; return v; }
static Value val_float(double f) { Value v; v.kind = V_FLOAT; v.f = f; return v; }
static Value val_str(const char* s) { Value v; v.kind = V_STR; v.s = s; return v; }
static Value val_str(const Str& s) { Value v; v.kind = V_STR; v.s = s; return v; }

static bool val_isnum(const Value& v) {
    return v.kind == V_INT || v.kind == V_FLOAT || v.kind == V_BOOL;
}

static double val_as_double(const Value& v) {
    if (v.kind == V_INT) return (double)v.i;
    if (v.kind == V_FLOAT) return v.f;
    if (v.kind == V_BOOL) return v.b ? 1.0 : 0.0;
    return 0.0;
}

static long long val_as_long(const Value& v) {
    if (v.kind == V_INT) return v.i;
    if (v.kind == V_FLOAT) return (long long)v.f;
    if (v.kind == V_BOOL) return v.b ? 1 : 0;
    return 0;
}

static bool val_bool(const Value& v) {
    switch (v.kind) {
        case V_NONE: return false;
        case V_BOOL: return v.b;
        case V_INT: return v.i != 0;
        case V_FLOAT: return v.f != 0.0;
        case V_STR: return v.s.len > 0;
        case V_LIST: return v.list_len > 0;
        default: return true;
    }
}

static void value_list_push(Value* v, const Value& item) {
    if (v->list_len >= v->list_cap) {
        v->list_cap = v->list_cap ? v->list_cap * 2 : 4;
        Value* ni = new Value[v->list_cap];
        for (int i = 0; i < v->list_len; ++i) ni[i] = v->list_items[i];
        if (v->list_items) delete[] v->list_items;
        v->list_items = ni;
    }
    v->list_items[v->list_len++] = item;
}

static Value val_list() {
    Value v;
    v.kind = V_LIST;
    v.list_items = nullptr;
    v.list_len = 0;
    v.list_cap = 0;
    return v;
}

// =============================================================================
// Forward declarations
// =============================================================================
static void exec(Node* node, Env* env);
static void exec_stmts(Node** stmts, int n, Env* env);
static void exec_stmts_ret(Node** stmts, int n, Env* env);
static Value eval(Node* node, Env* env);
static Value apply_binop(const char* op, const Value& left, const Value& right, int line);

// =============================================================================
// Value formatting
// =============================================================================
static void val_repr(const Value& v, Str& out) {
    char buf[64];
    switch (v.kind) {
        case V_NONE: out.append("None"); break;
        case V_BOOL: out.append(v.b ? "True" : "False"); break;
        case V_INT:
            {
                long long n = v.i;
                bool neg = n < 0;
                if (neg) n = -n;
                int p = 0;
                if (n == 0) { buf[p++] = '0'; }
                else { while (n > 0) { buf[p++] = '0' + (n % 10); n /= 10; } }
                if (neg) buf[p++] = '-';
                for (int i = p - 1; i >= 0; --i) out.append(buf[i]);
            }
            break;
        case V_FLOAT:
            {
                double d = v.f;
                bool neg = d < 0;
                if (neg) d = -d;
                long long intp = (long long)d;
                long long tmp = intp;
                int p = 0;
                if (tmp == 0) buf[p++] = '0';
                else { while (tmp > 0) { buf[p++] = '0' + (tmp % 10); tmp /= 10; } }
                if (neg) out.append('-');
                for (int i = p - 1; i >= 0; --i) out.append(buf[i]);
                out.append('.');
                double frac = d - intp;
                for (int i = 0; i < 6; ++i) {
                    frac *= 10;
                    int digit = (int)frac;
                    out.append('0' + digit);
                    frac -= digit;
                }
                // trim trailing zeros
                while (out.len > 0 && out.data[out.len - 1] == '0') --out.len;
                if (out.len > 0 && out.data[out.len - 1] == '.') out.append('0');
                out.data[out.len] = 0;
            }
            break;
        case V_STR: out.append(v.s.data); break;
        case V_LIST:
            out.append('[');
            for (int i = 0; i < v.list_len; ++i) {
                if (i) out.append(", ");
                val_repr(v.list_items[i], out);
            }
            out.append(']');
            break;
        case V_FUNC:
            out.append("<function ");
            out.append(v.func->node->strVal.data);
            out.append(">");
            break;
        case V_BUILTIN:
            out.append("<builtin ");
            out.append(v.builtinName.data);
            out.append(">");
            break;
    }
}

static void val_print(const Value& v) {
    Str s;
    val_repr(v, s);
    screen_puts(s.data);
}

// =============================================================================
// Builtin functions
// =============================================================================
static void builtin_print(const Value* args, int nargs, Value* out) {
    for (int i = 0; i < nargs; ++i) {
        if (i) screen_putc(' ');
        val_print(args[i]);
    }
    screen_putc('\n');
    *out = val_none();
}

static void builtin_len(const Value* args, int nargs, Value* out) {
    if (nargs != 1) return;
    if (args[0].kind == V_STR) { *out = val_int(args[0].s.len); return; }
    if (args[0].kind == V_LIST) { *out = val_int(args[0].list_len); return; }
    *out = val_none();
}

static void builtin_range(const Value* args, int nargs, Value* out) {
    long long start = 0, stop = 0, step = 1;
    if (nargs == 1) { stop = args[0].i; }
    else if (nargs == 2) { start = args[0].i; stop = args[1].i; }
    else if (nargs >= 3) { start = args[0].i; stop = args[1].i; step = args[2].i; }
    Value lst = val_list();
    if (step > 0) {
        for (long long v = start; v < stop; v += step) value_list_push(&lst, val_int(v));
    } else {
        for (long long v = start; v > stop; v += step) value_list_push(&lst, val_int(v));
    }
    *out = lst;
}

static void builtin_int(const Value* args, int nargs, Value* out) {
    if (nargs != 1) { *out = val_none(); return; }
    const Value& v = args[0];
    if (v.kind == V_BOOL) *out = val_int(v.b ? 1 : 0);
    else if (v.kind == V_INT) *out = val_int(v.i);
    else if (v.kind == V_FLOAT) *out = val_int((long long)v.f);
    else if (v.kind == V_STR) {
        const char* s = v.s.data;
        long long n = 0;
        int sign = 1, i = 0;
        if (s[0] == '-') { sign = -1; i = 1; }
        while (s[i] >= '0' && s[i] <= '9') { n = n * 10 + (s[i] - '0'); ++i; }
        *out = val_int(n * sign);
    }
    else *out = val_none();
}

static void builtin_float(const Value* args, int nargs, Value* out) {
    if (nargs != 1) { *out = val_none(); return; }
    const Value& v = args[0];
    if (v.kind == V_INT) *out = val_float((double)v.i);
    else if (v.kind == V_FLOAT) *out = val_float(v.f);
    else if (v.kind == V_BOOL) *out = val_float(v.b ? 1.0 : 0.0);
    else *out = val_none();
}

static void builtin_str(const Value* args, int nargs, Value* out) {
    if (nargs != 1) { *out = val_none(); return; }
    Str s;
    val_repr(args[0], s);
    *out = val_str(s);
}

static void builtin_bool(const Value* args, int nargs, Value* out) {
    if (nargs != 1) { *out = val_none(); return; }
    *out = val_bool(val_bool(args[0]));
}

static void builtin_abs(const Value* args, int nargs, Value* out) {
    if (nargs != 1) { *out = val_none(); return; }
    const Value& v = args[0];
    if (v.kind == V_INT) *out = val_int(v.i < 0 ? -v.i : v.i);
    else if (v.kind == V_FLOAT) *out = val_float(v.f < 0 ? -v.f : v.f);
    else *out = val_none();
}

static void builtin_append(const Value* args, int nargs, Value* out) {
    if (nargs != 2 || args[0].kind != V_LIST) { *out = val_none(); return; }
    value_list_push((Value*)&args[0], args[1]);
    *out = val_none();
}

static void builtin_pop(const Value* args, int nargs, Value* out) {
    if (nargs < 1 || args[0].kind != V_LIST) { *out = val_none(); return; }
    Value* lst = (Value*)&args[0];
    if (lst->list_len == 0) { *out = val_none(); return; }
    long long idx = lst->list_len - 1;
    if (nargs >= 2) idx = args[1].i;
    if (idx < 0) idx += lst->list_len;
    if (idx < 0 || idx >= lst->list_len) { *out = val_none(); return; }
    *out = lst->list_items[idx];
    for (int i = idx; i < lst->list_len - 1; ++i) lst->list_items[i] = lst->list_items[i + 1];
    lst->list_len--;
}

struct BuiltinEntry { const char* name; BuiltinFn fn; };
static const BuiltinEntry BUILTINS[] = {
    {"print", builtin_print},
    {"len", builtin_len},
    {"range", builtin_range},
    {"int", builtin_int},
    {"float", builtin_float},
    {"str", builtin_str},
    {"bool", builtin_bool},
    {"abs", builtin_abs},
    {"append", builtin_append},
    {"pop", builtin_pop},
    {nullptr, nullptr}
};

// =============================================================================
// Interpreter
// =============================================================================
static bool return_signal_active = false;
static Value return_signal_value;

static void exec_stmts(Node** stmts, int n, Env* env) {
    for (int i = 0; i < n; ++i) exec(stmts[i], env);
}

static void exec_stmts_ret(Node** stmts, int n, Env* env) {
    return_signal_active = false;
    for (int i = 0; i < n && !return_signal_active; ++i) {
        Node* s = stmts[i];
        if (s->type == N_RETURN) {
            return_signal_value = s->a ? eval(s->a, env) : val_none();
            return_signal_active = true;
            return;
        }
        exec(s, env);
    }
}

static void exec(Node* node, Env* env) {
    if (!node) return;
    switch (node->type) {
        case N_FUNCDEF: {
            Func* f = new Func;
            f->node = node;
            f->closure = env;
            Value v; v.kind = V_FUNC; v.func = f;
            env_set(env, node->strVal.data, v);
            return;
        }
        case N_ASSIGN: {
            env_set(env, node->strVal.data, eval(node->a, env));
            return;
        }
        case N_AUGASSIGN: {
            Value cur;
            if (!env_get(env, node->strVal.data, &cur)) cur = val_none();
            Value rhs = eval(node->a, env);
            const char* op = node->params[0].data;
            // Take just the operator character
            char opc[2] = {op[0], 0};
            Value result = apply_binop(opc, cur, rhs, node->line);
            env_assign(env, node->strVal.data, result);
            return;
        }
        case N_EXPR: {
            eval(node->a, env);
            return;
        }
        case N_RETURN:
            // Handled by return signal mechanism above eval level
            break;
        case N_IF: {
            Value test = eval(node->a, env);
            if (val_bool(test)) {
                exec_stmts_ret(node->body, node->bodyLen, env);
            } else if (node->orelseLen > 0) {
                exec_stmts_ret(node->orelse, node->orelseLen, env);
            }
            return;
        }
        case N_WHILE: {
            while (val_bool(eval(node->a, env)) && !return_signal_active) {
                exec_stmts_ret(node->body, node->bodyLen, env);
            }
            return;
        }
        case N_FOR: {
            Value it = eval(node->a, env);
            if (it.kind == V_LIST) {
                for (int i = 0; i < it.list_len && !return_signal_active; ++i) {
                    env_set(env, node->strVal.data, it.list_items[i]);
                    exec_stmts_ret(node->body, node->bodyLen, env);
                }
            } else if (it.kind == V_STR) {
                for (int i = 0; i < it.s.len && !return_signal_active; ++i) {
                    char c[2] = {it.s.data[i], 0};
                    env_set(env, node->strVal.data, val_str(c));
                    exec_stmts_ret(node->body, node->bodyLen, env);
                }
            }
            return;
        }
        default:
            break;
    }
}

static double pow_int(double base, long long exp);

static Value apply_binop(const char* op, const Value& left, const Value& right, int line) {
    (void)line;
    // String concatenation
    if (streq(op, "+") && left.kind == V_STR && right.kind == V_STR) {
        Str r;
        r.append(left.s.data);
        r.append(right.s.data);
        return val_str(r);
    }
    // String repetition
    if (streq(op, "*") && left.kind == V_STR && val_isnum(right)) {
        long long n = val_as_long(right);
        Str r;
        for (long long i = 0; i < n; ++i) r.append(left.s.data);
        return val_str(r);
    }
    if (streq(op, "*") && val_isnum(left) && right.kind == V_STR) {
        long long n = val_as_long(left);
        Str r;
        for (long long i = 0; i < n; ++i) r.append(right.s.data);
        return val_str(r);
    }
    // Numeric operations
    if (val_isnum(left) && val_isnum(right)) {
        if (streq(op, "+")) return val_float(val_as_double(left) + val_as_double(right));
        if (streq(op, "-")) return val_float(val_as_double(left) - val_as_double(right));
        if (streq(op, "*")) return val_float(val_as_double(left) * val_as_double(right));
        if (streq(op, "/")) {
            if (val_as_double(right) == 0) return val_none();
            return val_float(val_as_double(left) / val_as_double(right));
        }
        if (streq(op, "//")) {
            if (val_as_double(right) == 0) return val_none();
            return val_int((long long)(val_as_double(left) / val_as_double(right)));
        }
        if (streq(op, "%")) {
            if (val_as_long(right) == 0) return val_none();
            return val_int(val_as_long(left) % val_as_long(right));
        }
        if (streq(op, "**")) {
            return val_float(pow_int(val_as_double(left), val_as_long(right)));
        }
    }
    return val_none();
}

static double pow_int(double base, long long exp) {
    if (exp < 0) return 1.0 / pow_int(base, -exp);
    double r = 1.0;
    for (long long i = 0; i < exp; ++i) r *= base;
    return r;
}

static bool values_equal(const Value& a, const Value& b) {
    bool aNum = val_isnum(a);
    bool bNum = val_isnum(b);
    if (aNum && bNum) return val_as_double(a) == val_as_double(b);
    if (a.kind != b.kind) return false;
    switch (a.kind) {
        case V_NONE: return true;
        case V_BOOL: return a.b == b.b;
        case V_INT: return a.i == b.i;
        case V_FLOAT: return a.f == b.f;
        case V_STR: return a.s.eq(b.s);
        case V_LIST: {
            if (a.list_len != b.list_len) return false;
            for (int i = 0; i < a.list_len; ++i)
                if (!values_equal(a.list_items[i], b.list_items[i])) return false;
            return true;
        }
        default: return false;
    }
}

static bool compare_less(const Value& a, const Value& b) {
    bool aNum = val_isnum(a);
    bool bNum = val_isnum(b);
    if (aNum && bNum) return val_as_double(a) < val_as_double(b);
    if (a.kind == V_STR && b.kind == V_STR) {
        int i = 0;
        while (a.s.data[i] && b.s.data[i]) {
            if (a.s.data[i] != b.s.data[i]) return (u8)a.s.data[i] < (u8)b.s.data[i];
            ++i;
        }
        return a.s.data[i] < b.s.data[i];
    }
    return val_as_double(a) < val_as_double(b);
}

static Value eval(Node* node, Env* env) {
    if (!node) return val_none();
    switch (node->type) {
        case N_INT: return val_int(node->intVal);
        case N_FLOAT: return val_float(node->floatVal);
        case N_STRING: {
            Value sv;
            sv.kind = V_STR;
            sv.s = node->strVal;
            return sv;
        }
        case N_BOOL: return val_bool(node->boolVal);
        case N_NONE: return val_none();
        case N_NAME: {
            Value v;
            if (env_get(env, node->strVal.data, &v)) return v;
            return val_none();
        }
        case N_LIST: {
            Value lst = val_list();
            for (int i = 0; i < node->eltsLen; ++i)
                value_list_push(&lst, eval(node->elts[i], env));
            return lst;
        }
        case N_SUBSCR: {
            Value obj = eval(node->a, env);
            Value idx = eval(node->b, env);
            if (obj.kind == V_LIST) {
                long long i = val_as_long(idx);
                if (i < 0) i += obj.list_len;
                if (i >= 0 && i < obj.list_len) return obj.list_items[i];
            }
            if (obj.kind == V_STR) {
                long long i = val_as_long(idx);
                if (i < 0) i += obj.s.len;
                if (i >= 0 && i < obj.s.len) {
                    char c[2] = {obj.s.data[i], 0};
                    return val_str(c);
                }
            }
            return val_none();
        }
        case N_BINOP: {
            Value left = eval(node->a, env);
            Value right = eval(node->b, env);
            return apply_binop(node->strVal.data, left, right, node->line);
        }
        case N_UNARY: {
            Value v = eval(node->a, env);
            if (node->strVal.eq("not")) return val_bool(!val_bool(v));
            if (node->strVal.eq("-")) {
                if (v.kind == V_INT) return val_int(-v.i);
                if (v.kind == V_FLOAT) return val_float(-v.f);
            }
            if (node->strVal.eq("+")) return v;
            return val_none();
        }
        case N_COMPARE: {
            Value left = eval(node->a, env);
            Value right = eval(node->b, env);
            const char* op = node->strVal.data;
            if (streq(op, "==")) return val_bool(values_equal(left, right));
            if (streq(op, "!=")) return val_bool(!values_equal(left, right));
            if (streq(op, "<")) return val_bool(compare_less(left, right));
            if (streq(op, "<=")) return val_bool(!compare_less(right, left));
            if (streq(op, ">")) return val_bool(compare_less(right, left));
            if (streq(op, ">=")) return val_bool(!compare_less(left, right));
            return val_none();
        }
        case N_BOOLOP: {
            if (node->strVal.eq("and")) {
                Value r = eval(node->elts[0], env);
                for (int i = 1; i < node->eltsLen; ++i) {
                    if (!val_bool(r)) return r;
                    r = eval(node->elts[i], env);
                }
                return r;
            } else {
                Value r = eval(node->elts[0], env);
                for (int i = 1; i < node->eltsLen; ++i) {
                    if (val_bool(r)) return r;
                    r = eval(node->elts[i], env);
                }
                return r;
            }
        }
        case N_CALL: {
            Value callee = eval(node->a, env);
            Value* args = nullptr;
            int nargs = node->eltsLen;
            if (nargs > 0) {
                args = new Value[nargs];
                for (int i = 0; i < nargs; ++i)
                    args[i] = eval(node->elts[i], env);
            }
            Value result = val_none();
            if (callee.kind == V_BUILTIN) {
                callee.builtin(args, nargs, &result);
            } else if (callee.kind == V_FUNC) {
                Func* f = callee.func;
                Env* fenv = env_make(f->closure);
                Node** saved_body = f->node->body;
                int saved_bodyLen = f->node->bodyLen;
                int saved_paramsLen = f->node->paramsLen;
                Str* saved_params = f->node->params;
                for (int i = 0; i < saved_paramsLen && i < nargs; ++i) {
                    env_set(fenv, saved_params[i].data, args[i]);
                }
                exec_stmts_ret(saved_body, saved_bodyLen, fenv);
                if (return_signal_active) {
                    result = return_signal_value;
                    return_signal_active = false;
                }
            }
            if (args) {
                for (int i = 0; i < nargs; ++i) value_free(&args[i]);
                delete[] args;
            }
            return result;
        }
        default:
            return val_none();
    }
}

// =============================================================================
// Interpreter state
// =============================================================================
static Env* global_env = nullptr;
static bool interp_active = false;

void py_service_init() {
    global_env = env_make();
    for (int i = 0; BUILTINS[i].name; ++i) {
        Value v; v.kind = V_BUILTIN; v.builtin = BUILTINS[i].fn;
        v.builtinName = BUILTINS[i].name;
        env_set(global_env, BUILTINS[i].name, v);
    }
    interp_active = true;
}

void py_service_run_string(const char* source) {
    if (!interp_active) return;
    Arr<Token> toks;
    Lexer lex(source, toks);
    lex.tokenize();
    if (lex.error) {
        screen_puts("Lexer error: ");
        screen_puts(lex.error_msg.data);
        screen_putc('\n');
        return;
    }
    Parser parser(toks);
    Node* prog = parser.parse();
    if (parser.error) {
        screen_puts("Parse error: ");
        screen_puts(parser.error_msg.data);
        screen_putc('\n');
        free_node(prog);
        return;
    }
    exec_stmts(prog->body, prog->bodyLen, global_env);
    free_node(prog);
}

static const char* builtin_examples(const char* name) {
    if (streq(name, "example1.py") || streq(name, "example1"))
        return "print(\"Hello\")\n";
    if (streq(name, "example2.py") || streq(name, "example2"))
        return "def f(n):\n"
               "  if n <= 1:\n"
               "    return 1\n"
               "  return n\n"
               "print(f(0))\n";
    return nullptr;
}

void py_service_run_file(const char* path) {
    const char* builtin = builtin_examples(path);
    if (builtin) {
        screen_puts("Running: ");
        screen_puts(path);
        screen_puts("\n\n");
        py_service_run_string(builtin);
        screen_putc('\n');
        return;
    }

    char buf[4096];
    int n = fs_read(path, buf, sizeof(buf) - 1);
    if (n < 0) {
        screen_puts("File not found: ");
        screen_puts(path);
        screen_putc('\n');
        return;
    }
    buf[n] = 0;

    screen_puts("Running: ");
    screen_puts(path);
    screen_puts("\n\n");

    py_service_run_string(buf);

    screen_putc('\n');
}

// ─── REPL ───────────────────────────────────────────────────────────────────
#define REPL_BUF_SIZE 4096
static char repl_buf[REPL_BUF_SIZE];
static int repl_pos = 0;
static bool in_repl = false;
static bool repl_cont = false;

static void repl_handle_char(char c) {
    if (c == '\n') {
        screen_putc('\n');
        repl_buf[repl_pos] = 0;
        if (repl_pos == 0 && !repl_cont) {
            screen_puts("py> ");
            return;
        }
        if (repl_pos == 3 && repl_buf[0] == 'e' && repl_buf[1] == 'x' &&
            repl_buf[2] == 'i' && repl_buf[3] == 't') {
            screen_puts("Bye!\n");
            in_repl = false;
            return;
        }
        repl_buf[repl_pos] = '\n';
        repl_buf[repl_pos + 1] = 0;
        py_service_run_string(repl_buf);
        repl_pos = 0;
        repl_cont = false;
        screen_puts("py> ");
    } else if (c == '\b') {
        if (repl_pos > 0) {
            --repl_pos;
            screen_putc('\b');
            screen_putc(' ');
            screen_putc('\b');
        }
    } else if (repl_pos < REPL_BUF_SIZE - 1) {
        repl_buf[repl_pos++] = c;
        screen_putc(c);
    }
}

void py_service_repl() {
    if (!interp_active) py_service_init();
    in_repl = true;
    repl_pos = 0;
    repl_cont = false;
    screen_puts("EduPy REPL (type 'exit' to quit)\npy> ");
}

void py_service_keyboard_handler(char c) {
    repl_handle_char(c);
}

bool py_service_is_active() { return in_repl; }

// Called from kernel.cpp to let py_service release the keyboard
void py_service_end_repl() { in_repl = false; }
